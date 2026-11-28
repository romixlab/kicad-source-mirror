/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/**
 * better_erc's checks as an ERC phase.  Sheets with unsaved edits are serialised to text
 * and passed to better_erc, which reads the rest of the project from disk.  Each violation
 * becomes a marker on the sheet of the symbol it names, else on the sheet of its first
 * location, else on the root sheet.
 */

#include <connection_graph.h>
#include <erc/erc.h>
#include <erc/erc_item.h>
#include <erc/erc_settings.h>
#include <project.h>
#include <richio.h>
#include <sch_io/kicad_sexpr/sch_io_kicad_sexpr.h>
#include <sch_marker.h>
#include <sch_pin.h>
#include <sch_reference_list.h>
#include <sch_screen.h>
#include <sch_sheet.h>
#include <sch_symbol.h>
#include <schematic.h>

#include <wx/filename.h>

#include <berc_cxx/lib.h>

#include <set>
#include <vector>


namespace
{

int bercCode( berc::Severity aSeverity )
{
    switch( aSeverity )
    {
    case berc::Severity::Error:      return ERCE_BERC_ERROR;
    case berc::Severity::Warning:    return ERCE_BERC_WARNING;
    case berc::Severity::Suggestion: return ERCE_BERC_SUGGESTION;
    default:                         return 0;
    }
}


/// better_erc's units for KiCad's: mils and inches as they are, everything else in mm.
berc::Units bercUnits( EDA_UNITS aUnits )
{
    switch( aUnits )
    {
    case EDA_UNITS::MILS: return berc::Units::Mil;
    case EDA_UNITS::INCH: return berc::Units::Inch;
    default:              return berc::Units::Mm;
    }
}


wxString fromRust( const rust::String& aText )
{
    return wxString::FromUTF8( aText.data(), aText.size() );
}


/// A path relative to the project directory, with forward slashes, as better_erc names files.
wxString relativeToProject( const wxString& aFile, const wxString& aProjectDir )
{
    wxFileName fn( aFile );
    fn.MakeRelativeTo( aProjectDir );
    return fn.GetFullPath( wxPATH_UNIX );
}


/// Where a violation's marker goes.
struct ANCHOR
{
    const SCH_SHEET_PATH* sheet = nullptr;
    const SCH_ITEM*       item = nullptr;
    VECTOR2I              pos;
};

} // namespace


int ERC_TESTER::TestBetterErc()
{
    PROJECT&       prj = m_schematic->Project();
    const wxString projectDir = prj.GetProjectPath();
    wxString       main = prj.GetProjectFullName();

    if( m_sheetList.empty() )
        return 0;

    const SCH_SHEET_PATH& rootPath = m_sheetList.front();

    if( main.IsEmpty() || !wxFileName::FileExists( main ) )
        main = rootPath.LastScreen()->GetFileName();

    // Each sheet file with unsaved edits, once, as text.
    std::vector<berc::EditedFile> edited;
    std::set<const SCH_SCREEN*> seen;
    SCH_IO_KICAD_SEXPR          io;

    for( const SCH_SHEET_PATH& path : m_sheetList )
    {
        SCH_SCREEN* screen = path.LastScreen();

        if( !screen || !seen.insert( screen ).second || !screen->IsContentModified() )
            continue;

        STRING_FORMATTER formatter;
        io.FormatSchematicToFormatter( &formatter, path.Last(), m_schematic );

        wxString rel = relativeToProject( screen->GetFileName(), projectDir );
        edited.push_back( berc::EditedFile{ rust::String( rel.ToStdString( wxConvUTF8 ) ),
                                            rust::String( formatter.GetString() ) } );
    }

    SCH_REFERENCE_LIST refs;
    m_sheetList.GetSymbols( refs, SYMBOL_FILTER_ALL );

    int unplaced = 0;

    auto anchorOf =
            [&]( const berc::Violation& aViolation ) -> ANCHOR
            {
                ANCHOR anchor;

                for( const berc::Subject& subject : aViolation.subjects )
                {
                    wxString kind = fromRust( subject.kind );

                    if( kind != wxS( "part" ) && kind != wxS( "pin" ) )
                        continue;

                    wxString name = fromRust( subject.name );
                    wxString refdes = name;
                    wxString pinNumber;

                    if( kind == wxS( "pin" ) )
                    {
                        refdes = name.BeforeFirst( '.' );
                        pinNumber = name.AfterFirst( '.' );
                    }

                    for( size_t i = 0; i < refs.GetCount(); ++i )
                    {
                        SCH_REFERENCE& ref = refs[i];

                        if( ref.GetRef() != refdes )
                            continue;

                        SCH_SYMBOL* symbol = ref.GetSymbol();

                        if( !pinNumber.IsEmpty() )
                        {
                            if( SCH_PIN* pin = symbol->GetPin( pinNumber ) )
                            {
                                anchor.sheet = &ref.GetSheetPath();
                                anchor.item = pin;
                                anchor.pos = pin->GetPosition();
                                return anchor;
                            }

                            continue;
                        }

                        anchor.sheet = &ref.GetSheetPath();
                        anchor.item = symbol;
                        anchor.pos = symbol->GetPosition();
                        return anchor;
                    }
                }

                for( const berc::Location& loc : aViolation.locations )
                {
                    wxString file = fromRust( loc.file );

                    for( const SCH_SHEET_PATH& path : m_sheetList )
                    {
                        if( relativeToProject( path.LastScreen()->GetFileName(), projectDir ) != file )
                            continue;

                        anchor.sheet = &path;

                        if( loc.has_pos )
                        {
                            anchor.pos = VECTOR2I( schIUScale.mmToIU( loc.x_mm ),
                                                   schIUScale.mmToIU( loc.y_mm ) );
                        }

                        return anchor;
                    }
                }

                for( const berc::Subject& subject : aViolation.subjects )
                {
                    if( fromRust( subject.kind ) != wxS( "net" ) )
                        continue;

                    wxString name = fromRust( subject.name );

                    for( const auto& [key, subgraphs] : m_nets )
                    {
                        if( key.Name != name || subgraphs.empty() )
                            continue;

                        for( const CONNECTION_SUBGRAPH* subgraph : subgraphs )
                        {
                            if( const SCH_ITEM* driver = subgraph->GetDriver() )
                            {
                                anchor.sheet = &subgraph->GetSheet();
                                anchor.item = driver;
                                anchor.pos = driver->GetPosition();
                                return anchor;
                            }
                        }
                    }
                }

                // Nothing on a sheet to point at (a board-wide finding): stack such markers down
                // the root sheet's left edge.  Markers of one code at one position with no items
                // would be listed only once.
                anchor.sheet = &rootPath;
                anchor.pos = VECTOR2I( 0, schIUScale.MilsToIU( 100 ) * unplaced++ );
                return anchor;
            };

    int added = 0;

    auto addMarker =
            [&]( int aCode, const wxString& aMessage, const ANCHOR& aAnchor )
            {
                std::shared_ptr<ERC_ITEM> ercItem = ERC_ITEM::Create( aCode );
                ercItem->SetErrorMessage( aMessage );

                if( aAnchor.item )
                    ercItem->SetItems( aAnchor.item );

                ercItem->SetSheetSpecificPath( *aAnchor.sheet );
                ercItem->SetItemsSheetPaths( *aAnchor.sheet );

                SCH_MARKER* marker = new SCH_MARKER( std::move( ercItem ), aAnchor.pos );
                aAnchor.sheet->LastScreen()->Append( marker );
                added++;
            };

    rust::Vec<berc::Violation> violations;

    try
    {
        violations = berc::check( rust::Str( main.ToStdString( wxConvUTF8 ) ),
                                  rust::Slice<const berc::EditedFile>( edited.data(), edited.size() ),
                                  bercUnits( m_bercUnits ) );
    }
    catch( const std::exception& e ) // rust::Error is a std::exception
    {
        ANCHOR anchor;
        anchor.sheet = &rootPath;
        addMarker( ERCE_BERC_ERROR,
                   wxString::Format( _( "better_erc could not run: %s" ),
                                     wxString::FromUTF8( e.what() ) ),
                   anchor );
        return added;
    }

    for( const berc::Violation& violation : violations )
    {
        int code = bercCode( violation.severity );

        if( code == 0 || !m_settings.IsTestEnabled( code ) )
            continue;

        wxString message = wxString::Format( wxS( "[%s] %s" ), fromRust( violation.check ),
                                             fromRust( violation.message ) );

        if( !violation.fix.empty() )
            message += wxS( " " ) + fromRust( violation.fix );

        addMarker( code, message, anchorOf( violation ) );
    }

    return added;
}

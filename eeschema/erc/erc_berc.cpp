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
/// Items a marker keeps besides its anchor; KiCad draws a line from the selected marker to each.
constexpr size_t BERC_MARKER_ITEMS_MAX = 16;

/// Where a marker goes, and the items on that sheet its finding names.
struct ANCHOR
{
    const SCH_SHEET_PATH*        sheet = nullptr;
    VECTOR2I                     pos;
    std::vector<const SCH_ITEM*> items;
};

/// A subject found in the schematic: the item and the sheet it is on.
struct PLACED
{
    const SCH_SHEET_PATH* sheet = nullptr;
    const SCH_ITEM*       item = nullptr;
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

    // A part or pin subject resolves to its symbol or pin, a net subject to the net's driver.
    auto placeSubject =
            [&]( const berc::Subject& aSubject ) -> PLACED
            {
                wxString kind = fromRust( aSubject.kind );
                wxString name = fromRust( aSubject.name );

                if( kind == wxS( "part" ) || kind == wxS( "pin" ) )
                {
                    wxString refdes = kind == wxS( "pin" ) ? name.BeforeFirst( '.' ) : name;
                    wxString pinNumber = kind == wxS( "pin" ) ? name.AfterFirst( '.' ) : wxString();

                    for( size_t i = 0; i < refs.GetCount(); ++i )
                    {
                        SCH_REFERENCE& ref = refs[i];

                        if( ref.GetRef() != refdes )
                            continue;

                        SCH_SYMBOL* symbol = ref.GetSymbol();

                        if( pinNumber.IsEmpty() )
                            return { &ref.GetSheetPath(), symbol };

                        if( SCH_PIN* pin = symbol->GetPin( pinNumber ) )
                            return { &ref.GetSheetPath(), pin };
                    }
                }
                else if( kind == wxS( "net" ) )
                {
                    for( const auto& [key, subgraphs] : m_nets )
                    {
                        if( key.Name != name )
                            continue;

                        for( const CONNECTION_SUBGRAPH* subgraph : subgraphs )
                        {
                            if( const SCH_ITEM* driver = subgraph->GetDriver() )
                                return { &subgraph->GetSheet(), driver };
                        }
                    }
                }

                return {};
            };

    int unplaced = 0;

    // The marker sits on the first part or pin, else at the first location in a sheet, else on
    // the first net's driver.  It keeps every named item on its own sheet.
    auto anchorOf =
            [&]( const berc::Violation& aViolation ) -> ANCHOR
            {
                std::vector<PLACED> placed;

                for( const berc::Subject& subject : aViolation.subjects )
                {
                    if( PLACED p = placeSubject( subject ); p.item )
                        placed.push_back( p );
                }

                auto isNet = []( const PLACED& aPlaced )
                             {
                                 return aPlaced.item->Type() != SCH_SYMBOL_T
                                        && aPlaced.item->Type() != SCH_PIN_T;
                             };

                ANCHOR anchor;

                // The anchor's own item goes first: KiCad takes the first item as the main one.
                auto keepItemsOn =
                        [&]( const SCH_SHEET_PATH& aSheet, const SCH_ITEM* aFirst )
                        {
                            if( aFirst )
                                anchor.items.push_back( aFirst );

                            for( const PLACED& p : placed )
                            {
                                if( *p.sheet == aSheet && p.item != aFirst
                                    && anchor.items.size() < BERC_MARKER_ITEMS_MAX )
                                {
                                    anchor.items.push_back( p.item );
                                }
                            }
                        };

                for( const PLACED& p : placed )
                {
                    if( isNet( p ) )
                        continue;

                    anchor.sheet = p.sheet;
                    anchor.pos = p.item->GetPosition();
                    keepItemsOn( *p.sheet, p.item );
                    return anchor;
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

                        keepItemsOn( path, nullptr );
                        return anchor;
                    }
                }

                if( !placed.empty() )
                {
                    anchor.sheet = placed.front().sheet;
                    anchor.pos = placed.front().item->GetPosition();
                    keepItemsOn( *anchor.sheet, placed.front().item );
                    return anchor;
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

                for( const SCH_ITEM* item : aAnchor.items )
                    ercItem->AddItem( const_cast<SCH_ITEM*>( item ) );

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

        // The short ID is what a person quotes to find the finding again (berc check --only '#id').
        wxString message = wxString::Format( wxS( "[%s #%s] %s" ), fromRust( violation.check ),
                                             fromRust( violation.short_id ),
                                             fromRust( violation.message ) );

        if( !violation.fix.empty() )
            message += wxS( " " ) + fromRust( violation.fix );

        addMarker( code, message, anchorOf( violation ) );
    }

    return added;
}

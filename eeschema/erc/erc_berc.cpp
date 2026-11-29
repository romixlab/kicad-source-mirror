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
#include <eeschema_settings.h>
#include <pgm_base.h>
#include <settings/settings_manager.h>
#include <project.h>
#include <richio.h>
#include <sch_io/kicad_sexpr/sch_io_kicad_sexpr.h>
#include <sch_label.h>
#include <sch_marker.h>
#include <sch_pin.h>
#include <sch_reference_list.h>
#include <sch_screen.h>
#include <sch_sheet.h>
#include <sch_symbol.h>
#include <schematic.h>

#include <wx/filename.h>

#include <berc_cxx/lib.h>

#include <algorithm>
#include <set>
#include <tuple>
#include <utility>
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
    case berc::Severity::Info:       return ERCE_BERC_INFO;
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


/// Items a marker keeps on its own sheet; KiCad draws a line from the selected marker to each.
constexpr size_t BERC_MARKER_ITEMS_MAX = 16;

/// Items a marker keeps on other sheets; the selected marker shows a badge for each such sheet.
constexpr size_t BERC_MARKER_OTHER_ITEMS_MAX = 16;

/// Where a marker goes, the items on that sheet its finding names, and those on other sheets.
struct ANCHOR
{
    const SCH_SHEET_PATH*        sheet = nullptr;
    VECTOR2I                     pos;
    std::vector<const SCH_ITEM*> items;

    std::vector<std::pair<const SCH_ITEM*, const SCH_SHEET_PATH*>> elsewhere;
};

/// A subject or location found in the schematic: the item, the sheet it is on, and whether it
/// stands for a part or pin (the marker's first choice of anchor).
struct PLACED
{
    const SCH_SHEET_PATH* sheet = nullptr;
    const SCH_ITEM*       item = nullptr;
    bool                  isPart = false;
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
                            return { &ref.GetSheetPath(), symbol, true };

                        if( SCH_PIN* pin = symbol->GetPin( pinNumber ) )
                            return { &ref.GetSheetPath(), pin, true };
                    }
                }

                return {};
            };

    // What names a net on a sheet: its labels and power symbols.  With a sheet given, the one on
    // that sheet nearest aPos; else the one on the first sheet in hierarchy order, topmost then
    // leftmost.  KiCad's own driver of a subgraph is not used: among several power symbols it
    // picks a different one from run to run.
    auto netDriver =
            [&]( const wxString& aName, const SCH_SHEET_PATH* aSheet, const VECTOR2I& aPos,
                 const std::vector<PLACED>& aNear ) -> PLACED
            {
                PLACED best;
                int      bestApart = 1;
                size_t   bestSheet = 0;
                double   bestDistance = 0.0;
                VECTOR2I bestPos;

                auto sheetIndex =
                        [&]( const SCH_SHEET_PATH& aPath )
                        {
                            for( size_t i = 0; i < m_sheetList.size(); ++i )
                            {
                                if( m_sheetList[i] == aPath )
                                    return i;
                            }

                            return m_sheetList.size();
                        };

                for( const auto& [key, subgraphs] : m_nets )
                {
                    if( key.Name != aName )
                        continue;

                    for( const CONNECTION_SUBGRAPH* subgraph : subgraphs )
                    {
                        if( aSheet && subgraph->GetSheet() != *aSheet )
                            continue;

                        size_t index = aSheet ? 0 : sheetIndex( subgraph->GetSheet() );

                        // A piece wired to an item the finding names comes first.
                        int apart = 1;

                        for( const PLACED& near : aNear )
                        {
                            if( subgraph->GetItems().count( const_cast<SCH_ITEM*>( near.item ) ) )
                                apart = 0;
                        }

                        for( const SCH_ITEM* item : subgraph->GetItems() )
                        {
                            bool namesNet = dynamic_cast<const SCH_LABEL_BASE*>( item ) != nullptr;

                            if( item->Type() == SCH_PIN_T )
                            {
                                const SCH_SYMBOL* symbol =
                                        dynamic_cast<const SCH_SYMBOL*>( item->GetParentSymbol() );
                                namesNet = symbol && symbol->IsPower();
                            }

                            if( !namesNet )
                                continue;

                            VECTOR2I pos = item->GetPosition();

                            // Ties broken by position, so the pick does not depend on set order.
                            double distance = aSheet ? ( pos - aPos ).EuclideanNorm() : 0.0;

                            auto key = std::make_tuple( apart, index, distance, pos.y, pos.x );

                            if( !best.item || key < std::make_tuple( bestApart, bestSheet,
                                                                     bestDistance, bestPos.y,
                                                                     bestPos.x ) )
                            {
                                bestApart = apart;
                                best = { &subgraph->GetSheet(), item };
                                bestSheet = index;
                                bestDistance = distance;
                                bestPos = pos;
                            }
                        }
                    }
                }

                return best;
            };

    // A location resolves to its sheet, and to the item at its position when there is one that
    // is not a wire or junction (those start and end at the points labels and pins sit on).
    auto placeLocation =
            [&]( const berc::Location& aLocation ) -> PLACED
            {
                wxString file = fromRust( aLocation.file );

                for( const SCH_SHEET_PATH& path : m_sheetList )
                {
                    if( relativeToProject( path.LastScreen()->GetFileName(), projectDir ) != file )
                        continue;

                    PLACED placed{ &path, nullptr };

                    if( !aLocation.has_pos )
                        return placed;

                    VECTOR2I pos( schIUScale.mmToIU( aLocation.x_mm ),
                                  schIUScale.mmToIU( aLocation.y_mm ) );

                    for( SCH_ITEM* item : path.LastScreen()->Items().Overlapping( pos ) )
                    {
                        if( item->Type() == SCH_LINE_T || item->Type() == SCH_JUNCTION_T
                            || item->Type() == SCH_MARKER_T || item->GetPosition() != pos )
                        {
                            continue;
                        }

                        placed.item = item;
                        return placed;
                    }

                    // A part's body ("R1 body", "symbol R1") is found by its reference on this
                    // sheet, a wire ("wire of ...") by the point on it.
                    wxString what = fromRust( aLocation.what );
                    wxString refdes;

                    if( what.EndsWith( wxS( " body" ) ) )
                        refdes = what.BeforeFirst( ' ' );
                    else if( what.StartsWith( wxS( "symbol " ) ) )
                        refdes = what.AfterFirst( ' ' );

                    if( !refdes.IsEmpty() )
                    {
                        for( size_t i = 0; i < refs.GetCount(); ++i )
                        {
                            if( refs[i].GetRef() == refdes && refs[i].GetSheetPath() == path )
                            {
                                placed.item = refs[i].GetSymbol();
                                return placed;
                            }
                        }
                    }
                    else if( what.StartsWith( wxS( "wire" ) ) )
                    {
                        for( SCH_ITEM* item : path.LastScreen()->Items().Overlapping( pos ) )
                        {
                            if( item->Type() == SCH_LINE_T && item->HitTest( pos ) )
                            {
                                placed.item = item;
                                return placed;
                            }
                        }
                    }

                    return placed;
                }

                return {};
            };

    int unplaced = 0;

    // The marker sits on the first part or pin, else at the first location in a sheet (one with a
    // position first), else on the first net's driver.  It keeps the named items on its own sheet
    // and, with their sheets, those on other sheets.
    auto anchorOf =
            [&]( const berc::Violation& aViolation ) -> ANCHOR
            {
                std::vector<PLACED> placed;

                // What the finding is about, then what its message names besides: KiCad links to both.
                std::vector<const berc::Subject*> named;

                for( const berc::Subject& subject : aViolation.subjects )
                    named.push_back( &subject );

                for( const berc::Subject& subject : aViolation.related )
                    named.push_back( &subject );

                // A part whose pin is named too would only add a line to the middle of its body.
                std::set<wxString> partsWithPins;

                for( const berc::Subject* subjectp : named )
                {
                    const berc::Subject& subject = *subjectp;

                    if( fromRust( subject.kind ) == wxS( "pin" ) )
                        partsWithPins.insert( fromRust( subject.name ).BeforeFirst( '.' ) );
                }

                for( const berc::Subject* subjectp : named )
                {
                    const berc::Subject& subject = *subjectp;

                    if( fromRust( subject.kind ) == wxS( "part" )
                        && partsWithPins.count( fromRust( subject.name ) ) )
                    {
                        continue;
                    }

                    if( PLACED p = placeSubject( subject ); p.item )
                        placed.push_back( p );
                }

                // Items a finding names only by where they are (labels, text, graphics).
                for( const berc::Location& loc : aViolation.locations )
                {
                    PLACED p = placeLocation( loc );

                    if( p.item && p.item->Type() == SCH_SYMBOL_T
                        && partsWithPins.count(
                                static_cast<const SCH_SYMBOL*>( p.item )->GetRef( p.sheet ) ) )
                    {
                        continue;
                    }

                    if( p.item
                        && std::none_of( placed.begin(), placed.end(),
                                         [&]( const PLACED& q ) { return q.item == p.item; } ) )
                    {
                        placed.push_back( p );
                    }
                }

                ANCHOR anchor;

                // The anchor's own item goes first: KiCad takes the first item as the main one.
                // Named nets point at their driver on the marker's sheet nearest the marker; a net
                // with none there, at its driver on the first sheet that has one.
                auto keepItemsOn =
                        [&]( const SCH_SHEET_PATH& aSheet, const SCH_ITEM* aFirst )
                        {
                            for( const berc::Subject* subjectp : named )
                            {
                                const berc::Subject& subject = *subjectp;

                                if( fromRust( subject.kind ) != wxS( "net" ) )
                                    continue;

                                PLACED p = netDriver( fromRust( subject.name ), &aSheet,
                                                      anchor.pos, placed );

                                if( !p.item )
                                {
                                    p = netDriver( fromRust( subject.name ), nullptr, VECTOR2I(),
                                                   placed );
                                }

                                if( p.item )
                                    placed.push_back( p );
                            }

                            if( aFirst )
                                anchor.items.push_back( aFirst );

                            for( const PLACED& p : placed )
                            {
                                if( *p.sheet == aSheet
                                    && anchor.items.size() < BERC_MARKER_ITEMS_MAX
                                    && std::find( anchor.items.begin(), anchor.items.end(), p.item )
                                               == anchor.items.end() )
                                {
                                    anchor.items.push_back( p.item );
                                }
                            }

                            for( const PLACED& p : placed )
                            {
                                if( *p.sheet == aSheet
                                    || anchor.elsewhere.size() >= BERC_MARKER_OTHER_ITEMS_MAX
                                    || std::find( anchor.items.begin(), anchor.items.end(), p.item )
                                               != anchor.items.end()
                                    || std::any_of( anchor.elsewhere.begin(), anchor.elsewhere.end(),
                                                    [&]( const auto& e ) { return e.first == p.item; } ) )
                                {
                                    continue;
                                }

                                anchor.elsewhere.emplace_back( p.item, p.sheet );
                            }
                        };

                for( const PLACED& p : placed )
                {
                    if( !p.isPart )
                        continue;

                    anchor.sheet = p.sheet;
                    anchor.pos = p.item->GetPosition();
                    keepItemsOn( *p.sheet, p.item );
                    return anchor;
                }

                // A location with a position first: a sheet's own location has none and would
                // put the marker in the sheet's corner.
                std::vector<const berc::Location*> byPos;

                for( const berc::Location& loc : aViolation.locations )
                    byPos.push_back( &loc );

                std::stable_partition( byPos.begin(), byPos.end(),
                                       []( const berc::Location* l ) { return l->has_pos; } );

                for( const berc::Location* locp : byPos )
                {
                    const berc::Location& loc = *locp;
                    PLACED p = placeLocation( loc );

                    if( !p.sheet )
                        continue;

                    anchor.sheet = p.sheet;

                    if( loc.has_pos )
                    {
                        anchor.pos = VECTOR2I( schIUScale.mmToIU( loc.x_mm ),
                                               schIUScale.mmToIU( loc.y_mm ) );
                    }

                    keepItemsOn( *p.sheet, p.item );
                    return anchor;
                }

                for( const berc::Subject& subject : aViolation.subjects )
                {
                    if( fromRust( subject.kind ) != wxS( "net" ) )
                        continue;

                    if( PLACED p = netDriver( fromRust( subject.name ), nullptr, VECTOR2I(),
                                              placed );
                        p.item )
                    {
                        anchor.sheet = p.sheet;
                        anchor.pos = p.item->GetPosition();
                        keepItemsOn( *p.sheet, p.item );
                        return anchor;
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

                for( const SCH_ITEM* item : aAnchor.items )
                    ercItem->AddItem( const_cast<SCH_ITEM*>( item ) );

                for( const auto& [item, sheet] : aAnchor.elsewhere )
                {
                    ercItem->AddItem( const_cast<SCH_ITEM*>( item ) );
                    ercItem->SetItemSheetPath( item->m_Uuid, *sheet );
                }

                ercItem->SetSheetSpecificPath( *aAnchor.sheet );
                ercItem->SetItemsSheetPaths( *aAnchor.sheet );

                SCH_MARKER* marker = new SCH_MARKER( std::move( ercItem ), aAnchor.pos );
                aAnchor.sheet->LastScreen()->Append( marker );
                added++;
            };

    // better_erc measures texts in the font the editor draws them in: its live default font
    std::vector<berc::Setting> settings;
    EESCHEMA_SETTINGS*         cfg = GetAppSettings<EESCHEMA_SETTINGS>( "eeschema" );
    wxString                   defaultFont = cfg ? cfg->m_Appearance.default_font : wxString();

    settings.push_back( berc::Setting{ rust::String( "drawing.font" ),
                                       rust::String( defaultFont.IsEmpty()
                                                             ? std::string( "KiCad Font" )
                                                             : defaultFont.ToStdString( wxConvUTF8 ) ) } );

    rust::Vec<berc::Violation> violations;

    try
    {
        violations = berc::check( rust::Str( main.ToStdString( wxConvUTF8 ) ),
                                  rust::Slice<const berc::EditedFile>( edited.data(), edited.size() ),
                                  bercUnits( m_bercUnits ),
                                  rust::Slice<const berc::Setting>( settings.data(), settings.size() ) );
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
        // Style findings, about how the drawing looks, are a group of their own
        int code = violation.style ? ERCE_BERC_STYLE : bercCode( violation.severity );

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

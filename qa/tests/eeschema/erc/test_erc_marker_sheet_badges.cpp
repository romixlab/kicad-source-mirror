/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.TXT for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 3
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

/**
 * An ERC marker whose items are on several sheets: lines to those on its own sheet, a badge
 * for each other sheet, and a stand-in on that sheet with a badge back to the marker.
 */

#include <qa_utils/wx_utils/unit_test_utils.h>
#include <schematic_utils/schematic_file_util.h>

#include <erc/erc_item.h>
#include <erc/erc_settings.h>
#include <locale_io.h>
#include <sch_marker.h>
#include <sch_screen.h>
#include <sch_symbol.h>
#include <schematic.h>
#include <settings/settings_manager.h>


struct ERC_MARKER_BADGES_FIXTURE
{
    SETTINGS_MANAGER           m_settingsManager;
    std::unique_ptr<SCHEMATIC> m_schematic;
};


BOOST_FIXTURE_TEST_CASE( ERCMarkerSheetBadges, ERC_MARKER_BADGES_FIXTURE )
{
    LOCALE_IO dummy;

    KI_TEST::LoadSchematic( m_settingsManager, "issue12814", m_schematic );

    // The first two sheets with a symbol each.
    std::vector<std::pair<SCH_SHEET_PATH, SCH_SYMBOL*>> found;

    for( const SCH_SHEET_PATH& path : m_schematic->Hierarchy() )
    {
        for( SCH_ITEM* item : path.LastScreen()->Items().OfType( SCH_SYMBOL_T ) )
        {
            if( found.empty() || found.back().first.LastScreen() != path.LastScreen() )
                found.emplace_back( path, static_cast<SCH_SYMBOL*>( item ) );

            break;
        }
    }

    BOOST_REQUIRE_GE( found.size(), 2 );

    const SCH_SHEET_PATH& sheetA = found[0].first;
    const SCH_SHEET_PATH& sheetB = found[1].first;
    SCH_SYMBOL*           symA = found[0].second;
    SCH_SYMBOL*           symB = found[1].second;

    std::shared_ptr<ERC_ITEM> ercItem = ERC_ITEM::Create( ERCE_GENERIC_WARNING );
    ercItem->AddItem( symA );
    ercItem->AddItem( symB );
    ercItem->SetSheetSpecificPath( sheetA );
    ercItem->SetItemsSheetPaths( sheetA );
    ercItem->SetItemSheetPath( symB->m_Uuid, sheetB );

    SCH_MARKER* marker = new SCH_MARKER( ercItem, symA->GetPosition() );
    sheetA.LastScreen()->Append( marker );

    m_schematic->SetCurrentSheet( sheetA );

    std::vector<SCH_ITEM*> onA = marker->GetItemsOnCurrentSheet();
    BOOST_REQUIRE_EQUAL( onA.size(), 1 );
    BOOST_CHECK( onA[0] == symA );

    std::vector<SCH_MARKER::SHEET_BADGE> badges = marker->GetSheetBadges();
    BOOST_REQUIRE_EQUAL( badges.size(), 1 );
    BOOST_CHECK( badges[0].sheet == sheetB );
    BOOST_CHECK( !badges[0].back );
    BOOST_CHECK( badges[0].text.StartsWith( wxString::Format( "Page %s", sheetB.GetPageNumber() ) ) );
    BOOST_CHECK_GT( badges[0].box.GetLeft(), marker->GetPosition().x );
    BOOST_CHECK( marker->ViewBBox().Contains( badges[0].box ) );

    // On sheet B the stand-in points at the item there and leads back to the marker.
    std::unique_ptr<SCH_MARKER> standIn = SCH_MARKER::CreateStandIn( *marker, sheetB );
    m_schematic->SetCurrentSheet( sheetB );

    BOOST_CHECK( standIn->IsStandIn() );
    BOOST_CHECK( standIn->GetStandInFor() == marker->m_Uuid );
    BOOST_CHECK( standIn->GetStandInForSheet() == sheetA );

    std::vector<SCH_ITEM*> onB = standIn->GetItemsOnCurrentSheet();
    BOOST_REQUIRE_EQUAL( onB.size(), 1 );
    BOOST_CHECK( onB[0] == symB );

    std::vector<SCH_MARKER::SHEET_BADGE> back = standIn->GetSheetBadges();
    BOOST_REQUIRE_EQUAL( back.size(), 1 );
    BOOST_CHECK( back[0].sheet == sheetA );
    BOOST_CHECK( back[0].back );
    BOOST_CHECK_EQUAL( back[0].text,
                       wxString::Format( "Back to page %s", sheetA.GetPageNumber() ) );

    // The marker's own item list is left alone.
    BOOST_CHECK( marker->GetRCItem()->GetParent() == marker );
    BOOST_CHECK( standIn->GetRCItem()->GetParent() == standIn.get() );
}

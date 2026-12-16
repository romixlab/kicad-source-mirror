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

#include <qa_utils/wx_utils/unit_test_utils.h>
#include <schematic_utils/schematic_file_util.h>

#include <erc/erc.h>
#include <erc/erc_item.h>
#include <erc/erc_settings.h>
#include <locale_io.h>
#include <sch_marker.h>
#include <sch_screen.h>
#include <schematic.h>
#include <settings/settings_manager.h>

#include <map>

#ifdef KICAD_BERC

struct ERC_BERC_SEVERITIES_FIXTURE
{
    SETTINGS_MANAGER           m_settingsManager;
    std::unique_ptr<SCHEMATIC> m_schematic;
};


BOOST_FIXTURE_TEST_SUITE( ERCBercSeverities, ERC_BERC_SEVERITIES_FIXTURE )


/**
 * The project stores berc_suggestion and berc_style as ignore, the fork's old default for
 * suggestions. berc.toml turns better_erc's checks on and off, so a stored Ignore must not hide
 * findings that berc check reports; other stored severities still apply.
 */
BOOST_AUTO_TEST_CASE( StoredIgnoreKeepsTheDefault )
{
    LOCALE_IO dummy;

    KI_TEST::LoadSchematic( m_settingsManager, "erc_berc_ignored_severities", m_schematic );

    ERC_SETTINGS& settings = m_schematic->ErcSettings();

    BOOST_CHECK_EQUAL( settings.GetSeverity( ERCE_BERC_SUGGESTION ), RPT_SEVERITY_INFO );
    BOOST_CHECK_EQUAL( settings.GetSeverity( ERCE_BERC_STYLE ), RPT_SEVERITY_INFO );
    BOOST_CHECK_EQUAL( settings.GetSeverity( ERCE_BERC_WARNING ), RPT_SEVERITY_ERROR );
}


/**
 * The schematic gives better_erc suggestions (TEST-4, DBG-4) and style findings (DRAW-36,
 * DRAW-40): each becomes a marker and the ERC list shows it under Info.
 */
BOOST_AUTO_TEST_CASE( SuggestionsAndStyleBecomeMarkers )
{
    LOCALE_IO dummy;

    KI_TEST::LoadSchematic( m_settingsManager, "erc_berc_ignored_severities", m_schematic );

    ERC_TESTER tester( m_schematic.get() );
    BOOST_REQUIRE( tester.TestBetterErc() > 0 );

    std::map<int, int> markers;

    for( const SCH_SHEET_PATH& sheet : m_schematic->Hierarchy() )
    {
        for( SCH_ITEM* item : sheet.LastScreen()->Items().OfType( SCH_MARKER_T ) )
        {
            SCH_MARKER* marker = static_cast<SCH_MARKER*>( item );
            markers[marker->GetRCItem()->GetErrorCode()]++;
        }
    }

    BOOST_CHECK_GT( markers[ERCE_BERC_SUGGESTION], 0 );
    BOOST_CHECK_GT( markers[ERCE_BERC_STYLE], 0 );

    SHEETLIST_ERC_ITEMS_PROVIDER provider( m_schematic.get() );
    provider.SetSeverities( RPT_SEVERITY_INFO );

    BOOST_CHECK_EQUAL( provider.GetCount(),
                       markers[ERCE_BERC_SUGGESTION] + markers[ERCE_BERC_STYLE]
                               + markers[ERCE_BERC_INFO] );
    BOOST_CHECK_EQUAL( provider.GetKindCount( ERC_MARKER_KIND::SUGGESTION ),
                       markers[ERCE_BERC_SUGGESTION] );
    BOOST_CHECK_EQUAL( provider.GetKindCount( ERC_MARKER_KIND::STYLE ), markers[ERCE_BERC_STYLE] );
}


BOOST_AUTO_TEST_SUITE_END()

#endif // KICAD_BERC

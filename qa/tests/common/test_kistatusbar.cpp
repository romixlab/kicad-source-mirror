/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.TXT for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, you may find one here:
 * http://www.gnu.org/licenses/old-licenses/gpl-2.0.html
 * or you may search the http://www.gnu.org website for the version 2 license,
 * or you may write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA
 */

/**
 * @file test_kistatusbar.cpp
 * Test suite for the field widths of #KISTATUSBAR
 */

#include <qa_utils/wx_utils/unit_test_utils.h>

#include <widgets/kistatusbar.h>


BOOST_AUTO_TEST_SUITE( KiStatusBar )


BOOST_AUTO_TEST_CASE( CollapseWidths )
{
    // A stretching message field, three readouts and a control of 300
    const std::vector<int> widths = { -2, 60, 150, 250, 300 };
    const std::vector<int> order = { 1, 3, 2 };

    // Room for all
    BOOST_CHECK( KISTATUSBAR::CollapseWidths( widths, order, 760 ) == widths );

    // One too few: the first of the order goes, and no more than needed
    BOOST_CHECK( KISTATUSBAR::CollapseWidths( widths, order, 759 )
                 == std::vector<int>( { -2, 0, 150, 250, 300 } ) );
    BOOST_CHECK( KISTATUSBAR::CollapseWidths( widths, order, 699 )
                 == std::vector<int>( { -2, 0, 150, 0, 300 } ) );

    // The control is not in the order: it stays even where nothing else fits
    BOOST_CHECK( KISTATUSBAR::CollapseWidths( widths, order, 100 )
                 == std::vector<int>( { -2, 0, 0, 0, 300 } ) );
}


BOOST_AUTO_TEST_SUITE_END()

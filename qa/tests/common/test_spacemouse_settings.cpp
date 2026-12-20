/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/**
 * @file test_spacemouse_settings.cpp
 * Tests for the range of the SpaceMouse pan and rotate speed settings.
 */

#include <qa_utils/wx_utils/unit_test_utils.h>

#include <settings/common_settings.h>


BOOST_AUTO_TEST_SUITE( SpaceMouseSettings )


BOOST_AUTO_TEST_CASE( SpeedDefaultsAndRange )
{
    COMMON_SETTINGS cs;

    cs.ResetToDefaults();

    BOOST_CHECK_EQUAL( cs.m_SpaceMouse.pan_speed, 5 );
    BOOST_CHECK_EQUAL( cs.m_SpaceMouse.rotate_speed, 5 );

    // Values above the old maximum of 10 survive a store/load round trip.
    cs.m_SpaceMouse.pan_speed = 30;
    cs.m_SpaceMouse.rotate_speed = 25;
    cs.Store();

    cs.m_SpaceMouse.pan_speed = 5;
    cs.m_SpaceMouse.rotate_speed = 5;
    cs.Load();

    BOOST_CHECK_EQUAL( cs.m_SpaceMouse.pan_speed, 30 );
    BOOST_CHECK_EQUAL( cs.m_SpaceMouse.rotate_speed, 25 );

    // Values above the new maximum are rejected and fall back to the default.
    cs.Set<int>( "spacemouse.pan_speed", 31 );
    cs.Load();

    BOOST_CHECK_EQUAL( cs.m_SpaceMouse.pan_speed, 5 );
}


BOOST_AUTO_TEST_SUITE_END()

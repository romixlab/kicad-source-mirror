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
 * A highlighted net blinks: in the off phase what net highlighting brightened draws in its own
 * colour, while other brightening (selection disambiguation) stays bright.
 */

#include <qa_utils/wx_utils/unit_test_utils.h>

#include <gal/gal_display_options.h>
#include <gal/graphics_abstraction_layer.h>
#include <sch_edit_frame.h>
#include <sch_line.h>
#include <sch_painter.h>

#include <vector>


namespace
{

/// A GAL that keeps the stroke colour of each line drawn.
class COLOR_RECORDING_GAL : public KIGFX::GAL
{
public:
    COLOR_RECORDING_GAL( KIGFX::GAL_DISPLAY_OPTIONS& aOptions ) : GAL( aOptions ) {}

    void DrawLine( const VECTOR2D& aStart, const VECTOR2D& aEnd ) override
    {
        m_colors.push_back( GetStrokeColor() );
    }

    void DrawSegment( const VECTOR2D& aStart, const VECTOR2D& aEnd, double aWidth ) override
    {
        m_colors.push_back( GetStrokeColor() );
    }

    std::vector<KIGFX::COLOR4D> m_colors;
};


const KIGFX::COLOR4D WIRE_COLOR( 0.0, 0.6, 0.0, 1.0 );
const KIGFX::COLOR4D BRIGHT_COLOR( 1.0, 0.0, 1.0, 1.0 );


/// The stroke colours of \a aLine drawn on the wire layer in the given blink phase.
std::vector<KIGFX::COLOR4D> drawWire( SCH_LINE& aLine, bool aBlinkOff )
{
    KIGFX::GAL_DISPLAY_OPTIONS options;
    COLOR_RECORDING_GAL        gal( options );
    KIGFX::SCH_PAINTER         painter( &gal );
    SCH_RENDER_SETTINGS*       settings = painter.GetSettings();

    settings->SetLayerColor( LAYER_WIRE, WIRE_COLOR );
    settings->SetLayerColor( LAYER_BRIGHTENED, BRIGHT_COLOR );
    settings->m_NetHighlightBlinkOff = aBlinkOff;

    painter.Draw( &aLine, LAYER_WIRE );
    return gal.m_colors;
}

} // namespace


BOOST_AUTO_TEST_SUITE( NetHighlightBlink )


BOOST_AUTO_TEST_CASE( NetHighlightDrawsNormalInOffPhase )
{
    SCH_LINE wire( VECTOR2I( 0, 0 ), LAYER_WIRE );
    wire.SetEndPoint( VECTOR2I( schIUScale.MilsToIU( 500 ), 0 ) );
    wire.SetFlags( BRIGHTENED | HIGHLIGHT_BLINKS );

    std::vector<KIGFX::COLOR4D> on = drawWire( wire, false );
    std::vector<KIGFX::COLOR4D> off = drawWire( wire, true );

    BOOST_REQUIRE( !on.empty() );
    BOOST_REQUIRE( !off.empty() );

    for( const KIGFX::COLOR4D& color : on )
        BOOST_CHECK( color == BRIGHT_COLOR );

    for( const KIGFX::COLOR4D& color : off )
        BOOST_CHECK( color == WIRE_COLOR );
}


BOOST_AUTO_TEST_CASE( OtherBrighteningDoesNotBlink )
{
    SCH_LINE wire( VECTOR2I( 0, 0 ), LAYER_WIRE );
    wire.SetEndPoint( VECTOR2I( schIUScale.MilsToIU( 500 ), 0 ) );
    wire.SetBrightened();

    for( const KIGFX::COLOR4D& color : drawWire( wire, true ) )
        BOOST_CHECK( color == BRIGHT_COLOR );
}


BOOST_AUTO_TEST_CASE( ClearBrightenedClearsTheBlink )
{
    SCH_LINE wire( VECTOR2I( 0, 0 ), LAYER_WIRE );
    wire.SetFlags( BRIGHTENED | HIGHLIGHT_BLINKS );
    wire.ClearBrightened();

    BOOST_CHECK( !wire.HasFlag( HIGHLIGHT_BLINKS ) );
}


BOOST_AUTO_TEST_CASE( HalfPeriodFollowsTheRate )
{
    BOOST_CHECK_EQUAL( NetBlinkHalfPeriodMs( 3.5 ), 143 );
    BOOST_CHECK_EQUAL( NetBlinkHalfPeriodMs( 4.0 ), 125 );
    // Rates outside the setting's range are held to it.
    BOOST_CHECK_EQUAL( NetBlinkHalfPeriodMs( 0.0 ), 1000 );
    BOOST_CHECK_EQUAL( NetBlinkHalfPeriodMs( 100.0 ), 50 );
}


BOOST_AUTO_TEST_SUITE_END()

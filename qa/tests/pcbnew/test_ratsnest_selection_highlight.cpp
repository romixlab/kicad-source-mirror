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

#include <qa_utils/wx_utils/unit_test_utils.h>

#include <set>
#include <vector>

#include <board.h>
#include <footprint.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_group.h>
#include <pcb_track.h>
#include <ratsnest/ratsnest_view_item.h>
#include <tool/selection.h>


namespace
{

/// A board with nets 1 to 4 and footprints whose pads sit on them.
struct SELECTION_NETS_FIXTURE
{
    SELECTION_NETS_FIXTURE()
    {
        for( int net = 1; net <= 4; ++net )
            board.Add( new NETINFO_ITEM( &board, wxString::Format( wxT( "N%d" ), net ), net ) );

        // U1 has a pad on no net, which never counts
        u1 = addFootprint( { 1, 2, 0 } );
        u2 = addFootprint( { 3 } );
        u3 = addFootprint( { 4 } );
    }

    FOOTPRINT* addFootprint( const std::vector<int>& aNets )
    {
        FOOTPRINT* fp = new FOOTPRINT( &board );
        board.Add( fp );

        for( int net : aNets )
        {
            PAD* pad = new PAD( fp );
            fp->Add( pad );
            pad->SetNetCode( net );
        }

        return fp;
    }

    BOARD      board;
    FOOTPRINT* u1 = nullptr;
    FOOTPRINT* u2 = nullptr;
    FOOTPRINT* u3 = nullptr;
};

} // namespace


BOOST_FIXTURE_TEST_SUITE( RatsnestSelectionHighlight, SELECTION_NETS_FIXTURE )


BOOST_AUTO_TEST_CASE( EmptySelectionHasNoNets )
{
    SELECTION selection;

    BOOST_CHECK( RATSNEST_VIEW_ITEM::SelectionNetCodes( selection ).empty() );
}


BOOST_AUTO_TEST_CASE( FootprintsGiveTheirPadNets )
{
    SELECTION selection;
    selection.Add( u1 );

    BOOST_CHECK( RATSNEST_VIEW_ITEM::SelectionNetCodes( selection ) == std::set<int>( { 1, 2 } ) );

    selection.Add( u2 );

    BOOST_CHECK( RATSNEST_VIEW_ITEM::SelectionNetCodes( selection )
                 == std::set<int>( { 1, 2, 3 } ) );
}


BOOST_AUTO_TEST_CASE( PadGivesOnlyItsNet )
{
    SELECTION selection;
    selection.Add( u1->Pads()[1] );

    BOOST_CHECK( RATSNEST_VIEW_ITEM::SelectionNetCodes( selection ) == std::set<int>( { 2 } ) );
}


BOOST_AUTO_TEST_CASE( GroupsGiveTheirFootprintsNets )
{
    PCB_GROUP* inner = new PCB_GROUP( &board );
    board.Add( inner );
    inner->AddItem( u3 );

    PCB_GROUP* outer = new PCB_GROUP( &board );
    board.Add( outer );
    outer->AddItem( u2 );
    outer->AddItem( inner );

    SELECTION selection;
    selection.Add( outer );

    BOOST_CHECK( RATSNEST_VIEW_ITEM::SelectionNetCodes( selection ) == std::set<int>( { 3, 4 } ) );
}


BOOST_AUTO_TEST_CASE( TracksGiveNoNets )
{
    PCB_TRACK* track = new PCB_TRACK( &board );
    board.Add( track );
    track->SetNetCode( 1 );

    SELECTION selection;
    selection.Add( track );

    BOOST_CHECK( RATSNEST_VIEW_ITEM::SelectionNetCodes( selection ).empty() );
}


BOOST_AUTO_TEST_CASE( HighlightIsUnionWithNetHighlight )
{
    const std::set<int> highlighted = { 1 };
    const std::set<int> selected = { 2, 3 };

    BOOST_CHECK( RATSNEST_VIEW_ITEM::HighlightedNets( highlighted, selected, true, false )
                 == std::set<int>( { 1, 2, 3 } ) );
}


BOOST_AUTO_TEST_CASE( OptionOffKeepsNetHighlightOnly )
{
    const std::set<int> highlighted = { 1 };
    const std::set<int> selected = { 2, 3 };

    BOOST_CHECK( RATSNEST_VIEW_ITEM::HighlightedNets( highlighted, selected, false, false )
                 == highlighted );
    BOOST_CHECK( RATSNEST_VIEW_ITEM::HighlightedNets( {}, selected, false, false ).empty() );
}


BOOST_AUTO_TEST_CASE( MovingKeepsNetHighlightOnly )
{
    const std::set<int> highlighted = { 1 };
    const std::set<int> selected = { 2, 3 };

    BOOST_CHECK( RATSNEST_VIEW_ITEM::HighlightedNets( highlighted, selected, true, true )
                 == highlighted );
}


namespace
{

const KIGFX::COLOR4D NET_COLOR( 0.0, 0.5, 1.0, 0.4 );

const RATSNEST_VIEW_ITEM::HIGHLIGHT_STYLE HIGHLIGHT = { KIGFX::COLOR4D( 1.0, 0.8, 0.0, 1.0 ),
                                                        2.0, 0.25 };

} // namespace


BOOST_AUTO_TEST_CASE( HighlightedNetTakesHighlightColourAndWidth )
{
    for( bool moving : { false, true } )
    {
        RATSNEST_VIEW_ITEM::LINE_STYLE style =
                RATSNEST_VIEW_ITEM::StaticLineStyle( NET_COLOR, HIGHLIGHT, true, true, moving );

        BOOST_CHECK( style.color == HIGHLIGHT.color );
        BOOST_CHECK_EQUAL( style.widthFactor, 2.0 );
    }
}


BOOST_AUTO_TEST_CASE( OtherNetsDimByHighlightDimFactor )
{
    RATSNEST_VIEW_ITEM::LINE_STYLE style =
            RATSNEST_VIEW_ITEM::StaticLineStyle( NET_COLOR, HIGHLIGHT, false, true, false );

    BOOST_CHECK( style.color == NET_COLOR.WithAlpha( 0.1 ) );
    BOOST_CHECK_EQUAL( style.widthFactor, 1.0 );
}


BOOST_AUTO_TEST_CASE( MovingWithoutHighlightDimsToHalf )
{
    RATSNEST_VIEW_ITEM::LINE_STYLE style =
            RATSNEST_VIEW_ITEM::StaticLineStyle( NET_COLOR, HIGHLIGHT, false, false, true );

    BOOST_CHECK( style.color == NET_COLOR.WithAlpha( 0.2 ) );
    BOOST_CHECK_EQUAL( style.widthFactor, 1.0 );
}


BOOST_AUTO_TEST_CASE( NoHighlightKeepsNetColour )
{
    RATSNEST_VIEW_ITEM::LINE_STYLE style =
            RATSNEST_VIEW_ITEM::StaticLineStyle( NET_COLOR, HIGHLIGHT, false, false, false );

    BOOST_CHECK( style.color == NET_COLOR );
    BOOST_CHECK_EQUAL( style.widthFactor, 1.0 );
}


BOOST_AUTO_TEST_SUITE_END()

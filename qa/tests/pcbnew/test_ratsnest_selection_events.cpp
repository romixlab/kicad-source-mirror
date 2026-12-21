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
#include <utility>
#include <vector>

#include <board.h>
#include <footprint.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_view.h>
#include <ratsnest/ratsnest_view_item.h>
#include <tool/actions.h>
#include <tool/tool_manager.h>
#include <tools/board_inspection_tool.h>
#include <tools/pcb_selection_tool.h>


namespace
{

/**
 * The inspection tool with no edit frame: the nets it would pass to the canvas go to a
 * ratsnest item of the test.
 */
class TEST_INSPECTION_TOOL : public BOARD_INSPECTION_TOOL
{
public:
    explicit TEST_INSPECTION_TOOL( RATSNEST_VIEW_ITEM& aRatsnest ) :
            m_ratsnest( aRatsnest )
    {
    }

    /// There is no edit frame to take.
    void Reset( RESET_REASON aReason ) override {}

protected:
    void setRatsnestSelectedNets( std::set<int> aNetCodes ) override
    {
        m_ratsnest.SetSelectedNets( std::move( aNetCodes ) );
    }

private:
    RATSNEST_VIEW_ITEM& m_ratsnest;
};


/**
 * A board with nets 1 to 3 and footprints on them, in a tool manager running the inspection
 * tool's transitions and a selection tool.
 */
struct SELECTION_EVENTS_FIXTURE
{
    SELECTION_EVENTS_FIXTURE() :
            ratsnest( board.GetConnectivity() )
    {
        for( int net = 1; net <= 3; ++net )
            board.Add( new NETINFO_ITEM( &board, wxString::Format( wxT( "N%d" ), net ), net ) );

        u1 = addFootprint( { 1, 2 } );
        u2 = addFootprint( { 3 } );

        mgr.SetEnvironment( &board, &view, nullptr, nullptr, nullptr );

        // ResetTools() sets the transitions, but it also resets every registered tool and
        // PCB_SELECTION_TOOL::Reset() needs an edit frame.  So the inspection tool is reset
        // before the selection tool is registered.
        mgr.RegisterTool( new TEST_INSPECTION_TOOL( ratsnest ) );
        mgr.ResetTools( TOOL_BASE::RUN );

        selTool = new PCB_SELECTION_TOOL;
        mgr.RegisterTool( selTool );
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

        view.Add( fp );
        return fp;
    }

    /// Replace the selection with one footprint, as a click on it does.
    void clickSelect( FOOTPRINT* aFootprint )
    {
        selTool->ClearSelection( true );
        selTool->AddItemToSel( aFootprint, true );
        mgr.ProcessEvent( EVENTS::PointSelectedEvent );
    }

    // The view must outlive the board, so board items unregister from a live view.
    KIGFX::PCB_VIEW     view;
    BOARD               board;
    RATSNEST_VIEW_ITEM  ratsnest;
    TOOL_MANAGER        mgr;
    PCB_SELECTION_TOOL* selTool = nullptr;
    FOOTPRINT*          u1 = nullptr;
    FOOTPRINT*          u2 = nullptr;
};

} // namespace


BOOST_FIXTURE_TEST_SUITE( RatsnestSelectionEvents, SELECTION_EVENTS_FIXTURE )


BOOST_AUTO_TEST_CASE( ClickSelectionHighlightsFootprintNets )
{
    clickSelect( u1 );

    BOOST_CHECK( ratsnest.GetSelectedNets() == std::set<int>( { 1, 2 } ) );

    // A click on another footprint replaces the selection and sends only PointSelectedEvent.
    clickSelect( u2 );

    BOOST_CHECK( ratsnest.GetSelectedNets() == std::set<int>( { 3 } ) );
}


BOOST_AUTO_TEST_CASE( SelectedEventHighlightsFootprintNets )
{
    selTool->AddItemToSel( u1, true );
    selTool->AddItemToSel( u2, true );
    mgr.ProcessEvent( EVENTS::SelectedEvent );

    BOOST_CHECK( ratsnest.GetSelectedNets() == std::set<int>( { 1, 2, 3 } ) );
}


BOOST_AUTO_TEST_CASE( ClearedEventDropsHighlight )
{
    clickSelect( u1 );
    BOOST_REQUIRE( ratsnest.GetSelectedNets() == std::set<int>( { 1, 2 } ) );

    selTool->ClearSelection( true );
    mgr.ProcessEvent( EVENTS::ClearedEvent );

    BOOST_CHECK( ratsnest.GetSelectedNets().empty() );
}


BOOST_AUTO_TEST_CASE( ReplacedSelectionSendsTheEventItsResultNeeds )
{
    BOOST_CHECK( PCB_SELECTION_TOOL::ReplacedSelectionEvent( false, true )
                 == &EVENTS::SelectedEvent );
    BOOST_CHECK( PCB_SELECTION_TOOL::ReplacedSelectionEvent( true, true )
                 == &EVENTS::SelectedEvent );
    BOOST_CHECK( PCB_SELECTION_TOOL::ReplacedSelectionEvent( true, false )
                 == &EVENTS::ClearedEvent );
    BOOST_CHECK( PCB_SELECTION_TOOL::ReplacedSelectionEvent( false, false ) == nullptr );
}


BOOST_AUTO_TEST_CASE( CrossProbeToNothingDropsHighlight )
{
    clickSelect( u1 );
    BOOST_REQUIRE( ratsnest.GetSelectedNets() == std::set<int>( { 1, 2 } ) );

    // A cross-probe whose items are not on the board, as PCB_SELECTION_TOOL::doSyncSelection()
    // runs it.  That needs an edit frame, so its steps are taken here.
    const bool hadItems = !selTool->GetSelection().Empty();
    selTool->ClearSelection( true );

    const TOOL_EVENT* event =
            PCB_SELECTION_TOOL::ReplacedSelectionEvent( hadItems,
                                                        !selTool->GetSelection().Empty() );
    BOOST_REQUIRE( event );
    mgr.ProcessEvent( *event );

    BOOST_CHECK( ratsnest.GetSelectedNets().empty() );
}


BOOST_AUTO_TEST_SUITE_END()

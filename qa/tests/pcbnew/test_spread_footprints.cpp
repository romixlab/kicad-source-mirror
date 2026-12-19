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

#include <memory>
#include <vector>

#include <autorouter/spread_footprints.h>
#include <board.h>
#include <footprint.h>
#include <pcb_shape.h>


namespace
{

int mm( double aValue )
{
    return pcbIUScale.mmToIU( aValue );
}


void addRect( FOOTPRINT* aFootprint, PCB_LAYER_ID aLayer, const VECTOR2I& aStart,
              const VECTOR2I& aEnd )
{
    PCB_SHAPE* shape = new PCB_SHAPE( aFootprint, SHAPE_T::RECTANGLE );
    shape->SetLayer( aLayer );
    shape->SetStart( aStart );
    shape->SetEnd( aEnd );
    shape->SetWidth( mm( 0.05 ) );
    aFootprint->Add( shape );
}


/// The box Pack & Move keeps apart: both courtyards merged, or the outline without text.
BOX2I packedBox( FOOTPRINT* aFootprint )
{
    BOX2I box;

    for( PCB_LAYER_ID layer : { F_CrtYd, B_CrtYd } )
    {
        const SHAPE_POLY_SET& poly = aFootprint->GetCourtyard( layer );

        if( poly.OutlineCount() > 0 )
            box.Merge( poly.BBox() );
    }

    if( box.GetWidth() == 0 )
        box = aFootprint->GetBoundingBox( false );

    return box;
}


/// Distance between two boxes along the axis that separates them most, or negative if they overlap.
int boxGap( const BOX2I& aA, const BOX2I& aB )
{
    int gapX = std::max( aB.GetLeft() - aA.GetRight(), aA.GetLeft() - aB.GetRight() );
    int gapY = std::max( aB.GetTop() - aA.GetBottom(), aA.GetTop() - aB.GetBottom() );
    return std::max( gapX, gapY );
}


struct PACK_FIXTURE
{
    PACK_FIXTURE()
    {
        m_board = std::make_unique<BOARD>();

        // Courtyards of three sizes, each with a fab outline far wider than its courtyard,
        // stacked on top of each other as after a netlist import.
        for( int ii = 0; ii < 9; ++ii )
        {
            FOOTPRINT* fp = new FOOTPRINT( m_board.get() );
            int        half = mm( 0.5 + ( ii % 3 ) );

            fp->SetReference( wxString::Format( wxS( "U%d" ), ii + 1 ) );
            addRect( fp, ii == 4 ? B_CrtYd : F_CrtYd, { -half, -half }, { half, half } );
            addRect( fp, F_Fab, { -half - mm( 6 ), -mm( 0.2 ) }, { half + mm( 6 ), mm( 0.2 ) } );

            m_board->Add( fp );
            m_footprints.push_back( fp );
        }

        // One footprint with no courtyard is packed by its outline.
        FOOTPRINT* bare = new FOOTPRINT( m_board.get() );
        bare->SetReference( wxS( "J1" ) );
        addRect( bare, F_SilkS, { -mm( 2 ), -mm( 1 ) }, { mm( 2 ), mm( 1 ) } );
        m_board->Add( bare );
        m_footprints.push_back( bare );
    }

    std::unique_ptr<BOARD>  m_board;
    std::vector<FOOTPRINT*> m_footprints;
};

} // namespace


BOOST_FIXTURE_TEST_SUITE( SpreadFootprintsPacking, PACK_FIXTURE )


BOOST_AUTO_TEST_CASE( CourtyardsKeepTheGap )
{
    const int gap = mm( 0.25 );

    SpreadFootprints( &m_footprints, { 0, 0 }, false, gap, mm( 1.5 ), true );

    for( size_t ii = 0; ii < m_footprints.size(); ++ii )
    {
        for( size_t jj = ii + 1; jj < m_footprints.size(); ++jj )
        {
            BOX2I a = packedBox( m_footprints[ii] );
            BOX2I b = packedBox( m_footprints[jj] );

            BOOST_TEST_CONTEXT( m_footprints[ii]->GetReference() << " and "
                                << m_footprints[jj]->GetReference() )
            {
                BOOST_CHECK_GE( boxGap( a, b ), gap );
            }
        }
    }
}


BOOST_AUTO_TEST_CASE( CourtyardsPackTighterThanOutlines )
{
    std::vector<FOOTPRINT*> byOutline;

    for( FOOTPRINT* fp : m_footprints )
        byOutline.push_back( static_cast<FOOTPRINT*>( fp->Clone() ) );

    SpreadFootprints( &m_footprints, { 0, 0 }, false, mm( 0.25 ), mm( 1.5 ), true );
    SpreadFootprints( &byOutline, { 0, 0 }, false, mm( 0.25 ), mm( 1.5 ), false );

    BOX2I courtyardArea;
    BOX2I outlineArea;

    for( FOOTPRINT* fp : m_footprints )
        courtyardArea.Merge( packedBox( fp ) );

    for( FOOTPRINT* fp : byOutline )
    {
        outlineArea.Merge( fp->GetBoundingBox( false ) );
        delete fp;
    }

    BOOST_CHECK_LT( courtyardArea.GetArea(), outlineArea.GetArea() );
}


BOOST_AUTO_TEST_SUITE_END()

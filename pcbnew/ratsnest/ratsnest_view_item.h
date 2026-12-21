/*
 * This program source code file is part of KICAD, a free EDA CAD application.
 *
 * Copyright (C) 2013 CERN
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * @author Maciej Suminski <maciej.suminski@cern.ch>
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
 * @brief Class that draws missing connections on a PCB.
 */

#ifndef RATSNEST_VIEW_ITEM_H
#define RATSNEST_VIEW_ITEM_H

#include <memory>
#include <set>
#include <utility>
#include <eda_item.h>
#include <gal/color4d.h>
#include <math/box2.h>
#include <math/vector2d.h>
#include <project/net_settings.h>

class GAL;
class CONNECTIVITY_DATA;
class SELECTION;


class RATSNEST_VIEW_ITEM : public EDA_ITEM
{
public:
    RATSNEST_VIEW_ITEM( std::shared_ptr<CONNECTIVITY_DATA> aData );

    /// @copydoc VIEW_ITEM::ViewBBox()
    const BOX2I ViewBBox() const override;

    /// @copydoc VIEW_ITEM::ViewDraw()
    void ViewDraw( int aLayer, KIGFX::VIEW* aView ) const override;

    /// @copydoc VIEW_ITEM::ViewGetLayers()
    std::vector<int> ViewGetLayers() const override;

    /**
     * Return true when a ratsnest line between @a aSource and @a aTarget can contribute to
     * @a aViewport.
     *
     * The ratsnest is a single entry in the #VIEW R-tree with an infinite bounding box, so the
     * view's own spatial culling stops at the item and never reaches the individual lines.  They
     * are tested here instead.
     *
     * @param aSource is one end of the line in world coordinates.
     * @param aTarget is the other end of the line in world coordinates.
     * @param aViewport is the world coordinate area being repainted.
     * @param aCurved is true when the line is drawn as a curve, which bulges off its chord.
     * @return true if the line has to be drawn.
     */
    static bool LineInViewport( const VECTOR2I& aSource, const VECTOR2I& aTarget,
                                const BOX2D& aViewport, bool aCurved );

    /**
     * Return the doubled Bezier control point used to bow a curved ratsnest line.
     */
    static VECTOR2D CurveControlPoint( const VECTOR2D& aSource, const VECTOR2D& aTarget );

    /**
     * Return the codes of the nets whose ratsnest a selection highlights.
     *
     * These are the nets of the selected pads and of the pads of the selected footprints,
     * including footprints and pads inside selected groups.  Other items and the unconnected
     * net (code 0) do not count.
     */
    static std::set<int> SelectionNetCodes( const SELECTION& aSelection );

    /**
     * Return the nets whose static ratsnest is brightened, with the rest dimmed.
     *
     * @param aHighlighted are the nets of the net highlight.
     * @param aSelected are the nets of the selection, see SelectionNetCodes().
     * @param aHighlightSelected is the "Highlight ratsnest of selected footprints" option.
     * @param aMoving is true while items move and draw their own dynamic ratsnest, which is then
     *                the one to stand out, so the selection adds no nets.
     */
    static std::set<int> HighlightedNets( const std::set<int>& aHighlighted,
                                          const std::set<int>& aSelected,
                                          bool aHighlightSelected, bool aMoving );

    /// How the highlighted ratsnest is drawn, from the colour theme and the display options.
    struct HIGHLIGHT_STYLE
    {
        KIGFX::COLOR4D color;        ///< Colour of highlighted lines.
        double         widthFactor;  ///< Thickness of highlighted lines, as a multiple.
        double         dimFactor;    ///< Alpha of the other lines while a highlight is active,
                                     ///< as a fraction of their own.
    };

    /// How the lines of one net's static ratsnest are stroked.
    struct LINE_STYLE
    {
        KIGFX::COLOR4D color;
        double         widthFactor;  ///< Thickness, as a multiple of the ratsnest thickness.
    };

    /**
     * Return how the static ratsnest of a net is stroked.
     *
     * A highlighted net takes the highlight colour, which overrides its own colour, and the
     * highlight width.  While a highlight is active the other nets are dimmed by the highlight
     * dim factor; while items move and no highlight is active they are dimmed to half their alpha.
     *
     * @param aNetColor is the net's colour: its net or net class colour, or the ratsnest colour.
     * @param aHighlight is how the highlighted ratsnest is drawn.
     * @param aHighlighted is true if this net is highlighted.
     * @param aHighlightActive is true if any net is highlighted.
     * @param aMoving is true while items move and draw their own dynamic ratsnest.
     */
    static LINE_STYLE StaticLineStyle( const KIGFX::COLOR4D& aNetColor,
                                       const HIGHLIGHT_STYLE& aHighlight, bool aHighlighted,
                                       bool aHighlightActive, bool aMoving );

    /**
     * Set the nets whose ratsnest is brightened, with the rest dimmed, as for a net highlight.
     *
     * They are drawn so only while the "Highlight ratsnest of selected footprints" display
     * option is on and no items are being moved.
     */
    void SetSelectedNets( std::set<int> aNetCodes ) { m_selectedNets = std::move( aNetCodes ); }

    const std::set<int>& GetSelectedNets() const { return m_selectedNets; }

    bool HitTest( const VECTOR2I& aPoint, int aAccuracy = 0 ) const override
    {
        return false;   // Not selectable
    }

#if defined(DEBUG)
    /// @copydoc EDA_ITEM::Show()
    void Show( int x, std::ostream& st ) const override { }
#endif

    virtual wxString GetClass() const override
    {
        return wxT( "RATSNEST_VIEW_ITEM" );
    }

protected:
    std::shared_ptr<CONNECTIVITY_DATA> m_data;      ///< Object containing ratsnest data.
    std::set<int>                      m_selectedNets; ///< Nets of the selected footprints.
};


#endif /* RATSNEST_VIEW_ITEM_H */

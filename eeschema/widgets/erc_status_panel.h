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

#pragma once

#include <array>

#include <kiid.h>
#include <erc/erc_settings.h>

#include <wx/panel.h>

class SCH_EDIT_FRAME;
class ERC_STATUS_CHIP;


/**
 * The ERC counters in the schematic editor's status bar: a coloured dot and a count for each of
 * errors, warnings, suggestions, info and layout, in the colours of their markers.  Clicking a counter
 * goes to the next marker of its kind, across sheets, and back to the first after the last;
 * right-clicking goes to the previous one.
 */
class ERC_STATUS_PANEL : public wxPanel
{
public:
    ERC_STATUS_PANEL( wxWindow* aParent, SCH_EDIT_FRAME* aFrame );

    /// Count the markers again and show the counts in the current colour theme.
    void Recount();

    /// Go to the marker of a kind \a aStep places (+1 next, -1 previous) from the last one gone to.
    void GoTo( ERC_MARKER_KIND aKind, int aStep );

private:
    /// The kinds counted, left to right.
    static constexpr std::array<ERC_MARKER_KIND, 5> KINDS = { ERC_MARKER_KIND::ERROR,
                                                              ERC_MARKER_KIND::WARNING,
                                                              ERC_MARKER_KIND::SUGGESTION,
                                                              ERC_MARKER_KIND::INFO,
                                                              ERC_MARKER_KIND::LAYOUT };

    SCH_EDIT_FRAME*                     m_frame;
    std::array<ERC_STATUS_CHIP*, 5>     m_chips;

    /// The marker of each kind gone to last.
    std::array<KIID, ERC_MARKER_KIND_COUNT> m_last;
};

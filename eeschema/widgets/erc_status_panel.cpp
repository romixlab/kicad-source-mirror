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

#include <widgets/erc_status_panel.h>

#include <sch_edit_frame.h>
#include <sch_marker.h>
#include <settings/color_settings.h>

#include <wx/dcclient.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include <functional>


/**
 * One counter: a dot in its kind's marker colour and the count beside it.  A left click calls back
 * with +1, a right click with -1; at zero the dot is hollow and the count dimmed.
 */
class ERC_STATUS_CHIP : public wxPanel
{
public:
    ERC_STATUS_CHIP( wxWindow* aParent, std::function<void( int )> aOnClick, const wxString& aLabel ) :
            wxPanel( aParent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                     wxTAB_TRAVERSAL | wxFULL_REPAINT_ON_RESIZE ),
            m_count( 0 ),
            m_label( aLabel ),
            m_onClick( std::move( aOnClick ) )
    {
        SetCursor( wxCursor( wxCURSOR_HAND ) );

        Bind( wxEVT_PAINT, &ERC_STATUS_CHIP::onPaint, this );
        Bind( wxEVT_LEFT_UP,
              [this]( wxMouseEvent& )
              {
                  if( m_onClick )
                      m_onClick( 1 );
              } );
        Bind( wxEVT_RIGHT_UP,
              [this]( wxMouseEvent& )
              {
                  if( m_onClick )
                      m_onClick( -1 );
              } );

        fitToText();
    }

    void Set( int aCount, const KIGFX::COLOR4D& aColour, const wxString& aTip )
    {
        m_count = aCount;
        m_colour = aColour.WithAlpha( 1.0 ).ToColour();
        SetToolTip( aTip );
        fitToText();
        Refresh();
    }

private:
    wxString text() const
    {
        return m_label.IsEmpty() ? wxString::Format( wxS( "%d" ), m_count )
                                 : wxString::Format( wxS( "%s %d" ), m_label, m_count );
    }

    void fitToText()
    {
        wxClientDC dc( this );
        dc.SetFont( GetParent()->GetFont() );

        // Room for four digits keeps the counters from shifting as counts change.
        wxSize textSize = dc.GetTextExtent( m_label.IsEmpty() ? wxString( wxS( "9999" ) )
                                                              : m_label + wxS( " 9999" ) );
        textSize.IncTo( dc.GetTextExtent( text() ) );
        int    dot = dotSize( textSize.y );

        wxSize size( dot + gap( textSize.y ) + textSize.x, textSize.y );
        SetMinSize( size );
        SetSize( size );
    }

    static int dotSize( int aTextHeight ) { return std::max( 6, aTextHeight * 2 / 3 ); }
    static int gap( int aTextHeight ) { return std::max( 3, aTextHeight / 4 ); }

    void onPaint( wxPaintEvent& )
    {
        // The status bar's theme draws the background, as for its other buttons.
        wxPaintDC dc( this );
        dc.SetFont( GetParent()->GetFont() );

        wxSize  client = GetClientSize();
        wxSize  textSize = dc.GetTextExtent( text() );
        int     dot = dotSize( textSize.y );
        wxPoint centre( dot / 2, client.y / 2 );

        dc.SetPen( wxPen( m_colour, std::max( 1, dot / 6 ) ) );
        dc.SetBrush( m_count > 0 ? wxBrush( m_colour ) : *wxTRANSPARENT_BRUSH );
        dc.DrawCircle( centre, dot / 2 - 1 );

        wxColour textColour = wxSystemSettings::GetColour( wxSYS_COLOUR_BTNTEXT );

        if( m_count == 0 )
            textColour = wxSystemSettings::GetColour( wxSYS_COLOUR_GRAYTEXT );

        dc.SetTextForeground( textColour );
        dc.DrawText( text(), dot + gap( textSize.y ), ( client.y - textSize.y ) / 2 );
    }

    int                   m_count;
    wxString              m_label;    ///< Shown before the count, for a counter of its own source
    wxColour              m_colour;
    std::function<void( int )> m_onClick;
};


ERC_STATUS_PANEL::ERC_STATUS_PANEL( wxWindow* aParent, SCH_EDIT_FRAME* aFrame ) :
        wxPanel( aParent, wxID_ANY ),
        m_frame( aFrame ),
        m_chips{},
        m_run( nullptr )
{
    m_last.fill( niluuid );
    SetFont( aParent->GetFont() );

    wxBoxSizer* sizer = new wxBoxSizer( wxHORIZONTAL );

    for( int i = 0; i < SLOTS; ++i )
    {
        m_chips[i] = new ERC_STATUS_CHIP( this,
                                          [this, i]( int aStep )
                                          {
                                              GoTo( i, aStep );
                                          },
                                          i == KICAD_SLOT ? wxString( wxS( "KiCad" ) ) : wxString() );

        // KiCad's own findings stand apart from better_erc's
        sizer->Add( m_chips[i], 0, wxALIGN_CENTER_VERTICAL | ( i > 0 ? wxLEFT : 0 ),
                    i == KICAD_SLOT ? 20 : 8 );
    }

    // Before ERC has run the counts would read as a clean schematic: offer the run instead
    m_run = new wxStaticText( this, wxID_ANY, _( "Run ERC" ) );
    m_run->SetFont( GetFont().Underlined() );
    m_run->SetCursor( wxCursor( wxCURSOR_HAND ) );
    m_run->SetToolTip( _( "ERC has not run on this schematic yet; click to run it" ) );
    m_run->Bind( wxEVT_LEFT_UP,
                 [this]( wxMouseEvent& )
                 {
                     m_frame->RunErcQuietly();
                 } );
    sizer->Add( m_run, 0, wxALIGN_CENTER_VERTICAL );

    SetSizer( sizer );
    Recount();
}


int ERC_STATUS_PANEL::slotOf( SCH_MARKER* aMarker ) const
{
    int code = aMarker->GetRCItem()->GetErrorCode();

#ifdef KICAD_BERC
    if( code >= ERCE_BERC_ERROR && code <= ERCE_BERC_LAYOUT )
    {
        ERC_MARKER_KIND kind = ErcMarkerKind( code, m_frame->Schematic().ErcSettings().GetSeverity( code ) );

        for( size_t i = 0; i < KINDS.size(); ++i )
        {
            if( KINDS[i] == kind )
                return static_cast<int>( i );
        }
    }
#endif

    return KICAD_SLOT;
}


void ERC_STATUS_PANEL::Recount()
{
    SHEETLIST_ERC_ITEMS_PROVIDER provider( &m_frame->Schematic() );
    provider.SetSeverities( RPT_SEVERITY_ERROR | RPT_SEVERITY_WARNING | RPT_SEVERITY_INFO );

    COLOR_SETTINGS*        colours = m_frame->GetColorSettings();
    std::array<int, SLOTS> counts{};
    ERC_MARKER_KIND        kicadWorst = ERC_MARKER_KIND::INFO;
    int                    total = provider.GetCount();

    for( int i = 0; i < total; ++i )
    {
        SCH_MARKER* marker = provider.GetMarker( i );
        int         slot = slotOf( marker );

        counts[slot]++;

        if( slot == KICAD_SLOT )
        {
            int             code = marker->GetRCItem()->GetErrorCode();
            ERC_MARKER_KIND kind = ErcMarkerKind( code, m_frame->Schematic().ErcSettings().GetSeverity( code ) );

            if( kind == ERC_MARKER_KIND::ERROR || ( kind == ERC_MARKER_KIND::WARNING
                                                    && kicadWorst != ERC_MARKER_KIND::ERROR ) )
            {
                kicadWorst = kind;
            }
        }
    }

    bool counted = m_frame->ErcHasRun() || total > 0;

    m_run->Show( !counted );

    for( ERC_STATUS_CHIP* chip : m_chips )
        chip->Show( counted );

    const wxString steps = _( "click for the next one, right-click for the previous" );

    for( size_t i = 0; i < KINDS.size(); ++i )
    {
        wxString what;

        switch( KINDS[i] )
        {
        case ERC_MARKER_KIND::ERROR:      what = _( "better_erc errors" );                                break;
        case ERC_MARKER_KIND::WARNING:    what = _( "better_erc warnings" );                              break;
        case ERC_MARKER_KIND::SUGGESTION: what = _( "better_erc suggestions" );                           break;
        case ERC_MARKER_KIND::LAYOUT:     what = _( "better_erc layout findings (how the drawing looks)" ); break;
        default:                          what = _( "better_erc info notes" );                            break;
        }

        m_chips[i]->Set( counts[i], colours->GetColor( SCH_MARKER::KindLayer( KINDS[i] ) ),
                         wxString::Format( wxS( "%d %s; %s" ), counts[i], what, steps ) );
    }

    m_chips[KICAD_SLOT]->Set( counts[KICAD_SLOT], colours->GetColor( SCH_MARKER::KindLayer( kicadWorst ) ),
                              wxString::Format( _( "%d findings of KiCad's own ERC; %s" ), counts[KICAD_SLOT],
                                                steps ) );

    Layout();
    GetSizer()->SetSizeHints( this );
}


void ERC_STATUS_PANEL::GoTo( int aSlot, int aStep )
{
    SHEETLIST_ERC_ITEMS_PROVIDER provider( &m_frame->Schematic() );
    provider.SetSort( ERC_SORT::SHEET );
    provider.SetSeverities( RPT_SEVERITY_ERROR | RPT_SEVERITY_WARNING | RPT_SEVERITY_INFO );

    std::vector<int> mine;

    for( int i = 0; i < provider.GetCount(); ++i )
    {
        if( slotOf( provider.GetMarker( i ) ) == aSlot )
            mine.push_back( i );
    }

    int count = static_cast<int>( mine.size() );

    if( count == 0 )
    {
        wxBell();
        return;
    }

    KIID& last = m_last[aSlot];
    // With none gone to yet, forward starts at the first and back at the last
    int   next = aStep > 0 ? 0 : count - 1;

    for( int i = 0; i < count; ++i )
    {
        if( provider.GetMarker( mine[i] )->m_Uuid == last )
        {
            next = ( i + aStep + count ) % count;
            break;
        }
    }

    SCH_MARKER*    marker = provider.GetMarker( mine[next] );
    SCH_SHEET_PATH sheet = provider.GetSheet( mine[next] );

    last = marker->m_Uuid;
    m_frame->FocusOnErcMarker( marker, sheet );
}

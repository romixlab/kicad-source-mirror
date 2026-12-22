/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright (C) 2023 Mark Roszko <mark.roszko@gmail.com>
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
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

#include <wx/button.h>
#include <wx/statusbr.h>
#include <wx/gauge.h>
#include <wx/stattext.h>
#include <wx/tokenzr.h>
#include <fmt/format.h>
#include <array>
#include <ranges>
#include <widgets/kistatusbar.h>
#include <widgets/wx_html_report_box.h>
#include <widgets/bitmap_button.h>
#include <widgets/ui_common.h>
#include <pgm_base.h>
#include <background_jobs_monitor.h>
#include <notifications_manager.h>
#include <bitmaps.h>
#include <reporter.h>
#include <dialog_HTML_reporter_base.h>
#include <trace_helpers.h>
#include <wx/dcclient.h>
#include <wx/graphics.h>
#include <wx/settings.h>
#include <memory>


class STATUSBAR_WARNING_REPORTER_DIALOG : public DIALOG_HTML_REPORTER
{
public:
    STATUSBAR_WARNING_REPORTER_DIALOG( wxWindow* aParent, KISTATUSBAR* aStatusBar ) :
            DIALOG_HTML_REPORTER( aParent, wxID_ANY, _( "Messages" ) ),
            m_statusBar( aStatusBar )
    {
        m_clearButton = new wxButton( this, wxID_CLEAR, _( "Clear" ) );
        m_clearButton->Bind( wxEVT_BUTTON,
                             &STATUSBAR_WARNING_REPORTER_DIALOG::onClearButtonClick, this );

        m_sdbSizer->Insert( 0, m_clearButton, 0, wxALL, 5 );
        GetSizer()->Layout();
        GetSizer()->Fit( this );
    }

private:
    void onClearButtonClick( wxCommandEvent& aEvent )
    {
        if( m_statusBar )
            m_statusBar->ClearWarningMessages();

        EndModal( wxID_CLEAR );
    }

private:
    KISTATUSBAR* m_statusBar;
    wxButton*    m_clearButton;
};


KISTATUSBAR::KISTATUSBAR( int aNumberFields, wxWindow* parent, wxWindowID id, STYLE_FLAGS aFlags ) :
        wxStatusBar( parent, id, wxSTB_SIZEGRIP | wxSTB_ELLIPSIZE_MIDDLE | wxSTB_SHOW_TIPS | wxFULL_REPAINT_ON_RESIZE ),
        m_backgroundStopButton( nullptr ),
        m_notificationsButton( nullptr ),
        m_warningButton( nullptr ),
        m_customControl( nullptr ),
        m_normalFieldsCount( aNumberFields ),
        m_styleFlags( aFlags )
{
#ifdef __WXOSX__
    // we need +1 extra field on OSX to offset from the rounded corner on the right
    // OSX doesn't use resize grippers like the other platforms and the statusbar field
    // includes the rounded part
    int extraFields = 3;
#else
    int extraFields = 2;
#endif

    bool showNotification = ( m_styleFlags & NOTIFICATION_ICON );
    bool showCancel = ( m_styleFlags & CANCEL_BUTTON );
    bool showWarning = ( m_styleFlags & WARNING_ICON );

    if( showCancel )
        extraFields++;

    if( showWarning )
        extraFields++;

    if( showNotification )
        extraFields++;

    if( m_styleFlags & CUSTOM_FIELD )
        extraFields++;

    m_backgroundTxt = new wxStaticText( this, wxID_ANY, wxT( "" ), wxDefaultPosition,
                                        wxDefaultSize, wxALIGN_RIGHT | wxST_NO_AUTORESIZE );

    m_backgroundProgressBar = new wxGauge( this, wxID_ANY, 100, wxDefaultPosition, wxDefaultSize,
                                           wxGA_HORIZONTAL | wxGA_SMOOTH );

    if( showCancel )
    {
        m_backgroundStopButton = new wxButton( this, wxID_ANY, "X", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT );
    }

    if( showNotification )
    {
        m_notificationsButton = new BITMAP_BUTTON( this, wxID_ANY, wxNullBitmap, wxDefaultPosition,
                                                   wxDefaultSize, wxBU_EXACTFIT );

        m_notificationsButton->SetPadding( 0 );
        m_notificationsButton->SetBitmap( KiBitmapBundle( BITMAPS::notifications ) );
        m_notificationsButton->SetShowBadge( true );
        m_notificationsButton->SetBitmapCentered( true );

        m_notificationsButton->Bind( wxEVT_BUTTON, &KISTATUSBAR::onNotificationsIconClick, this );
    }

    if( showWarning )
    {
        m_warningButton = new BITMAP_BUTTON( this, wxID_ANY, wxNullBitmap, wxDefaultPosition,
                                             wxDefaultSize, wxBU_EXACTFIT );

        m_warningButton->SetPadding( 0 );
        m_warningButton->SetBitmap( KiBitmapBundle( BITMAPS::small_warning ) );
        m_warningButton->SetBitmapCentered( true );
        m_warningButton->SetToolTip( _( "View load messages" ) );
        m_warningButton->Hide();


        m_warningButton->Bind( wxEVT_BUTTON, &KISTATUSBAR::onLoadWarningsIconClick, this );
    }

    m_fieldWidths.assign( aNumberFields + extraFields, -1 );

#ifdef __WXOSX__
    // offset from the right edge
    int padding = KIUI::GetTextSize( wxT( "M" ), this ).x;
    m_fieldWidths[aNumberFields + extraFields - 1] = padding;
#endif

    SetFieldsCount( m_fieldWidths.size(), m_fieldWidths.data() );

    std::vector<int> styles( aNumberFields + extraFields, wxSB_FLAT );
    SetStatusStyles( styles.size(), styles.data() );

    Bind( wxEVT_SIZE, &KISTATUSBAR::onSize, this );
    m_backgroundProgressBar->Bind( wxEVT_LEFT_DOWN, &KISTATUSBAR::onBackgroundProgressClick, this );

    HideBackgroundProgressBar();
    Layout();
}


KISTATUSBAR::~KISTATUSBAR()
{
    if( m_notificationsButton )
        m_notificationsButton->Unbind( wxEVT_BUTTON, &KISTATUSBAR::onNotificationsIconClick, this );

    if( m_warningButton )
        m_warningButton->Unbind( wxEVT_BUTTON, &KISTATUSBAR::onLoadWarningsIconClick, this );

    Unbind( wxEVT_SIZE, &KISTATUSBAR::onSize, this );
    m_backgroundProgressBar->Unbind( wxEVT_LEFT_DOWN, &KISTATUSBAR::onBackgroundProgressClick,
                                     this );
}


void KISTATUSBAR::onNotificationsIconClick( wxCommandEvent& aEvent )
{
    wxCHECK( m_notificationsButton, /* void */ );
    wxPoint pos = m_notificationsButton->GetScreenPosition();

    wxRect r;
    if( std::optional<int> idx = fieldIndex( FIELD::NOTIFICATION ) )
    {
        GetFieldRect( m_normalFieldsCount + *idx, r );
        pos.x += r.GetWidth();
    }

    Pgm().GetNotificationsManager().ShowList( this, pos );
}


void KISTATUSBAR::onBackgroundProgressClick( wxMouseEvent& aEvent )
{
    wxPoint pos = m_backgroundProgressBar->GetScreenPosition();

    wxRect r;
    if( std::optional<int> idx = fieldIndex( FIELD::BGJOB_GAUGE ) )
    {
        GetFieldRect( m_normalFieldsCount + *idx, r );
        pos.x += r.GetWidth();
    }

    Pgm().GetBackgroundJobMonitor().ShowList( this, pos );
}


void KISTATUSBAR::onSize( wxSizeEvent& aEvent )
{
    // Text can measure differently since the window has come to its monitor
    fitReadouts();
    applyFieldWidths();
    layoutControls();
}


void KISTATUSBAR::layoutControls()
{
    constexpr int padding = 5;

    wxRect r;
    int sbField = m_normalFieldsCount + *fieldIndex( FIELD::BGJOB_LABEL );

    if( sbField >= 0 && sbField < GetFieldsCount() )
    {
        GetFieldRect( m_normalFieldsCount + *fieldIndex( FIELD::BGJOB_LABEL ), r );
        int x = r.GetLeft();
        int y = r.GetTop();
        int textHeight = KIUI::GetTextSize( wxT( "bp" ), this ).y;

        if( r.GetHeight() > textHeight )
            y += ( r.GetHeight() - textHeight ) / 2;

        m_backgroundTxt->SetPosition( { x, y } );
        m_backgroundTxt->SetSize( r.GetWidth(), textHeight );
        updateBackgroundText();
    }

    sbField = m_normalFieldsCount + *fieldIndex( FIELD::BGJOB_GAUGE );

    if( sbField >= 0 && sbField < GetFieldsCount() )
    {
        GetFieldRect( m_normalFieldsCount + *fieldIndex( FIELD::BGJOB_GAUGE ), r );
        int x = r.GetLeft();
        int y = r.GetTop();
        int w = r.GetWidth();
        int h = r.GetHeight();
        wxSize buttonSize( 0, 0 );

        if( m_backgroundStopButton )
        {
            buttonSize = m_backgroundStopButton->GetEffectiveMinSize();
            m_backgroundStopButton->SetPosition( { x + w - buttonSize.GetWidth(), y } );
            m_backgroundStopButton->SetSize( buttonSize.GetWidth(), h );
            buttonSize.x += padding;
        }

        m_backgroundProgressBar->SetPosition( { x + padding, y } );
        m_backgroundProgressBar->SetSize( w - buttonSize.GetWidth() - padding, h );

        if( m_notificationsButton )
        {
            sbField = m_normalFieldsCount + *fieldIndex( FIELD::NOTIFICATION );

            if( sbField >= 0 && sbField < GetFieldsCount() )
            {
                GetFieldRect( m_normalFieldsCount + *fieldIndex( FIELD::NOTIFICATION ), r );
                x = r.GetLeft();
                y = r.GetTop();
                h = r.GetHeight();
                buttonSize = m_notificationsButton->GetEffectiveMinSize();
                m_notificationsButton->SetPosition( { x, y } );
                m_notificationsButton->SetSize( buttonSize.GetWidth() + 6, h );
            }
        }
    }

    if( m_customControl )
    {
        sbField = m_normalFieldsCount + *fieldIndex( FIELD::CUSTOM );

        if( sbField >= 0 && sbField < GetFieldsCount() )
        {
            GetFieldRect( sbField, r );
            wxSize size = m_customControl->GetBestSize();
            int    h = std::min( size.y, r.GetHeight() );

            m_customControl->SetPosition( { r.GetLeft(), r.GetTop() + ( r.GetHeight() - h ) / 2 } );
            m_customControl->SetSize( size.x, h );
        }
    }

    if( m_warningButton )
    {
        sbField = m_normalFieldsCount + *fieldIndex( FIELD::WARNING );

        if( sbField >= 0 && sbField < GetFieldsCount() )
        {
            GetFieldRect( m_normalFieldsCount + *fieldIndex( FIELD::WARNING ), r );
            int x = r.GetLeft();
            int y = r.GetTop();
            int h = r.GetHeight();
            wxSize buttonSize = m_warningButton->GetEffectiveMinSize();
            m_warningButton->SetPosition( { x, y } );
            m_warningButton->SetSize( buttonSize.GetWidth() + 6, h );
        }
    }
}


void KISTATUSBAR::ShowBackgroundProgressBar( bool aCancellable )
{
    m_backgroundProgressBar->Show();

    if( m_backgroundStopButton )
        m_backgroundStopButton->Show( aCancellable );

    updateAuxFieldWidths();
}


void KISTATUSBAR::HideBackgroundProgressBar()
{
    m_backgroundProgressBar->Hide();

    if( m_backgroundStopButton )
        m_backgroundStopButton->Hide();

    updateAuxFieldWidths();
}


void KISTATUSBAR::SetBackgroundProgress( int aAmount )
{
    int range = m_backgroundProgressBar->GetRange();

    if( aAmount > range )
        aAmount = range;

    m_backgroundProgressBar->SetValue( aAmount );
}


void KISTATUSBAR::SetBackgroundProgressMax( int aAmount )
{
    m_backgroundProgressBar->SetRange( aAmount );
}


void KISTATUSBAR::SetBackgroundStatusText( const wxString& aTxt )
{
    m_backgroundRawText = aTxt;
    updateBackgroundText();

    // When there are multiple normal fields, the last normal field (typically used for
    // file watcher status on Windows) can visually overlap with the background job label
    // since both have variable width. Save and clear that field when showing background
    // text, and restore it when the background text is cleared.
    if( m_normalFieldsCount > 1 )
    {
        int      adjacentField = m_normalFieldsCount - 1;
        wxString currentText = GetStatusText( adjacentField );

        if( !aTxt.empty() )
        {
            if( !currentText.empty() )
                m_savedStatusText = currentText;

            SetStatusText( wxEmptyString, adjacentField );
        }
        else if( !m_savedStatusText.empty() )
        {
            SetStatusText( m_savedStatusText, adjacentField );
            m_savedStatusText.clear();
        }
    }
}


void KISTATUSBAR::updateAuxFieldWidths()
{
    if( m_fieldWidths.empty() )
        return;

    int padding = KIUI::GetTextSize( wxT( "M" ), this ).x;

    // The background job label and gauge only carry content while a job is running. When idle
    // they must collapse to zero so they do not consume stretch reserved for the normal fields.
    bool jobActive = m_backgroundProgressBar && m_backgroundProgressBar->IsShown();

    if( std::optional<int> idx = fieldIndex( FIELD::BGJOB_LABEL ) )
        m_fieldWidths[m_normalFieldsCount + *idx] = jobActive ? -1 : 0;

    if( std::optional<int> idx = fieldIndex( FIELD::BGJOB_GAUGE ) )
        m_fieldWidths[m_normalFieldsCount + *idx] = jobActive ? 75 : 0;

    if( std::optional<int> idx = fieldIndex( FIELD::BGJOB_CANCEL ) )
    {
        if( m_backgroundStopButton && m_backgroundStopButton->IsShown() )
            m_fieldWidths[m_normalFieldsCount + *idx] = m_backgroundStopButton->GetSize().x + padding;
        else
            m_fieldWidths[m_normalFieldsCount + *idx] = 0;
    }

    if( std::optional<int> idx = fieldIndex( FIELD::CUSTOM ) )
    {
        if( m_customControl && m_customControl->IsShown() )
            m_fieldWidths[m_normalFieldsCount + *idx] = m_customControl->GetBestSize().x + padding;
        else
            m_fieldWidths[m_normalFieldsCount + *idx] = 0;
    }

    if( std::optional<int> idx = fieldIndex( FIELD::WARNING ) )
    {
        if( m_warningButton && m_warningButton->IsShown() )
            m_fieldWidths[m_normalFieldsCount + *idx] = m_warningButton->GetSize().x + padding;
        else
            m_fieldWidths[m_normalFieldsCount + *idx] = 0;
    }

    if( std::optional<int> idx = fieldIndex( FIELD::NOTIFICATION ) )
    {
        if( m_notificationsButton && m_notificationsButton->IsShown() )
            m_fieldWidths[m_normalFieldsCount + *idx] = m_notificationsButton->GetSize().x + padding;
        else
            m_fieldWidths[m_normalFieldsCount + *idx] = 0;
    }

    SetStatusWidths( static_cast<int>( m_fieldWidths.size() ), m_fieldWidths.data() );
    layoutControls();
    updateBackgroundText();
}


void KISTATUSBAR::updateBackgroundText()
{
    wxRect r;

    if( !GetFieldRect( m_normalFieldsCount + *fieldIndex( FIELD::BGJOB_LABEL ), r ) )
        return;

    wxString text = m_backgroundRawText;

    if( !text.empty() && r.GetWidth() > 4 )
    {
        wxClientDC dc( this );
        int margin = KIUI::GetTextSize( wxT( "XX" ), this ).x;
        text = wxControl::Ellipsize( text, dc, wxELLIPSIZE_END, std::max( 0, r.GetWidth() - margin ) );
    }

    m_backgroundTxt->SetLabel( text );
}


void KISTATUSBAR::SetNotificationCount( int aCount )
{
    wxCHECK( m_notificationsButton, /* void */ );
    wxString cnt = "";

    if( aCount > 0 )
        cnt = fmt::format( "{}", aCount );

    m_notificationsButton->SetBadgeText( cnt );

    // force a repaint or it wont until it gets activity
    Refresh();
}


void KISTATUSBAR::AddWarningMessages( const wxString& aSource, const wxString& aMessages )
{
    {
        std::lock_guard<std::mutex> lock( m_warningMutex );

        wxStringTokenizer tokenizer( aMessages, wxS( "\n" ), wxTOKEN_STRTOK );

        while( tokenizer.HasMoreTokens() )
        {
            LOAD_MESSAGE msg;
            msg.message = tokenizer.GetNextToken();
            msg.severity = RPT_SEVERITY_WARNING;  // Default to warning for font substitutions
            m_warningMessages[aSource].push_back( msg );
        }
    }

    updateWarningUI();
}


void KISTATUSBAR::AddWarningMessages( const wxString& aSource, const std::vector<LOAD_MESSAGE>& aMessages )
{
    wxLogTrace( traceLibraries, "KISTATUSBAR::AddWarningMessages: this=%p, count=%zu",
                this, aMessages.size() );

    if( aMessages.empty() )
        return;

    size_t totalMessageCount = 0;

    {
        std::lock_guard<std::mutex> lock( m_warningMutex );
        m_warningMessages[aSource].insert( m_warningMessages[aSource].end(), aMessages.begin(), aMessages.end() );

        for( const auto& [source, messages] : m_warningMessages )
            totalMessageCount += messages.size();
    }

    wxLogTrace( traceLibraries, "  -> total messages now=%zu", totalMessageCount );

    // Update UI on main thread
    wxLogTrace( traceLibraries, "  -> calling CallAfter for updateWarningUI" );
    CallAfter( [this]() { updateWarningUI(); } );
}


size_t KISTATUSBAR::GetLoadWarningCount() const
{
    std::lock_guard<std::mutex> lock( m_warningMutex );

    size_t count = 0;

    for( const auto& [source, messages] : m_warningMessages )
        count += messages.size();

    return count;
}


void KISTATUSBAR::updateWarningUI()
{
    wxLogTrace( traceLibraries, "KISTATUSBAR::updateWarningUI: this=%p, m_warningButton=%p",
                this, m_warningButton );

    if( !m_warningButton )
    {
        wxLogTrace( traceLibraries, "  -> no warning button, returning early" );
        return;
    }

    size_t messageCount;
    {
        std::lock_guard<std::mutex> lock( m_warningMutex );

        messageCount = 0;

        for( const std::vector<LOAD_MESSAGE>& messages : m_warningMessages | std::views::values )
            messageCount += messages.size();
    }

    wxLogTrace( traceLibraries, "  -> message count=%zu, showing button=%s",
                messageCount, messageCount > 0 ? "true" : "false" );

    m_warningButton->Show( messageCount > 0 );
    m_warningButton->SetShowBadge( messageCount > 0 );
    updateAuxFieldWidths();

    if( messageCount > 0 )
    {
        m_warningButton->SetToolTip( wxString::Format( _( "View %zu message(s)" ), messageCount ) );

        // Show count badge on the warning button
        wxString badgeText = messageCount > 99
                ? wxString( "99+" )
                : wxString::Format( wxS( "%zu" ), messageCount );
        m_warningButton->SetBadgeText( badgeText );

        wxLogTrace( traceLibraries, "  -> badge set to '%s'", badgeText );
    }
    else
    {
        m_warningButton->SetBadgeText( wxEmptyString );
        m_warningButton->SetToolTip( _( "View messages" ) );
    }

    Layout();
    Refresh();
}


void KISTATUSBAR::ClearWarningMessages( const wxString& aSource )
{
    {
        std::lock_guard<std::mutex> lock( m_warningMutex );

        if( aSource.IsEmpty() )
            m_warningMessages.clear();
        else if( auto it = m_warningMessages.find( aSource ); it != m_warningMessages.end() )
                m_warningMessages.erase( it );
    }

    updateWarningUI();
}


void KISTATUSBAR::onLoadWarningsIconClick( wxCommandEvent& aEvent )
{
    // Copy messages under lock to avoid holding lock during modal dialog
    std::unordered_map<wxString, std::vector<LOAD_MESSAGE>> messages;
    {
        std::lock_guard<std::mutex> lock( m_warningMutex );
        messages = m_warningMessages;
    }

    if( messages.empty() )
        return;

    STATUSBAR_WARNING_REPORTER_DIALOG dlg( GetParent(), this );

    for( const std::vector<LOAD_MESSAGE>& source : std::views::values( messages ) )
        for( const LOAD_MESSAGE& msg : source )
            dlg.m_Reporter->Report( msg.message, msg.severity );

    dlg.m_Reporter->Flush();
    dlg.ShowModal();
}


std::optional<int> KISTATUSBAR::fieldIndex( FIELD aField ) const
{
    // The extra fields left to right, each with the style flag it needs (0: always there).
    static const std::pair<FIELD, int> fields[] = { { FIELD::BGJOB_LABEL, 0 },
                                                    { FIELD::BGJOB_GAUGE, 0 },
                                                    { FIELD::BGJOB_CANCEL, CANCEL_BUTTON },
                                                    { FIELD::CUSTOM, CUSTOM_FIELD },
                                                    { FIELD::WARNING, WARNING_ICON },
                                                    { FIELD::NOTIFICATION, NOTIFICATION_ICON } };

    int index = 0;

    for( const auto& [field, flag] : fields )
    {
        bool present = flag == 0 || ( m_styleFlags & flag );

        if( field == aField )
            return present ? std::optional<int>( index ) : std::nullopt;

        if( present )
            index++;
    }

    return std::nullopt;
}


void KISTATUSBAR::SetCustomControl( wxWindow* aControl )
{
    wxCHECK( m_styleFlags & CUSTOM_FIELD, /* void */ );

    m_customControl = aControl;
    updateAuxFieldWidths();
}


void KISTATUSBAR::SetStatusWidths( int aSize, const int* aWidths )
{
    m_fieldWidths = std::vector<int>( aWidths, aWidths + aSize );
    m_shownWidths.clear();
    applyFieldWidths();
}


std::vector<int> KISTATUSBAR::CollapseWidths( std::vector<int> aWidths, const std::vector<int>& aOrder,
                                              int aAvailable )
{
    int needed = 0;

    for( int width : aWidths )
        needed += std::max( width, 0 );

    for( int field : aOrder )
    {
        if( needed <= aAvailable )
            break;

        if( field < static_cast<int>( aWidths.size() ) && aWidths[field] > 0 )
        {
            needed -= aWidths[field];
            aWidths[field] = 0;
        }
    }

    return aWidths;
}


void KISTATUSBAR::applyFieldWidths()
{
    int available = GetClientSize().x;

#ifndef __WXMSW__
    if( ShowsSizeGrip() )
        available -= GetSizeGripRect().width;
#endif

    std::vector<int> widths = CollapseWidths( m_fieldWidths, m_collapseOrder, available );

    if( widths == m_shownWidths )
        return;

    m_shownWidths = widths;
    wxStatusBar::SetStatusWidths( static_cast<int>( widths.size() ), widths.data() );
}


void KISTATUSBAR::SetCollapseOrder( const std::vector<int>& aFields )
{
    m_collapseOrder = aFields;
    applyFieldWidths();
    layoutControls();
}


bool KISTATUSBAR::SetFont( const wxFont& aFont )
{
    bool changed = wxStatusBar::SetFont( aFont );

    if( m_backgroundTxt )
        m_backgroundTxt->SetFont( aFont );

    fitReadouts();
    return changed;
}


void KISTATUSBAR::DoUpdateStatusText( int aField )
{
    wxStatusBar::DoUpdateStatusText( aField );

    if( m_readouts.contains( aField ) && readoutWidth( aField ) != m_fieldWidths[aField] )
        fitReadouts();
}


void KISTATUSBAR::SetReadout( int aField, ICON aIcon, const wxString& aSample )
{
    wxCHECK( aField >= 0 && aField < m_normalFieldsCount, /* void */ );

    m_readouts[aField] = { aIcon, aSample };
    fitReadouts();
}


void KISTATUSBAR::fitReadouts()
{
    if( m_readouts.empty() )
        return;

    std::vector<int> widths = m_fieldWidths;

    for( const auto& [field, readout] : m_readouts )
        widths[field] = readoutWidth( field );

    if( widths == m_fieldWidths )
        return;

    SetStatusWidths( static_cast<int>( widths.size() ), widths.data() );
    layoutControls();
}


// The parts of a readout, from the height of its text.
static int readoutMargin( int aTextHeight ) { return aTextHeight / 2; }
static int readoutIconSize( int aTextHeight ) { return aTextHeight * 3 / 4; }
static int readoutIconGap( int aTextHeight ) { return aTextHeight / 3; }


int KISTATUSBAR::readoutWidth( int aField )
{
    const READOUT& readout = m_readouts.at( aField );
    wxString       text = GetStatusText( aField );

    if( text.IsEmpty() && readout.sample.IsEmpty() )
        return 0;

    wxSize size = KIUI::GetTextSize( readout.sample.IsEmpty() ? text : readout.sample, this );

    if( !text.IsEmpty() )
        size.IncTo( KIUI::GetTextSize( text, this ) );

    // The bar keeps its borders and a gap out of the field's rectangle
    int width = size.x + 2 * ( readoutMargin( size.y ) + GetBorderX() );

    if( DRAWS_ICONS && readout.icon != ICON::NONE )
        width += readoutIconSize( size.y ) + readoutIconGap( size.y );

    return width;
}


#ifndef __WXMSW__

static wxColour blend( const wxColour& aColour, const wxColour& aOver, double aShare )
{
    return wxColour( wxColour::AlphaBlend( aColour.Red(), aOver.Red(), aShare ),
                     wxColour::AlphaBlend( aColour.Green(), aOver.Green(), aShare ),
                     wxColour::AlphaBlend( aColour.Blue(), aOver.Blue(), aShare ) );
}


/// Draw an icon as lines in the square of side \a aSize at \a aX, \a aY.
static void drawReadoutIcon( wxDC& aDC, KISTATUSBAR::ICON aIcon, double aX, double aY, double aSize,
                             const wxColour& aColour )
{
    std::unique_ptr<wxGraphicsContext> gc( wxGraphicsContext::CreateFromUnknownDC( aDC ) );

    if( !gc )
        return;

    gc->SetAntialiasMode( wxANTIALIAS_DEFAULT );
    gc->SetPen( gc->CreatePen( wxGraphicsPenInfo( aColour, std::max( 1.0, aSize / 8 ) ).Cap( wxCAP_ROUND ) ) );
    gc->SetBrush( *wxTRANSPARENT_BRUSH );

    // Coordinates below are shares of the square
    auto line =
            [&]( double x1, double y1, double x2, double y2 )
            {
                gc->StrokeLine( aX + x1 * aSize, aY + y1 * aSize, aX + x2 * aSize, aY + y2 * aSize );
            };

    auto circle =
            [&]( double x, double y, double r )
            {
                gc->DrawEllipse( aX + ( x - r ) * aSize, aY + ( y - r ) * aSize, 2 * r * aSize, 2 * r * aSize );
            };

    switch( aIcon )
    {
    case KISTATUSBAR::ICON::ZOOM:
        circle( 0.42, 0.42, 0.34 );
        line( 0.68, 0.68, 0.95, 0.95 );
        break;

    case KISTATUSBAR::ICON::CURSOR:
        circle( 0.5, 0.5, 0.28 );
        line( 0.5, 0.0, 0.5, 0.34 );
        line( 0.5, 0.66, 0.5, 1.0 );
        line( 0.0, 0.5, 0.34, 0.5 );
        line( 0.66, 0.5, 1.0, 0.5 );
        break;

    case KISTATUSBAR::ICON::DELTA:
        circle( 0.16, 0.84, 0.13 );
        circle( 0.84, 0.16, 0.13 );
        line( 0.28, 0.72, 0.72, 0.28 );
        break;

    case KISTATUSBAR::ICON::GRID:
        line( 0.3, 0.05, 0.3, 0.95 );
        line( 0.7, 0.05, 0.7, 0.95 );
        line( 0.05, 0.3, 0.95, 0.3 );
        line( 0.05, 0.7, 0.95, 0.7 );
        break;

    case KISTATUSBAR::ICON::UNITS:
        gc->DrawRectangle( aX, aY + 0.26 * aSize, aSize, 0.48 * aSize );
        line( 0.27, 0.26, 0.27, 0.5 );
        line( 0.5, 0.26, 0.5, 0.5 );
        line( 0.73, 0.26, 0.73, 0.5 );
        break;

    case KISTATUSBAR::ICON::NONE:
        break;
    }
}


void KISTATUSBAR::DrawFieldText( wxDC& aDC, const wxRect& aRect, int aField, int aTextHeight )
{
    // Given up for lack of room
    if( aRect.width <= 0 )
        return;

    auto it = m_readouts.find( aField );

    if( it == m_readouts.end() )
    {
        wxStatusBar::DrawFieldText( aDC, aRect, aField, aTextHeight );
        return;
    }

    wxString text = GetStatusText( aField );

    if( text.IsEmpty() )
        return;

    const wxColour bright = GetForegroundColour();
    const wxColour dim = blend( bright, GetBackgroundColour(), 0.6 );
    const wxColour accent = blend( wxSystemSettings::GetColour( wxSYS_COLOUR_HIGHLIGHT ), bright, 0.6 );

    int height = aDC.GetTextExtent( text ).y;
    int x = aRect.x + readoutMargin( height );
    int y = aRect.y + ( aRect.height - height ) / 2;

    wxDCClipper clip( aDC, aRect );

    if( it->second.icon != ICON::NONE )
    {
        int size = readoutIconSize( height );

        drawReadoutIcon( aDC, it->second.icon, x, aRect.y + ( aRect.height - size ) / 2.0, size, accent );
        x += size + readoutIconGap( height );
    }

    // Beside numbers, words are labels: dim, so that the numbers stand out
    bool     hasNumber = text.find_first_of( wxS( "0123456789" ) ) != wxString::npos;
    wxString before;

    for( size_t start = 0; start < text.length(); )
    {
        size_t   end = text.find( ' ', start );
        end = end == wxString::npos ? text.length() : end + 1;
        wxString word = text.Mid( start, end - start );

        aDC.SetTextForeground( hasNumber && wxIsalpha( word[0] ) ? dim : bright );
        aDC.DrawText( word, x + aDC.GetTextExtent( before ).x, y );

        before += word;
        start = end;
    }

    aDC.SetTextForeground( bright );
}

#endif

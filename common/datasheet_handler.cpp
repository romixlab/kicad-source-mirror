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

#include <datasheet_handler.h>

#include <common.h>
#include <confirm.h>
#include <eda_base_frame.h>
#include <eda_doc.h>
#include <pgm_base.h>
#include <search_stack.h>
#include <settings/common_settings.h>
#include <wildcards_and_files_ext.h>

#include <optional>
#include <string>

#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/toplevel.h>
#include <wx/uri.h>
#include <wx/utils.h>


namespace
{

/// One piece of a template argument: literal text, or a placeholder's field name or pattern.
struct SEGMENT
{
    wxString text;
    bool     isPlaceholder = false;
};


/// One argument of a template, split into its literal text and placeholders.
struct TEMPLATE_ARG
{
    std::vector<SEGMENT> segments;
    bool                 hasPlaceholder = false;
    bool                 startsWithDash = false;
};


bool isMissing( const wxString& aValue )
{
    wxString value = aValue;
    value.Trim( true ).Trim( false );
    return value.IsEmpty() || value == wxS( "~" );
}


/**
 * Split a template into arguments at whitespace outside quotes and braces.  Quotes are removed;
 * braces are kept and become placeholders.
 */
std::vector<TEMPLATE_ARG> splitTemplate( const wxString& aTemplate )
{
    std::vector<TEMPLATE_ARG> args;
    TEMPLATE_ARG              current;
    wxString                  literal;
    bool                      inArg = false;
    wxUniChar                 quote = 0;

    auto flushLiteral =
            [&]()
            {
                if( !literal.IsEmpty() )
                    current.segments.push_back( { literal, false } );

                literal.clear();
            };

    auto flushArg =
            [&]()
            {
                flushLiteral();

                if( inArg )
                    args.push_back( current );

                current = TEMPLATE_ARG();
                inArg = false;
            };

    for( size_t ii = 0; ii < aTemplate.length(); ++ii )
    {
        wxUniChar ch = aTemplate[ii];

        if( quote == 0 && ( ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' ) )
        {
            flushArg();
            continue;
        }

        if( !inArg )
        {
            inArg = true;
            current.startsWithDash = ( ch == '-' );
        }

        size_t close = ( ch == '{' ) ? aTemplate.find( '}', ii ) : wxString::npos;

        if( quote == 0 && ( ch == '"' || ch == '\'' ) )
        {
            quote = ch;
        }
        else if( quote != 0 && ch == quote )
        {
            quote = 0;
        }
        else if( close != wxString::npos )
        {
            flushLiteral();
            current.segments.push_back( { aTemplate.Mid( ii + 1, close - ii - 1 ), true } );
            current.hasPlaceholder = true;
            ii = close;
        }
        else
        {
            literal += ch;
        }
    }

    flushArg();
    return args;
}


/// Return the values a placeholder stands for, in field order.
std::vector<wxString> placeholderValues( const wxString& aPlaceholder,
                                         const DATASHEET_FIELDS& aFields )
{
    std::vector<wxString> values;
    wxString              pattern = aPlaceholder.Lower();

    if( wxIsWild( pattern ) )
    {
        for( const auto& [name, value] : aFields )
        {
            if( !isMissing( value ) && name.Lower().Matches( pattern ) )
                values.push_back( value );
        }
    }
    else
    {
        for( const auto& [name, value] : aFields )
        {
            if( name.Lower() == pattern )
            {
                if( !isMissing( value ) )
                    values.push_back( value );

                break;
            }
        }
    }

    return values;
}


/// Expand one argument into every combination of its placeholders' values.
std::vector<wxString> expandArg( const TEMPLATE_ARG& aArg, const DATASHEET_FIELDS& aFields )
{
    std::vector<wxString> results = { wxEmptyString };

    for( const SEGMENT& segment : aArg.segments )
    {
        if( !segment.isPlaceholder )
        {
            for( wxString& result : results )
                result += segment.text;

            continue;
        }

        std::vector<wxString> values = placeholderValues( segment.text, aFields );
        std::vector<wxString> next;

        for( const wxString& result : results )
        {
            for( const wxString& value : values )
                next.push_back( result + value );
        }

        results = std::move( next );
    }

    return results;
}


wxString resolveDatasheet( const wxString& aDatasheet, PROJECT* aProject, SEARCH_STACK* aPaths,
                           const std::vector<EMBEDDED_FILES*>& aFilesStack )
{
    if( isMissing( aDatasheet ) )
        return wxEmptyString;

    wxString doc = ResolveUriByEnvVars( aDatasheet, aProject );

    {
        wxURI     uri( doc );
        wxLogNull logNo;

        if( uri.HasScheme() )
        {
            if( uri.GetScheme().Lower() == FILEEXT::KiCadUriPrefix )
                return ResolveEmbeddedDocument( doc, aFilesStack );

            return doc;
        }
    }

    if( aPaths && !wxIsAbsolutePath( doc ) && !wxFileName::FileExists( doc ) )
    {
        wxString found = aPaths->FindValidPath( doc );

        if( !found.IsEmpty() )
            return found;
    }

    return doc;
}


/// Return the full path of the program, looked up in PATH when it has no directory.
wxString findProgram( const wxString& aProgram )
{
    wxFileName fn( aProgram );

    if( fn.GetDirCount() > 0 || fn.IsAbsolute() )
        return fn.FileExists() ? fn.GetFullPath() : wxString();

    wxPathList pathList;
    pathList.AddEnvList( wxS( "PATH" ) );

    wxString found = pathList.FindAbsoluteValidPath( aProgram );

#ifdef __WINDOWS__
    if( found.IsEmpty() && fn.GetExt().IsEmpty() )
        found = pathList.FindAbsoluteValidPath( aProgram + wxS( ".exe" ) );
#endif

    return found;
}


wxString datasheetOf( const DATASHEET_FIELDS& aFields )
{
    for( const auto& [name, value] : aFields )
    {
        if( name.CmpNoCase( DATASHEET_FIELD_NAME ) == 0 )
            return value;
    }

    return wxEmptyString;
}


void showError( wxWindow* aParent, const wxString& aMessage )
{
    if( EDA_BASE_FRAME* frame = dynamic_cast<EDA_BASE_FRAME*>( wxGetTopLevelParent( aParent ) ) )
        frame->ShowInfoBarError( aMessage );
    else
        DisplayErrorMessage( aParent, aMessage );
}

} // namespace


std::vector<wxString> ExpandDatasheetCommand( const wxString& aTemplate,
                                              const DATASHEET_FIELDS& aFields )
{
    std::vector<wxString> argv;

    // The index in argv of a plain flag given by the argument just before, if any
    std::optional<size_t> pendingFlag;

    for( const TEMPLATE_ARG& arg : splitTemplate( aTemplate ) )
    {
        std::vector<wxString> expanded = expandArg( arg, aFields );

        if( expanded.empty() )
        {
            if( pendingFlag && !arg.startsWithDash )
                argv.erase( argv.begin() + *pendingFlag );

            pendingFlag.reset();
            continue;
        }

        if( !arg.hasPlaceholder && arg.startsWithDash && expanded.front().length() > 1 )
            pendingFlag = argv.size();
        else
            pendingFlag.reset();

        argv.insert( argv.end(), expanded.begin(), expanded.end() );
    }

    return argv;
}


bool HasDatasheetHandler()
{
    COMMON_SETTINGS* settings = Pgm().GetCommonSettings();
    return settings && !settings->m_System.datasheet_handler.Strip( wxString::both ).IsEmpty();
}


bool CanShowDatasheet( const DATASHEET_FIELDS& aFields )
{
    return HasDatasheetHandler() || !isMissing( datasheetOf( aFields ) );
}


bool OpenDatasheet( wxWindow* aParent, const DATASHEET_FIELDS& aFields, PROJECT* aProject,
                    SEARCH_STACK* aPaths, const std::vector<EMBEDDED_FILES*>& aFilesStack )
{
    wxString datasheet = datasheetOf( aFields );

    if( !HasDatasheetHandler() )
        return GetAssociatedDocument( aParent, datasheet, aProject, aPaths, aFilesStack );

    DATASHEET_FIELDS fields = aFields;
    wxString         resolved = resolveDatasheet( datasheet, aProject, aPaths, aFilesStack );
    bool             haveDatasheet = false;

    for( auto& [name, value] : fields )
    {
        if( name.CmpNoCase( DATASHEET_FIELD_NAME ) == 0 )
        {
            value = resolved;
            haveDatasheet = true;
            break;
        }
    }

    if( !haveDatasheet )
        fields.emplace_back( DATASHEET_FIELD_NAME, resolved );

    const wxString& command = Pgm().GetCommonSettings()->m_System.datasheet_handler;
    std::vector<wxString> argv = ExpandDatasheetCommand( command, fields );
    wxString program = argv.empty() ? wxString() : findProgram( argv.front() );

    if( program.IsEmpty() )
    {
        showError( aParent, wxString::Format( _( "Datasheet handler '%s' not found." ),
                                              argv.empty() ? command : argv.front() ) );
        return false;
    }

    argv.front() = program;

    std::vector<std::wstring>   wideArgs;
    std::vector<const wchar_t*> cargv;

    for( const wxString& arg : argv )
        wideArgs.push_back( arg.ToStdWstring() );

    for( const std::wstring& arg : wideArgs )
        cargv.push_back( arg.c_str() );

    cargv.push_back( nullptr );

    long pid = 0;

    {
        wxLogNull logNo; // the failure is reported once, below
        pid = wxExecute( cargv.data(), wxEXEC_ASYNC | wxEXEC_MAKE_GROUP_LEADER | wxEXEC_HIDE_CONSOLE );
    }

    if( pid <= 0 )
    {
        showError( aParent, wxString::Format( _( "Could not start datasheet handler '%s'." ),
                                              program ) );
        return false;
    }

    return true;
}

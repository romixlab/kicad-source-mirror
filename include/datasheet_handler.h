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

/**
 * @file datasheet_handler.h
 *
 * The datasheet handler: a program, set in Preferences > Common, that is run to show the
 * datasheet of a symbol or footprint in place of opening its Datasheet field.  Its command
 * template names the fields it is given:
 *
 *   mx3 d {Mpn*} --datasheet {Datasheet}
 *
 * - `{Name}` is the shown text of the field called Name.
 * - `{Pattern}` with `*` or `?` stands for every non-empty field whose name matches, in field
 *   order: an argument holding it is repeated once per field.
 * - Field names match without regard to case.  A field that is empty or `~` counts as missing.
 * - An argument whose fields are all missing is dropped.  If it does not itself start with `-`,
 *   the flag before it (a plain argument starting with `-`) is dropped too.
 * - Single or double quotes keep spaces inside one argument.  The arguments are passed to the
 *   program as they are, never through a shell.
 */

#ifndef DATASHEET_HANDLER_H
#define DATASHEET_HANDLER_H

#include <utility>
#include <vector>
#include <wx/string.h>

class EMBEDDED_FILES;
class PROJECT;
class SEARCH_STACK;
class wxWindow;

/// A symbol's fields in field order, each as its name and its shown text.
using DATASHEET_FIELDS = std::vector<std::pair<wxString, wxString>>;

/// The name of the field that holds the datasheet.
inline const wxString DATASHEET_FIELD_NAME = wxS( "Datasheet" );

/**
 * Expand a datasheet handler command template into the program's arguments.
 *
 * @param aTemplate the command template, as in the file comment.
 * @param aFields the fields the placeholders name.
 * @return the program followed by its arguments; empty when the template is blank.
 */
std::vector<wxString> ExpandDatasheetCommand( const wxString& aTemplate,
                                              const DATASHEET_FIELDS& aFields );

/// The link a library chooser shows for a datasheet when a datasheet handler is set.
inline const wxString DATASHEET_HANDLER_HREF = wxS( "kicad-datasheet-handler:" );

/// Return true when Preferences > Common sets a datasheet handler.
bool HasDatasheetHandler();

/// Return true when OpenDatasheet() has something to show: a handler is set or the Datasheet
/// field is not empty.
bool CanShowDatasheet( const DATASHEET_FIELDS& aFields );

/**
 * Show the datasheet of an item with fields.
 *
 * With a datasheet handler set, its command is run detached with \a aFields, the Datasheet
 * field first resolved to a local path or URL; a failure to start shows one message.  Without
 * one, the Datasheet field is opened with GetAssociatedDocument().
 *
 * @return true when the handler or the document was started.
 */
bool OpenDatasheet( wxWindow* aParent, const DATASHEET_FIELDS& aFields, PROJECT* aProject,
                    SEARCH_STACK* aPaths = nullptr,
                    const std::vector<EMBEDDED_FILES*>& aFilesStack = {} );

#endif // DATASHEET_HANDLER_H

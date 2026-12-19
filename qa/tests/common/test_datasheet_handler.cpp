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
 * @file
 * Tests for the expansion of the datasheet handler command template.
 */

#include <qa_utils/wx_utils/unit_test_utils.h>

#include <datasheet_handler.h>


namespace
{

using ARGS = std::vector<wxString>;


DATASHEET_FIELDS symbolFields()
{
    return { { wxS( "Reference" ), wxS( "U1" ) },
             { wxS( "Value" ), wxS( "TPS62130" ) },
             { wxS( "Footprint" ), wxS( "Package_DFN_QFN:QFN-16" ) },
             { wxS( "Datasheet" ), wxS( "https://example.com/tps62130.pdf" ) },
             { wxS( "Description" ), wxS( "Buck converter" ) },
             { wxS( "Mpn2" ), wxS( "TPS62130RGTT" ) },
             { wxS( "Mpn1" ), wxS( "TPS62130RGTR" ) },
             { wxS( "Mpn3" ), wxS( "" ) },
             { wxS( "Manufacturer Part" ), wxS( "TI TPS62130" ) } };
}


ARGS expand( const wxString& aTemplate, const DATASHEET_FIELDS& aFields = symbolFields() )
{
    return ExpandDatasheetCommand( aTemplate, aFields );
}

} // namespace


BOOST_AUTO_TEST_SUITE( DatasheetHandler )


BOOST_AUTO_TEST_CASE( PatternExpandsInFieldOrder )
{
    // Mpn2 comes before Mpn1 in the symbol, and Mpn3 is empty
    ARGS expected = { wxS( "mx3" ), wxS( "d" ), wxS( "TPS62130RGTT" ), wxS( "TPS62130RGTR" ),
                      wxS( "--datasheet" ), wxS( "https://example.com/tps62130.pdf" ) };

    BOOST_CHECK( expand( wxS( "mx3 d {Mpn*} --datasheet {Datasheet}" ) ) == expected );
}


BOOST_AUTO_TEST_CASE( QuestionMarkMatchesOneCharacter )
{
    ARGS expected = { wxS( "show" ), wxS( "TPS62130RGTT" ), wxS( "TPS62130RGTR" ) };

    BOOST_CHECK( expand( wxS( "show {Mpn?}" ) ) == expected );
}


BOOST_AUTO_TEST_CASE( NamesMatchWithoutCase )
{
    ARGS expected = { wxS( "show" ), wxS( "U1" ), wxS( "TPS62130RGTT" ), wxS( "TPS62130RGTR" ) };

    BOOST_CHECK( expand( wxS( "show {reference} {MPN*}" ) ) == expected );
}


BOOST_AUTO_TEST_CASE( EmptyFieldDropsItsFlag )
{
    DATASHEET_FIELDS fields = symbolFields();
    fields[3].second = wxS( "~" );

    ARGS expected = { wxS( "mx3" ), wxS( "d" ), wxS( "TPS62130RGTT" ), wxS( "TPS62130RGTR" ) };

    BOOST_CHECK( expand( wxS( "mx3 d {Mpn*} --datasheet {Datasheet}" ), fields ) == expected );

    fields[3].second = wxEmptyString;
    BOOST_CHECK( expand( wxS( "mx3 d {Mpn*} --datasheet {Datasheet}" ), fields ) == expected );
}


BOOST_AUTO_TEST_CASE( MissingFieldDropsItsFlag )
{
    ARGS expected = { wxS( "open" ), wxS( "-v" ), wxS( "U1" ) };

    BOOST_CHECK( expand( wxS( "open -v --lcsc {Lcsc} {Reference}" ) ) == expected );
}


BOOST_AUTO_TEST_CASE( PatternWithoutMatchDropsItsFlag )
{
    ARGS expected = { wxS( "open" ), wxS( "U1" ) };

    BOOST_CHECK( expand( wxS( "open --pn {Pn*} {Reference}" ) ) == expected );
}


BOOST_AUTO_TEST_CASE( FlagWithValueIsDroppedAlone )
{
    // An empty --ds=... argument is itself the flag: the argument before it stays
    ARGS expected = { wxS( "open" ), wxS( "--verbose" ), wxS( "U1" ) };

    BOOST_CHECK( expand( wxS( "open --verbose --lcsc={Lcsc} {Reference}" ) ) == expected );
}


BOOST_AUTO_TEST_CASE( PlaceholderWithTextRepeatsPerMatch )
{
    ARGS expected = { wxS( "open" ), wxS( "--mpn=TPS62130RGTT" ), wxS( "--mpn=TPS62130RGTR" ) };

    BOOST_CHECK( expand( wxS( "open --mpn={Mpn*}" ) ) == expected );
}


BOOST_AUTO_TEST_CASE( FlagBeforePresentFieldStays )
{
    ARGS expected = { wxS( "open" ), wxS( "--ref" ), wxS( "U1" ) };

    BOOST_CHECK( expand( wxS( "open --ref {Reference}" ) ) == expected );
}


BOOST_AUTO_TEST_CASE( QuotesKeepSpaces )
{
    ARGS expected = { wxS( "/opt/My Tools/show" ), wxS( "a b" ), wxS( "TI TPS62130" ),
                      wxS( "TI TPS62130" ) };

    BOOST_CHECK( expand( wxS( "'/opt/My Tools/show' \"a b\" {Manufacturer Part} "
                              "\"{Manufacturer Part}\"" ) )
                 == expected );
}


BOOST_AUTO_TEST_CASE( ValuesAreNeverSplit )
{
    // A field value with spaces stays one argument; nothing goes through a shell
    ARGS expected = { wxS( "show" ), wxS( "Buck converter" ) };

    BOOST_CHECK( expand( wxS( "show {Description}" ) ) == expected );
}


BOOST_AUTO_TEST_CASE( BlankTemplateGivesNoProgram )
{
    BOOST_CHECK( expand( wxEmptyString ).empty() );
    BOOST_CHECK( expand( wxS( "   " ) ).empty() );
}


BOOST_AUTO_TEST_SUITE_END()

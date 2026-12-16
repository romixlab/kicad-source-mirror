/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright (C) 2024 CERN
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * @author Jon Evans <jon@craftyjon.com>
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

#include <algorithm>
#include <erc/erc_item.h>
#include <erc/erc_settings.h>
#include <schematic.h>
#include <sch_marker.h>
#include <sch_screen.h>
#include <settings/json_settings_internals.h>
#include <settings/parameters.h>
#include <units_provider.h>

#include <wx/tokenzr.h>


const int ercSettingsSchemaVersion = 0;



#define OK PIN_ERROR::OK
#define ERR PIN_ERROR::PP_ERROR
#define WAR PIN_ERROR::WARNING

/**
 * Default Look up table which gives the ERC error level for a pair of connected pins
 */
PIN_ERROR ERC_SETTINGS::m_defaultPinMap[ELECTRICAL_PINTYPES_TOTAL][ELECTRICAL_PINTYPES_TOTAL] =
{
/*         I,   O,    Bi,   3S,   Pas,  NIC,  UnS,  PwrI, PwrO, OC,   OE,   NC */
/* I  */ { OK,  OK,   OK,   OK,   OK,   OK,   WAR,  OK,   OK,   OK,   OK,   ERR },
/* O  */ { OK,  ERR,  OK,   WAR,  OK,   OK,   WAR,  OK,   ERR,  ERR,  ERR,  ERR },
/* Bi */ { OK,  OK,   OK,   OK,   OK,   OK,   WAR,  OK,   WAR,  OK,   WAR,  ERR },
/* 3S */ { OK,  WAR,  OK,   OK,   OK,   OK,   WAR,  WAR,  ERR,  WAR,  WAR,  ERR },
/*Pas */ { OK,  OK,   OK,   OK,   OK,   OK,   WAR,  OK,   OK,   OK,   OK,   ERR },
/*NIC */ { OK,  OK,   OK,   OK,   OK,   OK,   OK,   OK,   OK,   OK,   OK,   ERR },
/*UnS */ { WAR, WAR,  WAR,  WAR,  WAR,  OK,   WAR,  WAR,  WAR,  WAR,  WAR,  ERR },
/*PwrI*/ { OK,  OK,   OK,   WAR,  OK,   OK,   WAR,  OK,   OK,   OK,   OK,   ERR },
/*PwrO*/ { OK,  ERR,  WAR,  ERR,  OK,   OK,   WAR,  OK,   ERR,  ERR,  ERR,  ERR },
/* OC */ { OK,  ERR,  OK,   WAR,  OK,   OK,   WAR,  OK,   ERR,  OK,   OK,   ERR },
/* OE */ { OK,  ERR,  WAR,  WAR,  OK,   OK,   WAR,  OK,   ERR,  OK,   OK,   ERR },
/* NC */ { ERR, ERR,  ERR,  ERR,  ERR,  ERR,  ERR,  ERR,  ERR,  ERR,  ERR,  ERR }
};


/**
 * Look up table which gives the minimal drive for a pair of connected pins on
 * a net.
 * <p>
 * The initial state of a net is NOC (Net with No Connection).  It can be updated to
 * NPI (Pin Isolated), NET_NC (Net with a no connect symbol), NOD (Not Driven) or DRV
 * (DRIven).  It can be updated to NET_NC with no error only if there is only one pin
 * in net.  Nets are OK when their final state is NET_NC or DRV.   Nets with the state
 * NOD have no valid source signal.
 */
int ERC_SETTINGS::m_PinMinDrive[ELECTRICAL_PINTYPES_TOTAL][ELECTRICAL_PINTYPES_TOTAL] =
{
/*         I,    O,    Bi,   3S,   Pas,  NIC,  UnS,  PwrI, PwrO, OC,   OE,   NC */
/* I  */ { NOD,  DRV,  DRV,  DRV,  DRV,  NOD,  DRV,  NOD,  DRV,  DRV,  DRV,  NPI },
/* O  */ { DRV,  DRV,  DRV,  DRV,  DRV,  NOD,  DRV,  DRV,  DRV,  DRV,  DRV,  NPI },
/* Bi */ { DRV,  DRV,  DRV,  DRV,  DRV,  NOD,  DRV,  NOD,  DRV,  DRV,  DRV,  NPI },
/* 3S */ { DRV,  DRV,  DRV,  DRV,  DRV,  NOD,  DRV,  NOD,  DRV,  DRV,  DRV,  NPI },
/*Pas */ { DRV,  DRV,  DRV,  DRV,  DRV,  NOD,  DRV,  NOD,  DRV,  DRV,  DRV,  NPI },
/*NIC */ { NOD,  NOD,  NOD,  NOD,  NOD,  NOD,  NOD,  NOD,  NOD,  NOD,  NOD,  NPI },
/*UnS */ { DRV,  DRV,  DRV,  DRV,  DRV,  NOD,  DRV,  NOD,  DRV,  DRV,  DRV,  NPI },
/*PwrI*/ { NOD,  DRV,  NOD,  NOD,  NOD,  NOD,  NOD,  NOD,  DRV,  NOD,  NOD,  NPI },
/*PwrO*/ { DRV,  DRV,  DRV,  DRV,  DRV,  NOD,  DRV,  DRV,  DRV,  DRV,  DRV,  NPI },
/* OC */ { DRV,  DRV,  DRV,  DRV,  DRV,  NOD,  DRV,  NOD,  DRV,  DRV,  DRV,  NPI },
/* OE */ { DRV,  DRV,  DRV,  DRV,  DRV,  NOD,  DRV,  NOD,  DRV,  DRV,  DRV,  NPI },
/* NC */ { NPI,  NPI,  NPI,  NPI,  NPI,  NPI,  NPI,  NPI,  NPI,  NPI,  NPI,  NPI }
};


ERC_SETTINGS::ERC_SETTINGS( JSON_SETTINGS* aParent, const std::string& aPath ) :
        NESTED_SETTINGS( "erc", ercSettingsSchemaVersion, aParent, aPath )
{
    ResetPinMap();

    for( int i = ERCE_FIRST; i <= ERCE_LAST; ++i )
        m_ERCSeverities[ i ] = RPT_SEVERITY_ERROR;

    // Error is the default setting so set non-error priorities here.
    m_ERCSeverities[ERCE_UNSPECIFIED]             = RPT_SEVERITY_UNDEFINED;
    m_ERCSeverities[ERCE_ENDPOINT_OFF_GRID]       = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_PIN_TO_PIN_WARNING]      = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_SIMILAR_LABELS]          = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_SIMILAR_POWER]           = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_SIMILAR_LABEL_AND_POWER] = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_SINGLE_GLOBAL_LABEL] = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_SAME_LOCAL_GLOBAL_LABEL] = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_SAME_LOCAL_GLOBAL_POWER] = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_GROUND_PIN_NOT_GROUND]   = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_LABEL_SINGLE_PIN]        = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_DRIVER_CONFLICT]         = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_BUS_ENTRY_CONFLICT]      = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_LIB_SYMBOL_ISSUES]       = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_LIB_SYMBOL_MISMATCH]     = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_FOOTPRINT_LINK_ISSUES]   = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_FOOTPRINT_FILTERS]       = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_NOCONNECT_CONNECTED]     = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_NOCONNECT_NOT_CONNECTED] = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_MISSING_UNIT]            = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_MISSING_INPUT_PIN]       = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_MISSING_BIDI_PIN]        = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_SIMULATION_MODEL]        = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_FOUR_WAY_JUNCTION]       = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_LABEL_MULTIPLE_WIRES]    = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_UNCONNECTED_WIRE_ENDPOINT] = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_STACKED_PIN_SYNTAX]      = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_FIELD_NAME_WHITESPACE]   = RPT_SEVERITY_WARNING;
#ifdef KICAD_BERC
    m_ERCSeverities[ERCE_BERC_ERROR]              = RPT_SEVERITY_ERROR;
    m_ERCSeverities[ERCE_BERC_WARNING]            = RPT_SEVERITY_WARNING;
    m_ERCSeverities[ERCE_BERC_SUGGESTION]         = RPT_SEVERITY_INFO;
    m_ERCSeverities[ERCE_BERC_INFO]               = RPT_SEVERITY_INFO;
    m_ERCSeverities[ERCE_BERC_STYLE]             = RPT_SEVERITY_INFO;

    // Tests better_erc covers by default, with design-level rules: RAIL-5, WIRE-2, WIRE-14,
    // NAME-12 and WIRE-1.
    m_ERCSeverities[ERCE_POWERPIN_NOT_DRIVEN]     = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_SIMILAR_LABELS]          = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_SIMILAR_LABEL_AND_POWER] = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_SIMILAR_POWER]           = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_GROUND_PIN_NOT_GROUND]   = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_DUPLICATE_REFERENCE]     = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_UNANNOTATED]             = RPT_SEVERITY_IGNORE;
    m_ERCSeverities[ERCE_LABEL_SINGLE_PIN]        = RPT_SEVERITY_IGNORE;
#endif

    m_params.emplace_back( new PARAM_LAMBDA<nlohmann::json>( "rule_severities",
            [&]() -> nlohmann::json
            {
                nlohmann::json ret = {};

                for( const RC_ITEM& item : ERC_ITEM::GetItemsWithSeverities() )
                {
                    wxString name = item.GetSettingsKey();
                    int      code = item.GetErrorCode();

                    if( name.IsEmpty() || m_ERCSeverities.count( code ) == 0 )
                        continue;

                    ret[std::string( name.ToUTF8() )] = SeverityToString( m_ERCSeverities[code] );
                }

                return ret;
            },
            [&]( const nlohmann::json& aJson )
            {
                if( !aJson.is_object() )
                    return;

                for( const RC_ITEM& item : ERC_ITEM::GetItemsWithSeverities() )
                {
                    int      code = item.GetErrorCode();
                    wxString name = item.GetSettingsKey();

                    std::string key( name.ToUTF8() );

                    if( !aJson.contains( key ) )
                        continue;

                    SEVERITY severity = SeverityFromString( aJson[key] );

#ifdef KICAD_BERC
                    // berc.toml turns better_erc's checks on and off, for berc check as well.
                    // Ignoring a whole berc severity here would hide findings berc check reports;
                    // projects saved while suggestions defaulted to Ignore carry that value.
                    if( IsBercCode( code ) && severity == RPT_SEVERITY_IGNORE )
                        continue;
#endif

                    m_ERCSeverities[code] = severity;
                }
            },
            {} ) );

    m_params.emplace_back( new PARAM_LAMBDA<nlohmann::json>( "erc_exclusions",
            [&]() -> nlohmann::json
            {
                nlohmann::json js = nlohmann::json::array();

                for( const wxString& entry : m_ErcExclusions )
                    js.push_back( { entry, m_ErcExclusionComments[ entry ] } );

                return js;
            },
            [&]( const nlohmann::json& aObj )
            {
                m_ErcExclusions.clear();

                if( !aObj.is_array() )
                    return;

                for( const nlohmann::json& entry : aObj )
                {
                    if( entry.is_array() )
                    {
                        wxString serialized = entry[0].get<wxString>();
                        m_ErcExclusions.insert( serialized );
                        m_ErcExclusionComments[ serialized ] = entry[1].get<wxString>();
                    }
                    else if( entry.is_string() )
                    {
                        m_ErcExclusions.insert( entry.get<wxString>() );
                    }
                }
            },
            {} ) );

    m_params.emplace_back( new PARAM_LAMBDA<nlohmann::json>( "pin_map",
            [&]() -> nlohmann::json
            {
                nlohmann::json ret = nlohmann::json::array();

                for( int i = 0; i < ELECTRICAL_PINTYPES_TOTAL; i++ )
                {
                    nlohmann::json inner = nlohmann::json::array();

                    for( int j = 0; j < ELECTRICAL_PINTYPES_TOTAL; j++ )
                        inner.push_back( static_cast<int>( GetPinMapValue( i, j ) ) );

                    ret.push_back( inner );
                }

                return ret;
            },
            [&]( const nlohmann::json& aJson )
            {
                if( !aJson.is_array() || aJson.size() != ELECTRICAL_PINTYPES_TOTAL )
                    return;

                for( size_t i = 0; i < ELECTRICAL_PINTYPES_TOTAL; i++ )
                {
                    if( i > aJson.size() - 1 )
                        break;

                    nlohmann::json inner = aJson[i];

                    if( !inner.is_array() || inner.size() != ELECTRICAL_PINTYPES_TOTAL )
                        return;

                    for( size_t j = 0; j < ELECTRICAL_PINTYPES_TOTAL; j++ )
                    {
                        if( inner[j].is_number_integer() )
                        {
                            int val = inner[j].get<int>();

                            if( val >= 0 && val <= static_cast<int>( PIN_ERROR::UNCONNECTED ) )
                                SetPinMapValue( i, j, static_cast<PIN_ERROR>( val ) );
                        }
                    }
                }
            },
            {} ) );

    // Pin weights used for sorting. Take care, sorting is descending!
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_NIC,           11 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_UNSPECIFIED,   10 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_PASSIVE,       9 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_OPENCOLLECTOR, 8 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_OPENEMITTER,   7 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_INPUT,         6 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_TRISTATE,      5 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_BIDI,          4 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_OUTPUT,        3 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_POWER_IN,      2 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_POWER_OUT,     1 );
    m_PinTypeWeights.emplace( ELECTRICAL_PINTYPE::PT_NC,            0 );

    m_ERCSortingMetric = ERC_PIN_SORTING_METRIC::SM_HEURISTICS;
}


ERC_SETTINGS::~ERC_SETTINGS()
{
    if( m_parent )
    {
        m_parent->ReleaseNestedSettings( this );
        m_parent = nullptr;
    }
}


SEVERITY ERC_SETTINGS::GetSeverity( int aErrorCode ) const
{
    // Special-case duplicate pin error. Multiple pins with the same number are allowed
    // if they share the same net, but having them on different nets is always an error.
    if( aErrorCode == ERCE_DUPLICATE_PIN_ERROR )
    {
        return RPT_SEVERITY_ERROR;
    }
    // Special-case pin-to-pin errors:
    // Ignore-or-not is controlled by ERCE_PIN_TO_PIN_WARNING (for both)
    // Warning-or-error is controlled by which errorCode it is
    else if( aErrorCode == ERCE_PIN_TO_PIN_ERROR )
    {
        wxASSERT( m_ERCSeverities.count( ERCE_PIN_TO_PIN_WARNING ) );

        if( m_ERCSeverities.at( ERCE_PIN_TO_PIN_WARNING ) == RPT_SEVERITY_IGNORE )
            return RPT_SEVERITY_IGNORE;
        else
            return RPT_SEVERITY_ERROR;
    }
    else if( aErrorCode == ERCE_PIN_TO_PIN_WARNING )
    {
        wxASSERT( m_ERCSeverities.count( ERCE_PIN_TO_PIN_WARNING ) );

        if( m_ERCSeverities.at( ERCE_PIN_TO_PIN_WARNING ) == RPT_SEVERITY_IGNORE )
            return RPT_SEVERITY_IGNORE;
        else
            return RPT_SEVERITY_WARNING;
    }
    else if( aErrorCode == ERCE_GENERIC_WARNING )
    {
        return RPT_SEVERITY_WARNING;
    }
    else if( aErrorCode == ERCE_GENERIC_ERROR )
    {
        return RPT_SEVERITY_ERROR;
    }

    wxCHECK_MSG( m_ERCSeverities.count( aErrorCode ), RPT_SEVERITY_IGNORE,
            wxS( "Missing severity from map in ERC_SETTINGS!" ) );

    return m_ERCSeverities.at( aErrorCode );
}


void ERC_SETTINGS::SetSeverity( int aErrorCode, SEVERITY aSeverity )
{
    m_ERCSeverities[ aErrorCode ] = aSeverity;
}


void ERC_SETTINGS::ResetPinMap()
{
    memcpy( m_PinMap, m_defaultPinMap, sizeof( m_PinMap ) );
}


struct CompareMarkers
{
    bool operator()( const SCH_MARKER* item1, const SCH_MARKER* item2 ) const
    {
        wxCHECK( item1 && item2, false );

        const VECTOR2I& p1 = item1->GetPosition();
        const VECTOR2I& p2 = item2->GetPosition();

        if( p1 == p2 )
        {
            // The serialized form holds the code and the items, not the message: findings of
            // one code on one item that say different things are different violations.
            wxString s1 = item1->SerializeToString();
            wxString s2 = item2->SerializeToString();

            if( s1 != s2 )
                return s1 < s2;

            return item1->GetRCItem()->GetErrorMessage( false )
                   < item2->GetRCItem()->GetErrorMessage( false );
        }

        // VECTOR2::operator< orders by squared magnitude, which is not a strict
        // weak ordering: mirrored points like (a, b) and (b, a) compare equal
        // and collide in the std::set below, silently dropping one marker.
        return p1.x < p2.x || ( p1.x == p2.x && p1.y < p2.y );
    }
};


void SHEETLIST_ERC_ITEMS_PROVIDER::visitMarkers(
        std::function<void( SCH_MARKER*, size_t )> aVisitor ) const
{
    std::set<SCH_SCREEN*> seenScreens;

    for( size_t sheetIndex = 0; sheetIndex < m_sheets.size(); ++sheetIndex )
    {
        const SCH_SHEET_PATH& sheet = m_sheets[sheetIndex];
        bool firstTime = seenScreens.count( sheet.LastScreen() ) == 0;

        if( firstTime )
            seenScreens.insert( sheet.LastScreen() );

        std::set<SCH_MARKER*, CompareMarkers> orderedMarkers;

        for( SCH_ITEM* item : sheet.LastScreen()->Items().OfType( SCH_MARKER_T ) )
            orderedMarkers.insert( static_cast<SCH_MARKER*>( item ) );

        for( SCH_ITEM* item : orderedMarkers )
        {
            SCH_MARKER* marker = static_cast<SCH_MARKER*>( item );

            if( marker->GetMarkerType() != MARKER_BASE::MARKER_ERC )
                continue;

            std::shared_ptr<const ERC_ITEM> ercItem =
                    std::static_pointer_cast<const ERC_ITEM>( marker->GetRCItem() );

            // Only show sheet-specific markers on the owning sheet
            if( ercItem->IsSheetSpecific() )
            {
                if( ercItem->GetSpecificSheetPath() != sheet )
                    continue;
            }

            // Don't show non-specific markers more than once
            if( !firstTime && !ercItem->IsSheetSpecific() )
                continue;

            aVisitor( marker, sheetIndex );
        }
    }
}


namespace
{

/// Splits better_erc's tag off a message: `[DRAW-36 #2qt] label ...` gives DRAW-36 and the rest.
bool splitBercTag( const wxString& aMessage, wxString& aCheck, wxString& aRest )
{
    if( !aMessage.StartsWith( wxS( "[" ) ) )
        return false;

    int close = aMessage.Find( ']' );
    int hash = aMessage.Find( wxS( " #" ) );

    if( close == wxNOT_FOUND || hash == wxNOT_FOUND || hash > close )
        return false;

    aCheck = aMessage.Mid( 1, hash - 1 );
    aRest = aMessage.Mid( close + 1 ).Trim( false );
    return aCheck.Contains( wxS( "-" ) );
}


wxString kindHeading( ERC_MARKER_KIND aKind )
{
    switch( aKind )
    {
    case ERC_MARKER_KIND::ERROR:      return _( "Errors" );
    case ERC_MARKER_KIND::WARNING:    return _( "Warnings" );
    case ERC_MARKER_KIND::SUGGESTION: return _( "Suggestions" );
    case ERC_MARKER_KIND::INFO:       return _( "Info" );
    case ERC_MARKER_KIND::STYLE:     return _( "Style" );
    case ERC_MARKER_KIND::EXCLUSION:  return _( "Exclusions" );
    }

    return wxEmptyString;
}


/// Three-way comparisons of list entries, negative when the first comes first.
template <typename T>
int compare( const T& a, const T& b )
{
    return a < b ? -1 : ( b < a ? 1 : 0 );
}

} // namespace


void SHEETLIST_ERC_ITEMS_PROVIDER::SetFilterText( const wxString& aText )
{
    m_filterTerms.clear();

    wxStringTokenizer tokenizer( aText.Lower(), wxS( " \t" ), wxTOKEN_STRTOK );

    while( tokenizer.HasMoreTokens() )
        m_filterTerms.push_back( tokenizer.GetNextToken() );
}


bool SHEETLIST_ERC_ITEMS_PROVIDER::matchesFilter( const ENTRY& aEntry ) const
{
    if( m_filterTerms.empty() )
        return true;

    std::shared_ptr<RC_ITEM> rcItem = aEntry.marker->GetRCItem();
    UNITS_PROVIDER           units( schIUScale, EDA_UNITS::MM );

    wxString text = rcItem->GetErrorMessage( true ) + wxS( "\n" ) + rcItem->GetErrorText( true )
                    + wxS( "\n" ) + m_sheets[aEntry.sheet].PathHumanReadable();

    for( const KIID& id : rcItem->GetIDs() )
    {
        if( id == niluuid )
            continue;

        if( SCH_ITEM* item = m_schematic->ResolveItem( id, nullptr, true ) )
            text += wxS( "\n" ) + item->GetItemDescription( &units, false );
    }

    text.MakeLower();

    for( const wxString& term : m_filterTerms )
    {
        if( !text.Contains( term ) )
            return false;
    }

    return true;
}


wxString SHEETLIST_ERC_ITEMS_PROVIDER::groupOf( const ENTRY& aEntry ) const
{
    switch( m_grouping )
    {
    case ERC_GROUPING::NONE:     return wxEmptyString;
    case ERC_GROUPING::SEVERITY: return kindHeading( aEntry.kind );
    case ERC_GROUPING::CATEGORY: return aEntry.category.IsEmpty() ? _( "KiCad checks" ) : aEntry.category;
    case ERC_GROUPING::CHECK:    return aEntry.check;
    case ERC_GROUPING::SHEET:    return m_sheets[aEntry.sheet].PathHumanReadable();
    }

    return wxEmptyString;
}


wxString SHEETLIST_ERC_ITEMS_PROVIDER::GetGroup( int aIndex ) const
{
    return m_filtered[aIndex].group;
}


SEVERITY SHEETLIST_ERC_ITEMS_PROVIDER::markerSeverity( SCH_MARKER* aMarker ) const
{
    if( aMarker->IsExcluded() )
        return RPT_SEVERITY_EXCLUSION;

    return m_schematic->ErcSettings().GetSeverity( aMarker->GetRCItem()->GetErrorCode() );
}


#ifdef KICAD_BERC
bool IsBercCode( int aErrorCode )
{
    return aErrorCode >= ERCE_BERC_ERROR && aErrorCode <= ERCE_BERC_STYLE;
}
#endif


ERC_MARKER_KIND ErcMarkerKind( int aErrorCode, SEVERITY aSeverity )
{
#ifdef KICAD_BERC
    // Style findings are a group of their own, whatever severity they are given
    if( aErrorCode == ERCE_BERC_STYLE && aSeverity != RPT_SEVERITY_EXCLUSION )
        return ERC_MARKER_KIND::STYLE;
#endif

    switch( aSeverity )
    {
    case RPT_SEVERITY_EXCLUSION: return ERC_MARKER_KIND::EXCLUSION;
    case RPT_SEVERITY_WARNING:   return ERC_MARKER_KIND::WARNING;
#ifdef KICAD_BERC
    case RPT_SEVERITY_INFO:      return aErrorCode == ERCE_BERC_SUGGESTION ? ERC_MARKER_KIND::SUGGESTION
                                                                           : ERC_MARKER_KIND::INFO;
#else
    case RPT_SEVERITY_INFO:      return ERC_MARKER_KIND::INFO;
#endif
    default:                     return ERC_MARKER_KIND::ERROR;
    }
}


void SHEETLIST_ERC_ITEMS_PROVIDER::adjustCount( SCH_MARKER* aMarker, int aDelta )
{
    SEVERITY severity = markerSeverity( aMarker );

    if( severity == RPT_SEVERITY_IGNORE )
        return;

    m_kindCounts[static_cast<int>( ErcMarkerKind( aMarker->GetRCItem()->GetErrorCode(),
                                                  severity ) )] += aDelta;
}


void SHEETLIST_ERC_ITEMS_PROVIDER::SetSeverities( int aSeverities )
{
    m_severities = aSeverities;

    m_filtered.clear();
    m_kindCounts.fill( 0 );
    m_sheets = m_schematic->BuildSheetListSortedByPageNumbers();

    visitMarkers(
            [&]( SCH_MARKER* aMarker, size_t aSheet )
            {
                SEVERITY severity = markerSeverity( aMarker );

                adjustCount( aMarker, 1 );

                if( !( severity & m_severities ) )
                    return;

                std::shared_ptr<RC_ITEM> rcItem = aMarker->GetRCItem();

                ENTRY entry;
                entry.marker = aMarker;
                entry.kind = ErcMarkerKind( rcItem->GetErrorCode(), severity );
                entry.sheet = aSheet;

                if( !( m_kinds & ErcKindBit( entry.kind ) ) || !matchesFilter( entry ) )
                    return;

                wxString message = rcItem->GetErrorMessage( true );

                if( splitBercTag( message, entry.check, entry.message ) )
                {
                    entry.category = entry.check.BeforeLast( '-' );
                    entry.check.AfterLast( '-' ).ToLong( &entry.checkNumber );
                }
                else
                {
                    entry.check = rcItem->GetErrorText( true );
                    entry.message = message;
                }

                entry.group = groupOf( entry );
                m_filtered.push_back( std::move( entry ) );
            } );

    auto byKind =
            []( const ENTRY& a, const ENTRY& b )
            {
                return compare( static_cast<int>( a.kind ), static_cast<int>( b.kind ) );
            };

    auto bySheet =
            []( const ENTRY& a, const ENTRY& b )
            {
                return compare( a.sheet, b.sheet );
            };

    auto byPosition =
            []( const ENTRY& a, const ENTRY& b )
            {
                VECTOR2I pa = a.marker->GetPosition();
                VECTOR2I pb = b.marker->GetPosition();
                return compare( std::make_pair( pa.y, pa.x ), std::make_pair( pb.y, pb.x ) );
            };

    // KiCad's own checks come after better_erc's.
    auto byCategory =
            []( const ENTRY& a, const ENTRY& b )
            {
                if( int c = compare( a.category.IsEmpty(), b.category.IsEmpty() ) )
                    return c;

                return a.category.CmpNoCase( b.category );
            };

    auto byCheck =
            [&]( const ENTRY& a, const ENTRY& b )
            {
                if( int c = byCategory( a, b ) )
                    return c;

                if( int c = compare( a.checkNumber, b.checkNumber ) )
                    return c;

                return a.check.CmpNoCase( b.check );
            };

    auto byMessage =
            []( const ENTRY& a, const ENTRY& b )
            {
                return a.message.CmpNoCase( b.message );
            };

    auto byGroup =
            [&]( const ENTRY& a, const ENTRY& b )
            {
                switch( m_grouping )
                {
                case ERC_GROUPING::NONE:     return 0;
                case ERC_GROUPING::SEVERITY: return byKind( a, b );
                case ERC_GROUPING::CATEGORY: return byCategory( a, b );
                case ERC_GROUPING::CHECK:    return byCheck( a, b );
                case ERC_GROUPING::SHEET:    return bySheet( a, b );
                }

                return 0;
            };

    auto bySort =
            [&]( const ENTRY& a, const ENTRY& b )
            {
                int c = 0;

                switch( m_sort )
                {
                case ERC_SORT::SEVERITY: c = byKind( a, b );    break;
                case ERC_SORT::CHECK:    c = byCheck( a, b );   break;
                case ERC_SORT::SHEET:    c = bySheet( a, b );   break;
                case ERC_SORT::MESSAGE:  c = byMessage( a, b ); break;
                }

                if( c == 0 )
                    c = bySheet( a, b );

                if( c == 0 )
                    c = byPosition( a, b );

                return c;
            };

    std::stable_sort( m_filtered.begin(), m_filtered.end(),
                      [&]( const ENTRY& a, const ENTRY& b )
                      {
                          if( int c = byGroup( a, b ) )
                              return c < 0;

                          return bySort( a, b ) < 0;
                      } );
}


int SHEETLIST_ERC_ITEMS_PROVIDER::GetSeverities() const
{
    return m_severities;
}


int SHEETLIST_ERC_ITEMS_PROVIDER::GetCount( int aSeverity ) const
{
    if( aSeverity < 0 )
        return m_filtered.size();

    int count = 0;

    if( aSeverity & RPT_SEVERITY_ERROR )
        count += GetKindCount( ERC_MARKER_KIND::ERROR );

    if( aSeverity & RPT_SEVERITY_WARNING )
        count += GetKindCount( ERC_MARKER_KIND::WARNING );

    if( aSeverity & RPT_SEVERITY_INFO )
        count += GetKindCount( ERC_MARKER_KIND::SUGGESTION ) + GetKindCount( ERC_MARKER_KIND::INFO )
                 + GetKindCount( ERC_MARKER_KIND::STYLE );

    if( aSeverity & RPT_SEVERITY_EXCLUSION )
        count += GetKindCount( ERC_MARKER_KIND::EXCLUSION );

    return count;
}


std::shared_ptr<ERC_ITEM> SHEETLIST_ERC_ITEMS_PROVIDER::GetERCItem( int aIndex ) const
{
    SCH_MARKER* marker = m_filtered[ aIndex ].marker;

    return marker ? std::static_pointer_cast<ERC_ITEM>( marker->GetRCItem() ) : nullptr;
}


std::shared_ptr<RC_ITEM> SHEETLIST_ERC_ITEMS_PROVIDER::GetItem( int aIndex ) const
{
    return GetERCItem( aIndex );
}


void SHEETLIST_ERC_ITEMS_PROVIDER::SetMarkerExcluded( SCH_MARKER* aMarker, bool aExcluded,
                                                     const wxString& aComment )
{
    // Toggling the exclusion moves the marker between the exclusion bucket and its error/warning
    // bucket, so the cached counts must follow the transition. Route the mutation through here so
    // the old severity is captured before the marker flips.
    if( aMarker->IsExcluded() == aExcluded )
    {
        aMarker->SetExcluded( aExcluded, aComment );
        return;
    }

    adjustCount( aMarker, -1 );
    aMarker->SetExcluded( aExcluded, aComment );
    adjustCount( aMarker, 1 );
}


void SHEETLIST_ERC_ITEMS_PROVIDER::DeleteItem( int aIndex, bool aDeep )
{
    SCH_MARKER* marker = m_filtered[ aIndex ].marker;
    m_filtered.erase( m_filtered.begin() + aIndex );

    adjustCount( marker, -1 );

    if( aDeep )
    {
        SCH_SCREENS screens( m_schematic->Root() );
        screens.DeleteMarker( marker );
    }
}


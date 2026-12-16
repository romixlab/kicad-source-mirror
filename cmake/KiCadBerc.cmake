# better_erc as a static library with its cxx bridge, for eeschema's ERC (KICAD_BERC).
#
# better_erc comes from BERC_SOURCE_DIR when set (a local checkout), else by FetchContent
# at BERC_GIT_TAG.  Corrosion comes from the system when installed, else by FetchContent.
# Defines the target berc_cxx: the generated bridge, linked to the Rust static library.

include( FetchContent )

set( BERC_SOURCE_DIR "" CACHE PATH "A local better_erc checkout; empty: fetch BERC_GIT_TAG" )
set( BERC_GIT_REPOSITORY "https://github.com/romixlab/better_erc.git" CACHE STRING "better_erc repository" )
set( BERC_GIT_TAG "60940d6ebf380c56b5228332267a33d6d44f58b5" CACHE STRING "better_erc commit to build" )

find_package( Corrosion 0.5 QUIET )

if( NOT Corrosion_FOUND )
    FetchContent_Declare( Corrosion
        GIT_REPOSITORY https://github.com/corrosion-rs/corrosion.git
        GIT_TAG        v0.6.1 )
    FetchContent_MakeAvailable( Corrosion )
endif()

if( BERC_SOURCE_DIR )
    set( _berc_dir "${BERC_SOURCE_DIR}" )
else()
    FetchContent_Declare( better_erc
        GIT_REPOSITORY "${BERC_GIT_REPOSITORY}"
        GIT_TAG        "${BERC_GIT_TAG}"
        SOURCE_SUBDIR  none )
    FetchContent_MakeAvailable( better_erc )
    set( _berc_dir "${better_erc_SOURCE_DIR}" )
endif()

file( STRINGS "${_berc_dir}/Cargo.toml" _berc_version_line REGEX "^version = " LIMIT_COUNT 1 )
string( REGEX REPLACE "^version = \"([^\"]+)\".*" "\\1" BERC_VERSION "${_berc_version_line}" )
# Only the files that print the version include this header, so a new pin rebuilds only them.
file( CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/berc_version.h"
      CONTENT "#define KICAD_BERC_VERSION \"@BERC_VERSION@\"\n" @ONLY )

message( STATUS "better_erc ${BERC_VERSION} from ${_berc_dir}" )

corrosion_import_crate( MANIFEST_PATH "${_berc_dir}/Cargo.toml"
    CRATES better_erc_cxx
    CRATE_TYPES staticlib
    LOCKED )

corrosion_add_cxxbridge( berc_cxx
    CRATE better_erc_cxx
    FILES lib.rs )

# The checks register themselves through inventory: keep every object of the archive.
target_link_libraries( berc_cxx INTERFACE "$<LINK_LIBRARY:WHOLE_ARCHIVE,better_erc_cxx>" )

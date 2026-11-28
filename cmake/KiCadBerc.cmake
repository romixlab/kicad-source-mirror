# better_erc as a static library with its cxx bridge, for eeschema's ERC (KICAD_BERC).
#
# better_erc comes from BERC_SOURCE_DIR when set (a local checkout), else by FetchContent
# at BERC_GIT_TAG.  Corrosion comes from the system when installed, else by FetchContent.
# Defines the target berc_cxx: the generated bridge, linked to the Rust static library.

include( FetchContent )

set( BERC_SOURCE_DIR "" CACHE PATH "A local better_erc checkout; empty: fetch BERC_GIT_TAG" )
set( BERC_GIT_REPOSITORY "https://github.com/romixlab/better_erc.git" CACHE STRING "better_erc repository" )
set( BERC_GIT_TAG "d78c9af32c1b12c054ea90b79ac86d120c4e92db" CACHE STRING "better_erc commit to build" )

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

message( STATUS "better_erc from ${_berc_dir}" )

corrosion_import_crate( MANIFEST_PATH "${_berc_dir}/Cargo.toml"
    CRATES better_erc_cxx
    CRATE_TYPES staticlib
    LOCKED )

corrosion_add_cxxbridge( berc_cxx
    CRATE better_erc_cxx
    FILES lib.rs )

# The checks register themselves through inventory: keep every object of the archive.
target_link_libraries( berc_cxx INTERFACE "$<LINK_LIBRARY:WHOLE_ARCHIVE,better_erc_cxx>" )

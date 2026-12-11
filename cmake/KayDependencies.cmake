# SPDX-License-Identifier: MIT
# Third-party dependencies, pinned by URL and SHA256 (no package manager):
#   SDL3     the installed package when it is compatible, otherwise built from the pinned source archive
#   doctest  always fetched, and only when KAY_BUILD_TESTS is ON
# Consumers link SDL3::SDL3 and doctest::doctest.
include_guard(GLOBAL)
include(FetchContent)

# SDL build options. They matter only when SDL3 is built from source; normal variables override SDL's
# option()s.
set(SDL_SHARED ON)
set(SDL_STATIC OFF)
set(SDL_TEST_LIBRARY OFF)
set(SDL_EXAMPLES OFF)

FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz
    URL_HASH SHA256=f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f
    SYSTEM
    EXCLUDE_FROM_ALL
    # Must stay last: everything after FIND_PACKAGE_ARGS is passed to find_package().
    FIND_PACKAGE_ARGS 3.4 CONFIG)
FetchContent_MakeAvailable(SDL3)

# FetchContent_MakeAvailable is a macro, so SDL3_FOUND from its find_package() call is visible here.
if(SDL3_FOUND)
    set(KAY_SDL3_SOURCE "system")
else()
    set(KAY_SDL3_SOURCE "fetched")
endif()

if(KAY_BUILD_TESTS)
    set(DOCTEST_NO_INSTALL ON)
    set(DOCTEST_WITH_TESTS OFF)
    # tests/main.cpp provides main(), so doctest's prebuilt main library is not needed.
    set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF)
    FetchContent_Declare(doctest
        URL https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz
        URL_HASH SHA256=174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331
        SYSTEM
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(doctest)
endif()

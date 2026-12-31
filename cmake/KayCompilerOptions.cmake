# SPDX-License-Identifier: MIT
# Compiler settings for KayEngine targets, as INTERFACE libraries that each target links PRIVATE:
#   kay-warnings        the project warning set, plus -Werror / /WX when KAY_WARNINGS_AS_ERRORS is ON
#   kay-sanitizers      AddressSanitizer + UndefinedBehaviorSanitizer when KAY_SANITIZERS is ON, ThreadSanitizer
#                       when it is "thread" (GCC/Clang)
#   kay-architecture    -march=x86-64-v3 (/arch:AVX2 with MSVC) when KAY_X86_64_V3 is ON
#   kay-engine-options  the three above plus no exceptions and no RTTI. Engine code only: the tests keep
#                       exceptions and RTTI because doctest needs them.
include_guard(GLOBAL)

add_library(kay-warnings INTERFACE)
if(MSVC)
    target_compile_options(kay-warnings INTERFACE /W4 /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor)
    if(KAY_WARNINGS_AS_ERRORS)
        target_compile_options(kay-warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(kay-warnings INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
        -Wnon-virtual-dtor -Woverloaded-virtual -Wcast-align -Wdouble-promotion -Wformat=2
        -Wimplicit-fallthrough
        # GCC only: Clang does not implement these.
        $<$<CXX_COMPILER_ID:GNU>:-Wduplicated-cond>
        $<$<CXX_COMPILER_ID:GNU>:-Wduplicated-branches>
        $<$<CXX_COMPILER_ID:GNU>:-Wlogical-op>)
    if(KAY_WARNINGS_AS_ERRORS)
        target_compile_options(kay-warnings INTERFACE -Werror)
    endif()
endif()

add_library(kay-sanitizers INTERFACE)
if(KAY_SANITIZERS)
    if(MSVC)
        message(WARNING "KAY_SANITIZERS is supported only with GCC and Clang; ignored for this compiler.")
    else()
        # The sanitizer runtimes must be linked too, so the same flags go to the compiler and the linker.
        # ThreadSanitizer cannot run with AddressSanitizer: "thread" asks for it alone.
        string(TOLOWER "${KAY_SANITIZERS}" _kaySanitizers)
        if(_kaySanitizers STREQUAL "thread")
            set(_kaySanitizerFlags -fsanitize=thread -fno-omit-frame-pointer)
        else()
            # Not UBSan's "vptr" check: it reads the RTTI of the objects, which the engine does not have, and
            # would report every object with virtual functions that enkiTS or the C++ library receives from it.
            set(_kaySanitizerFlags -fsanitize=address,undefined -fno-sanitize=vptr -fno-omit-frame-pointer)
        endif()
        unset(_kaySanitizers)
        target_compile_options(kay-sanitizers INTERFACE ${_kaySanitizerFlags})
        target_link_options(kay-sanitizers INTERFACE ${_kaySanitizerFlags})
        unset(_kaySanitizerFlags)
    endif()
endif()

# The third-party libraries do not link it: only the engine, the sandbox and the tests, and the header-only
# libraries compiled inside them (stb_image, cgltf, VMA), get the target architecture.
add_library(kay-architecture INTERFACE)
if(KAY_X86_64_V3)
    if(MSVC)
        target_compile_options(kay-architecture INTERFACE /arch:AVX2)
    else()
        target_compile_options(kay-architecture INTERFACE -march=x86-64-v3)
    endif()
endif()

add_library(kay-engine-options INTERFACE)
target_link_libraries(kay-engine-options INTERFACE kay-warnings kay-sanitizers kay-architecture)
if(MSVC)
    target_compile_options(kay-engine-options INTERFACE /EHs-c- /GR-)
    target_compile_definitions(kay-engine-options INTERFACE _HAS_EXCEPTIONS=0)
else()
    target_compile_options(kay-engine-options INTERFACE -fno-exceptions -fno-rtti)
endif()
if(WIN32)
    target_compile_definitions(kay-engine-options INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

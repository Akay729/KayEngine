# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.28)

# Refuse in-source builds before project(), so the compiler checks never write into the source tree.
file(REAL_PATH "${CMAKE_CURRENT_SOURCE_DIR}" _kaySourceDir)
file(REAL_PATH "${CMAKE_CURRENT_BINARY_DIR}" _kayBinaryDir)
if("${_kaySourceDir}" STREQUAL "${_kayBinaryDir}")
    message(FATAL_ERROR
        "In-source builds are not supported. Delete CMakeCache.txt and CMakeFiles/ from the source "
        "directory, then configure with a preset (cmake --preset debug) or into a separate directory "
        "(cmake -B build/debug).")
endif()
unset(_kaySourceDir)
unset(_kayBinaryDir)

project(KayEngine
    VERSION 0.2.0
    DESCRIPTION "Vulkan game engine for indoor games"
    LANGUAGES C CXX)

# Single-config generators default to Debug. Only the top-level project chooses the build type: when
# KayEngine is added to another project, the parent owns that decision.
get_property(_kayMultiConfig GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(PROJECT_IS_TOP_LEVEL AND NOT _kayMultiConfig AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type: Debug, RelWithDebInfo, Release or MinSizeRel" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug RelWithDebInfo Release MinSizeRel)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# The engine uses no C++20 modules. Turning the module scan off saves a preprocessing pass per file and keeps
# GCC's module flags (-fmodules-ts, -fmodule-mapper) out of compile_commands.json, where clangd rejects them.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(PROJECT_IS_TOP_LEVEL)
    # Set before the dependencies, so that a fetched SDL3.dll on Windows lands next to the executables.
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

option(KAY_BUILD_TESTS "Build the unit tests" ${PROJECT_IS_TOP_LEVEL})
option(KAY_BUILD_SANDBOX "Build the sandbox executable" ON)
option(KAY_BUILD_EDITOR "Build the editor of the levels, kay-editor; it needs the sandbox's content" ON)
option(KAY_WARNINGS_AS_ERRORS "Treat compiler and shader warnings as errors" OFF)
# OFF, ON (AddressSanitizer + UndefinedBehaviorSanitizer) or thread (ThreadSanitizer), with GCC or Clang.
set(KAY_SANITIZERS OFF CACHE STRING "Sanitizers: OFF, ON (address + undefined) or thread")
set_property(CACHE KAY_SANITIZERS PROPERTY STRINGS OFF ON thread)
set_property(CACHE KAY_SANITIZERS PROPERTY TYPE STRING)
# Tracy's zones and frames (kay/core/Profile.h) reach a profiler that connects from this machine. The profile
# preset turns it on. Without it the programs contain nothing of Tracy (ctest entry kay-tracy-symbols).
option(KAY_TRACY "Profile with Tracy (on in the profile preset)" OFF)
# Measured in M7.3, they stay off until the project adopts them. They apply to the engine, the sandbox and the
# tests, not to the third-party libraries.
option(KAY_LTO "Link-time optimization of the engine, the sandbox and the tests" OFF)
option(KAY_X86_64_V3
    "Compile the engine, the sandbox and the tests for x86-64-v3 (AVX2, FMA): they do not start on older CPUs"
    OFF)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

# Shaders compile next to the executables (bin/shaders), where the sandbox looks for them at run time.
set(KAY_SHADER_SOURCE_DIR "${PROJECT_SOURCE_DIR}/shaders")
set(KAY_SHADER_OUTPUT_DIR "${CMAKE_BINARY_DIR}/bin/shaders")

include(KayCompilerOptions)
include(KayDependencies)
include(KayShaders)

# KAY_LTO: the variable turns on INTERPROCEDURAL_OPTIMIZATION for the targets created from here on, the engine
# modules, the sandbox and the tests. The third-party targets, created by KayDependencies above, keep their usual
# build. With GCC, CMake then compiles with -flto=auto -fno-fat-lto-objects and archives with gcc-ar.
if(KAY_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT _kayLtoSupported OUTPUT _kayLtoError LANGUAGES C CXX)
    if(NOT _kayLtoSupported)
        message(FATAL_ERROR "KAY_LTO: the compiler cannot optimize at link time: ${_kayLtoError}")
    endif()
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    unset(_kayLtoSupported)
    unset(_kayLtoError)
endif()

add_subdirectory(engine)
add_subdirectory(shaders)
add_subdirectory(tools/cook)
add_subdirectory(tools/bake)
if(KAY_BUILD_SANDBOX)
    add_subdirectory(content)
    add_subdirectory(sandbox)
    if(KAY_BUILD_EDITOR)
        add_subdirectory(tools/editor)
    endif()
endif()
if(KAY_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Configure summary.
if(_kayMultiConfig)
    set(_kayBuildType "multi-config (${CMAKE_CONFIGURATION_TYPES})")
elseif(CMAKE_BUILD_TYPE)
    set(_kayBuildType "${CMAKE_BUILD_TYPE}")
else()
    set(_kayBuildType "(none)")
endif()
if(KAY_SPIRV_VAL)
    set(_kaySpirvVal "${KAY_SPIRV_VAL}")
else()
    set(_kaySpirvVal "not found (SPIR-V validation skipped)")
endif()
if(KAY_SDL3_SOURCE STREQUAL "system")
    set(_kaySdl3 "system ${SDL3_VERSION}")
else()
    set(_kaySdl3 "fetched (built from source)")
endif()
message(STATUS "KayEngine ${PROJECT_VERSION}")
message(STATUS "  Build type: ${_kayBuildType}")
message(STATUS "  slangc:     ${KAY_SLANGC} (${KAY_SLANGC_VERSION})")
message(STATUS "  spirv-val:  ${_kaySpirvVal}")
message(STATUS "  SDL3:       ${_kaySdl3}")
message(STATUS "  Options:    tests=${KAY_BUILD_TESTS} sandbox=${KAY_BUILD_SANDBOX} editor=${KAY_BUILD_EDITOR} "
    "warnings-as-errors=${KAY_WARNINGS_AS_ERRORS} sanitizers=${KAY_SANITIZERS} tracy=${KAY_TRACY} lto=${KAY_LTO} "
    "x86-64-v3=${KAY_X86_64_V3}")
unset(_kayBuildType)
unset(_kaySpirvVal)
unset(_kaySdl3)

# SPDX-License-Identifier: MIT
# Shader toolchain: finds slangc (required) and spirv-val (optional) and provides
#
#   kay_add_shaders(<target> OUTPUT_DIR <dir> SOURCES <file.slang>... [INCLUDE_DIRS <dir>...]
#       [DISABLED_WARNINGS <number>...])
#
# which compiles each source to <dir>/<stem>.spv at build time, validates the result with spirv-val when it is
# available, and rebuilds a shader when any module it imports changes (through slangc's depfile).
# KAY_SHADER_SOURCE_DIR is the import root: `import common.math;` resolves to common/math.slang.
include_guard(GLOBAL)

if(NOT KAY_SHADER_SOURCE_DIR)
    message(FATAL_ERROR "Set KAY_SHADER_SOURCE_DIR before include(KayShaders).")
endif()

# The Slang release KayEngine is tested with (see ARCHITECTURE.md).
set(KAY_SLANG_VERSION "2026.24")

find_program(KAY_SLANGC
    NAMES slangc
    HINTS "$ENV{SLANG_ROOT}/bin" "$ENV{VULKAN_SDK}/bin" "$ENV{HOME}/.local/opt/slang/bin"
    DOC "Slang shader compiler")
if(NOT KAY_SLANGC)
    message(FATAL_ERROR
        "slangc (the Slang shader compiler) was not found. Download Slang ${KAY_SLANG_VERSION} from "
        "https://github.com/shader-slang/slang/releases and install it as described in ARCHITECTURE.md "
        "(~/.local/opt/slang), or set the SLANG_ROOT environment variable to the Slang directory, or "
        "pass -DKAY_SLANGC=/path/to/slangc. Note: Fedora's 'slang' package is S-Lang, an unrelated "
        "library that does not provide slangc.")
endif()

# `slangc -v` prints the bare version (e.g. 2026.24); both streams are captured in case it uses stderr.
execute_process(
    COMMAND "${KAY_SLANGC}" -v
    OUTPUT_VARIABLE KAY_SLANGC_VERSION
    ERROR_VARIABLE KAY_SLANGC_VERSION
    RESULT_VARIABLE _kaySlangcResult)
string(STRIP "${KAY_SLANGC_VERSION}" KAY_SLANGC_VERSION)
if(NOT _kaySlangcResult EQUAL 0 OR NOT "${KAY_SLANGC_VERSION}" STREQUAL "${KAY_SLANG_VERSION}")
    message(WARNING
        "${KAY_SLANGC} reports version '${KAY_SLANGC_VERSION}', but KayEngine is tested with Slang "
        "${KAY_SLANG_VERSION}. Shaders may fail to compile or compile differently.")
endif()
unset(_kaySlangcResult)

find_program(KAY_SPIRV_VAL
    NAMES spirv-val
    HINTS "$ENV{VULKAN_SDK}/bin"
    DOC "SPIR-V validator from SPIRV-Tools")
if(NOT KAY_SPIRV_VAL)
    message(WARNING
        "spirv-val was not found: compiled shaders will not be validated. Install SPIRV-Tools "
        "(Fedora: sudo dnf install spirv-tools) or the Vulkan SDK.")
endif()

function(kay_add_shaders target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "OUTPUT_DIR" "SOURCES;INCLUDE_DIRS;DISABLED_WARNINGS")
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "kay_add_shaders(${target}): unknown arguments: ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT ARG_OUTPUT_DIR OR NOT ARG_SOURCES)
        message(FATAL_ERROR "kay_add_shaders(${target}): OUTPUT_DIR and SOURCES are required.")
    endif()
    cmake_path(ABSOLUTE_PATH ARG_OUTPUT_DIR BASE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" NORMALIZE
        OUTPUT_VARIABLE outputDir)

    set(warningArgs "")
    if(KAY_WARNINGS_AS_ERRORS)
        set(warningArgs -warnings-as-errors all)
    endif()
    if(ARG_DISABLED_WARNINGS)
        list(JOIN ARG_DISABLED_WARNINGS "," disabledWarnings)
        list(APPEND warningArgs -warnings-disable "${disabledWarnings}")
    endif()

    set(includeArgs "")
    foreach(directory IN LISTS ARG_INCLUDE_DIRS)
        list(APPEND includeArgs -I "${directory}")
    endforeach()

    set(sourcePaths "")
    set(spvPaths "")
    set(stems "")
    foreach(source IN LISTS ARG_SOURCES)
        cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE
            OUTPUT_VARIABLE sourcePath)
        cmake_path(GET sourcePath STEM LAST_ONLY stem)
        if(stem IN_LIST stems)
            message(FATAL_ERROR "kay_add_shaders(${target}): more than one source compiles to ${stem}.spv.")
        endif()
        list(APPEND stems "${stem}")

        set(spvPath "${outputDir}/${stem}.spv")
        set(depfilePath "${CMAKE_CURRENT_BINARY_DIR}/${stem}.spv.d")

        # slangc writes the -o argument verbatim as the target of its depfile. With policy CMP0116, CMake
        # reads relative depfile paths against CMAKE_CURRENT_BINARY_DIR and rewrites them into the paths
        # Ninja knows, so -o is given relative to that directory, which is also the working directory.
        cmake_path(RELATIVE_PATH spvPath BASE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" OUTPUT_VARIABLE spvArg)
        if(spvArg STREQUAL "")
            # No relative form exists (e.g. another drive on Windows): the absolute path still works.
            set(spvArg "${spvPath}")
        endif()

        set(validateCommand "")
        if(KAY_SPIRV_VAL)
            set(validateCommand
                COMMAND "${KAY_SPIRV_VAL}" --target-env vulkan1.3 --scalar-block-layout "${spvPath}")
        endif()

        # COMMAND_EXPAND_LISTS removes the generator expressions that evaluate to an empty string (-g2 outside
        # Debug and RelWithDebInfo) instead of passing an empty argument to slangc.
        # The profile adds sm_6_6 to SPIR-V 1.6: Slang's texture types declare capabilities (image queries,
        # sparse residency, ...) that plain spirv_1_6 lacks, and slangc would warn that it upgrades the profile
        # for every shader that uses a texture. Only what a shader really uses reaches the SPIR-V, which
        # spirv-val and the validation layer check.
        add_custom_command(
            OUTPUT "${spvPath}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${outputDir}"
            COMMAND "${KAY_SLANGC}" "${sourcePath}"
                -I "${KAY_SHADER_SOURCE_DIR}"
                ${includeArgs}
                -target spirv -profile spirv_1_6+sm_6_6
                -fvk-use-entrypoint-name -fvk-use-scalar-layout -matrix-layout-column-major
                "$<IF:$<CONFIG:Debug>,-O0,-O2>"
                "$<$<CONFIG:Debug,RelWithDebInfo>:-g2>"
                ${warningArgs}
                -depfile "${depfilePath}"
                -o "${spvArg}"
            ${validateCommand}
            DEPENDS "${sourcePath}"
            DEPFILE "${depfilePath}"
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
            COMMENT "Slang: ${source} -> ${stem}.spv"
            VERBATIM
            COMMAND_EXPAND_LISTS)

        list(APPEND sourcePaths "${sourcePath}")
        list(APPEND spvPaths "${spvPath}")
    endforeach()

    add_custom_target(${target} ALL DEPENDS ${spvPaths} SOURCES ${sourcePaths})
endfunction()

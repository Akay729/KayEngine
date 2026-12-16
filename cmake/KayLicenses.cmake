# SPDX-License-Identifier: MIT
# The license texts that every build carries with it, in bin/licenses/: one folder for the engine and one for
# each third-party library built into the programs, with the files their licenses (MIT, zlib, Apache-2.0)
# ask to ship, and an index, README.txt, with name, version and license of each. The files are copied when
# CMake configures. Only the top-level project writes them, since bin/ is its folder.
#
#   kay_add_license(NAME <folder> VERSION <version> TERMS <license> SOURCE_DIR <dir> FILES <file>...
#                   [NOTES <line>...])
#       copies the FILES, relative to SOURCE_DIR, into bin/licenses/<folder>/ and adds an entry to the index,
#       with TERMS as the name of the license (the keyword is not LICENSE, a common name for the file itself);
#       a missing file stops the configure, so that a dependency update that moves its license is noticed.
#   kay_write_license_index()
#       writes bin/licenses/README.txt, after the last kay_add_license().
include_guard(GLOBAL)

set(KAY_LICENSES_DIR "${CMAKE_BINARY_DIR}/bin/licenses")
set_property(GLOBAL PROPERTY KAY_LICENSE_INDEX "")

function(kay_add_license)
    if(NOT PROJECT_IS_TOP_LEVEL)
        return()
    endif()
    cmake_parse_arguments(PARSE_ARGV 0 arg "" "NAME;VERSION;TERMS;SOURCE_DIR" "FILES;NOTES")
    if(NOT arg_NAME OR NOT arg_VERSION OR NOT arg_TERMS OR NOT arg_SOURCE_DIR OR NOT arg_FILES)
        message(FATAL_ERROR "kay_add_license: NAME, VERSION, TERMS, SOURCE_DIR and FILES are required")
    endif()
    foreach(file IN LISTS arg_FILES)
        if(NOT EXISTS "${arg_SOURCE_DIR}/${file}")
            message(FATAL_ERROR "kay_add_license: ${arg_NAME} has no ${file} in ${arg_SOURCE_DIR}")
        endif()
        configure_file("${arg_SOURCE_DIR}/${file}" "${KAY_LICENSES_DIR}/${arg_NAME}/${file}" COPYONLY)
    endforeach()

    list(TRANSFORM arg_FILES PREPEND "${arg_NAME}/" OUTPUT_VARIABLE files)
    list(JOIN files ", " files)
    set(entry "${arg_NAME} ${arg_VERSION}\n    License: ${arg_TERMS}\n    Files: ${files}\n")
    foreach(note IN LISTS arg_NOTES)
        string(APPEND entry "    ${note}\n")
    endforeach()
    set_property(GLOBAL APPEND_STRING PROPERTY KAY_LICENSE_INDEX "\n${entry}")
endfunction()

function(kay_write_license_index)
    if(NOT PROJECT_IS_TOP_LEVEL)
        return()
    endif()
    get_property(index GLOBAL PROPERTY KAY_LICENSE_INDEX)
    # file(CONFIGURE) rewrites the file only when its text changes.
    file(CONFIGURE OUTPUT "${KAY_LICENSES_DIR}/README.txt" CONTENT
"KayEngine ${PROJECT_VERSION}: the licenses of the engine and of the third-party code built into its programs.
Each folder holds the license texts of one component.
${index}
Not in this folder: the system libraries the programs load (the Vulkan loader and driver, and SDL3 when the
build uses the installed package), whose licenses come with them, and doctest, which only the tests use.
" @ONLY)
endfunction()

kay_add_license(NAME KayEngine VERSION "${PROJECT_VERSION}" TERMS "MIT"
    SOURCE_DIR "${PROJECT_SOURCE_DIR}" FILES LICENSE)

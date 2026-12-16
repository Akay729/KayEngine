# SPDX-License-Identifier: MIT
# Writes the source file with the engine's version and git commit (kay/core/Version.h). Run in script mode
# (cmake -P) at every build by the kay-version target of engine/core, so that the commit is that of the last
# build. configure_file() rewrites the file only when its text changes: a build without a new commit
# recompiles nothing.
#
# Inputs (-D): KAY_VERSION_TEMPLATE, KAY_VERSION_OUTPUT, KAY_VERSION_MAJOR, KAY_VERSION_MINOR,
# KAY_VERSION_PATCH, KAY_SOURCE_DIR (the engine's sources) and KAY_GIT_EXECUTABLE (empty without git).
cmake_minimum_required(VERSION 3.28)

foreach(_kayInput IN ITEMS KAY_VERSION_TEMPLATE KAY_VERSION_OUTPUT KAY_VERSION_MAJOR KAY_VERSION_MINOR
                           KAY_VERSION_PATCH KAY_SOURCE_DIR)
    if(NOT DEFINED ${_kayInput})
        message(FATAL_ERROR "KayVersion.cmake: ${_kayInput} is not set")
    endif()
endforeach()

set(KAY_BUILD_COMMIT "unknown")
if(KAY_GIT_EXECUTABLE)
    # The commit counts only when the engine's folder is the top of the clone. Sources copied without their
    # .git into another project's clone would otherwise get that project's commit.
    execute_process(
        COMMAND "${KAY_GIT_EXECUTABLE}" rev-parse --show-toplevel --short=7 HEAD
        WORKING_DIRECTORY "${KAY_SOURCE_DIR}"
        RESULT_VARIABLE _kayResult
        OUTPUT_VARIABLE _kayOutput
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(_kayResult EQUAL 0)
        string(REPLACE "\n" ";" _kayLines "${_kayOutput}")
        list(LENGTH _kayLines _kayLineCount)
        if(_kayLineCount EQUAL 2)
            list(GET _kayLines 0 _kayTopLevel)
            list(GET _kayLines 1 _kayCommit)
            file(REAL_PATH "${_kayTopLevel}" _kayTopLevel)
            file(REAL_PATH "${KAY_SOURCE_DIR}" _kaySourceDir)
            if(_kayTopLevel STREQUAL _kaySourceDir)
                set(KAY_BUILD_COMMIT "${_kayCommit}")
                # --no-optional-locks: the build only reads the clone, and never takes the index lock that a
                # git command running at the same time may need.
                execute_process(
                    COMMAND "${KAY_GIT_EXECUTABLE}" --no-optional-locks status --porcelain --untracked-files=no
                    WORKING_DIRECTORY "${KAY_SOURCE_DIR}"
                    RESULT_VARIABLE _kayResult
                    OUTPUT_VARIABLE _kayChanges
                    ERROR_QUIET)
                if(_kayResult EQUAL 0 AND NOT _kayChanges STREQUAL "")
                    string(APPEND KAY_BUILD_COMMIT "-dirty")
                endif()
            endif()
        endif()
    endif()
endif()

configure_file("${KAY_VERSION_TEMPLATE}" "${KAY_VERSION_OUTPUT}" @ONLY)

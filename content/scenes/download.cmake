# SPDX-License-Identifier: MIT
# Downloads the test scenes into this folder, from fixed URLs, and checks each file against its SHA256 (the
# scenes, their sources and licenses are in README.md). Run it from any folder:
#
#     cmake -P content/scenes/download.cmake
#
# A file already here with the right SHA256 is not downloaded again. A download goes into <name>.part, so an
# interrupted one never looks like a scene. When the connection stops, the script asks the server for the
# bytes still missing (an HTTP range), up to kay_attempts times; running it again carries on in the same way.
# The next build copies the scenes into bin/content/scenes/, where the sandbox's --scene finds them.
cmake_minimum_required(VERSION 3.25)

# Each scene: file name, size in bytes, URL, SHA256.
# The Shapespark example room, CC0 1.0, from the commit of 26 September 2022 that added it to the repository.
set(kay_shapespark_commit 0e55e42306dfa8d173c134094e019dc7ceb65b36)
set(kay_scenes
    "shapespark-example-room.glb|62826300|https://media.githubusercontent.com/media/shapespark/shapespark-assets/${kay_shapespark_commit}/shapespark-example-room/shapespark-example-room.glb|f14bb3a64d3cfda07cd54e601bbd8917cfd64e6051a6be40a1fce757fe582c20")
# Requests per file before giving up; each asks only for the bytes still missing.
set(kay_attempts 10)
# Seconds without data after which a request stops and the next one carries on.
set(kay_inactivity_timeout 60)

foreach(kay_scene IN LISTS kay_scenes)
    string(REPLACE "|" ";" kay_fields "${kay_scene}")
    list(GET kay_fields 0 kay_name)
    list(GET kay_fields 1 kay_size)
    list(GET kay_fields 2 kay_url)
    list(GET kay_fields 3 kay_sha256)
    set(kay_destination "${CMAKE_CURRENT_LIST_DIR}/${kay_name}")
    set(kay_part "${kay_destination}.part")
    set(kay_chunk "${kay_destination}.chunk")
    if(EXISTS "${kay_destination}")
        file(SHA256 "${kay_destination}" kay_actual)
        if(kay_actual STREQUAL kay_sha256)
            message(STATUS "${kay_name}: already downloaded")
            continue()
        endif()
        message(STATUS "${kay_name}: the file here has another SHA256, downloading it again")
        file(REMOVE "${kay_destination}")
    endif()

    message(STATUS "${kay_name}: ${kay_url}")
    foreach(kay_attempt RANGE 1 ${kay_attempts})
        set(kay_have 0)
        if(EXISTS "${kay_part}")
            file(SIZE "${kay_part}" kay_have)
        endif()
        if(kay_have GREATER_EQUAL kay_size)
            break()
        endif()
        if(kay_have EQUAL 0)
            message(STATUS "${kay_name}: downloading ${kay_size} bytes")
            file(DOWNLOAD "${kay_url}" "${kay_part}"
                TLS_VERIFY ON
                INACTIVITY_TIMEOUT ${kay_inactivity_timeout}
                SHOW_PROGRESS
                STATUS kay_status)
        else()
            # The bytes already here are a beginning of the file: a stopped download keeps what it received.
            message(STATUS "${kay_name}: carrying on from byte ${kay_have} of ${kay_size}")
            file(REMOVE "${kay_chunk}")
            file(DOWNLOAD "${kay_url}" "${kay_chunk}"
                RANGE_START ${kay_have}
                TLS_VERIFY ON
                INACTIVITY_TIMEOUT ${kay_inactivity_timeout}
                SHOW_PROGRESS
                STATUS kay_status)
            if(EXISTS "${kay_chunk}")
                execute_process(
                    COMMAND "${CMAKE_COMMAND}" -E cat "${kay_part}" "${kay_chunk}"
                    OUTPUT_FILE "${kay_part}.joined"
                    RESULT_VARIABLE kay_joined)
                if(NOT kay_joined EQUAL 0)
                    message(FATAL_ERROR "${kay_name}: cannot join the downloaded parts in ${CMAKE_CURRENT_LIST_DIR}")
                endif()
                file(RENAME "${kay_part}.joined" "${kay_part}")
                file(REMOVE "${kay_chunk}")
            endif()
        endif()
        list(GET kay_status 0 kay_code)
        if(NOT kay_code EQUAL 0)
            list(GET kay_status 1 kay_reason)
            message(STATUS "${kay_name}: the download stopped (${kay_reason}), attempt ${kay_attempt} of ${kay_attempts}")
        endif()
    endforeach()

    set(kay_have 0)
    if(EXISTS "${kay_part}")
        file(SIZE "${kay_part}" kay_have)
    endif()
    if(kay_have LESS kay_size)
        message(FATAL_ERROR
            "${kay_name}: ${kay_have} of ${kay_size} bytes after ${kay_attempts} attempts. Run the script again: "
            "it carries on from there.")
    endif()
    file(SHA256 "${kay_part}" kay_actual)
    if(NOT kay_actual STREQUAL kay_sha256)
        file(REMOVE "${kay_part}")
        message(FATAL_ERROR
            "${kay_name}: the SHA256 is ${kay_actual}, not ${kay_sha256}: the download is deleted. Run the script "
            "again to download it from the start.")
    endif()
    file(RENAME "${kay_part}" "${kay_destination}")
    message(STATUS "${kay_name}: downloaded and checked")
endforeach()

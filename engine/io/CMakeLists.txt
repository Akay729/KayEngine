# SPDX-License-Identifier: MIT
add_library(kay-io STATIC)
add_library(kay::io ALIAS kay-io)

target_sources(kay-io
    PRIVATE
        src/FileSystem.cpp
        src/Json.cpp
        src/SettingsFile.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/io/FileSystem.h
            include/kay/io/Json.h
            include/kay/io/SettingsFile.h)

# yyjson stays behind kay/io/Json.h: no header of its reaches the other modules.
target_link_libraries(kay-io
    PUBLIC kay::core
    PRIVATE yyjson kay-engine-options)

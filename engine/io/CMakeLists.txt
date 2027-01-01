# SPDX-License-Identifier: MIT
add_library(kay-io STATIC)
add_library(kay::io ALIAS kay-io)

target_sources(kay-io
    PRIVATE
        src/AsyncReader.cpp
        src/Compression.cpp
        src/FileSystem.cpp
        src/Json.cpp
        src/Package.cpp
        src/PackageFormat.h
        src/PackageWriter.cpp
        src/Serialize.cpp
        src/SerializeBinary.cpp
        src/SettingsFile.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/io/AsyncReader.h
            include/kay/io/Compression.h
            include/kay/io/FileSystem.h
            include/kay/io/Json.h
            include/kay/io/Package.h
            include/kay/io/PackageWriter.h
            include/kay/io/Serialize.h
            include/kay/io/SettingsFile.h)

# yyjson stays behind kay/io/Json.h and zstd behind kay/io/Compression.h: no header of theirs reaches the other
# modules.
target_link_libraries(kay-io
    PUBLIC kay::core
    PRIVATE yyjson kay-zstd kay-engine-options)

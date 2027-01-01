# SPDX-License-Identifier: MIT
add_library(kay-platform STATIC)
add_library(kay::platform ALIAS kay-platform)

target_sources(kay-platform
    PRIVATE
        src/FileDialog.cpp
        src/FileWatcher.cpp
        src/Platform.cpp
        src/Process.cpp
        src/Window.cpp
        src/Input.cpp
        src/InputNames.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/platform/FileDialog.h
            include/kay/platform/FileWatcher.h
            include/kay/platform/Gamepad.h
            include/kay/platform/Input.h
            include/kay/platform/Platform.h
            include/kay/platform/Process.h
            include/kay/platform/Window.h)

# SDL3 is PRIVATE: platform is the only module that uses SDL, and its public headers do not include it.
target_link_libraries(kay-platform
    PUBLIC kay::core
    PRIVATE SDL3::SDL3 kay-engine-options)

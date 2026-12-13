# SPDX-License-Identifier: MIT
add_library(kay-core STATIC)
add_library(kay::core ALIAS kay-core)

target_sources(kay-core
    PRIVATE
        src/Log.cpp
        src/Assert.cpp
        src/Environment.cpp
        src/File.cpp
        src/Time.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/core/Assert.h
            include/kay/core/Config.h
            include/kay/core/Environment.h
            include/kay/core/File.h
            include/kay/core/Handle.h
            include/kay/core/Log.h
            include/kay/core/Time.h
            include/kay/core/Types.h)

target_compile_features(kay-core PUBLIC cxx_std_20)
target_compile_definitions(kay-core
    PUBLIC
        # Asserts stay on in Debug and RelWithDebInfo (profile builds), off in Release and MinSizeRel.
        "KAY_ASSERTS_ENABLED=$<IF:$<CONFIG:Release,MinSizeRel>,0,1>"
        # The escaped quotes make the macro a string literal: KAY_VERSION_STRING="0.0.1".
        "KAY_VERSION_STRING=\"${PROJECT_VERSION}\"")

# The logger uses std::mutex. -pthread is preferred where the C library does not already provide threads.
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(kay-core
    PUBLIC Threads::Threads
    PRIVATE kay-engine-options)

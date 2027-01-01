# SPDX-License-Identifier: MIT
add_library(kay-core STATIC)
add_library(kay::core ALIAS kay-core)

target_sources(kay-core
    PRIVATE
        src/Log.cpp
        src/LogFile.cpp
        src/LogHistory.cpp
        src/Assert.cpp
        src/CVar.cpp
        src/CrashHandler.cpp
        src/Environment.cpp
        src/File.cpp
        src/Guid.cpp
        src/Hash.cpp
        src/JobSystem.cpp
        src/LinearArena.cpp
        src/Memory.cpp
        src/ReadOnlyFile.cpp
        src/Reflection.cpp
        src/ReflectionCVars.cpp
        src/StackTrace.cpp
        src/Thread.cpp
        src/Time.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/core/Assert.h
            include/kay/core/CVar.h
            include/kay/core/Config.h
            include/kay/core/CrashHandler.h
            include/kay/core/Environment.h
            include/kay/core/File.h
            include/kay/core/Guid.h
            include/kay/core/Handle.h
            include/kay/core/Hash.h
            include/kay/core/JobSystem.h
            include/kay/core/LinearArena.h
            include/kay/core/Log.h
            include/kay/core/LogFile.h
            include/kay/core/LogHistory.h
            include/kay/core/Memory.h
            include/kay/core/Profile.h
            include/kay/core/ReadOnlyFile.h
            include/kay/core/Reflection.h
            include/kay/core/ReflectionCVars.h
            include/kay/core/StackTrace.h
            include/kay/core/Thread.h
            include/kay/core/Time.h
            include/kay/core/Types.h
            include/kay/core/Version.h)

target_compile_features(kay-core PUBLIC cxx_std_20)
target_compile_definitions(kay-core
    PUBLIC
        # Asserts stay on in Debug and RelWithDebInfo (profile builds), off in Release and MinSizeRel.
        "KAY_ASSERTS_ENABLED=$<IF:$<CONFIG:Release,MinSizeRel>,0,1>"
        # 1 with KAY_TRACY, 0 without: read by kay/core/Profile.h.
        "KAY_TRACY_ENABLED=$<BOOL:${KAY_TRACY}>")

# kay/core/Version.h: the version and the git commit go into a generated source file, rewritten at every build
# by cmake/KayVersion.cmake only when they change. A generated header would instead recompile every file that
# includes it at each commit; this way one file recompiles and the programs relink.
find_package(Git QUIET)
set(_kayVersionSource "${CMAKE_CURRENT_BINARY_DIR}/generated/Version.cpp")
add_custom_target(kay-version
    COMMAND "${CMAKE_COMMAND}"
        "-DKAY_VERSION_TEMPLATE=${CMAKE_CURRENT_SOURCE_DIR}/src/Version.cpp.in"
        "-DKAY_VERSION_OUTPUT=${_kayVersionSource}"
        "-DKAY_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}"
        "-DKAY_VERSION_MINOR=${PROJECT_VERSION_MINOR}"
        "-DKAY_VERSION_PATCH=${PROJECT_VERSION_PATCH}"
        "-DKAY_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DKAY_GIT_EXECUTABLE=${GIT_EXECUTABLE}"
        -P "${PROJECT_SOURCE_DIR}/cmake/KayVersion.cmake"
    BYPRODUCTS "${_kayVersionSource}"
    COMMENT "Reading the version and the git commit"
    VERBATIM)
target_sources(kay-core PRIVATE "${_kayVersionSource}")
add_dependencies(kay-core kay-version)
unset(_kayVersionSource)

# The logger uses std::mutex. -pthread is preferred where the C library does not already provide threads.
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(kay-core
    PUBLIC Threads::Threads
    # enkiTS stays behind kay/core/JobSystem.h and xxHash behind kay/core/Hash.h: no header of theirs reaches the
    # other modules.
    PRIVATE enkiTS kay-xxhash
    PRIVATE kay-engine-options)
# Tracy's client, only with KAY_TRACY. PUBLIC because kay/core/Profile.h, a public header, includes
# <tracy/Tracy.hpp> in those builds: every module and program that uses the macros needs Tracy's headers and the
# TRACY_* definitions that TracyClient carries.
if(KAY_TRACY)
    target_link_libraries(kay-core PUBLIC Tracy::TracyClient)
endif()

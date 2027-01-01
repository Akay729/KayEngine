# SPDX-License-Identifier: MIT
# The library that computes the lightmaps of a level, and kay-bake, the program that does it from the command line:
# for who makes a game, never in one.
add_library(kay-bake-library STATIC)
add_library(kay::bake ALIAS kay-bake-library)

target_sources(kay-bake-library
    PRIVATE
        src/Bc6hEncoder.cpp
        src/Denoiser.cpp
        src/LevelBaker.cpp
        src/LightmapAtlas.cpp
        src/LightmapFilter.cpp
        src/LightmapGBuffer.cpp
        src/LightmapImage.cpp
        src/LightmapSeams.cpp
        src/PathTracer.cpp
        src/ProbeBuilder.cpp
        src/ReflectionBaker.cpp
        src/ReflectionCapture.cpp
        src/ReflectionFilter.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/bake/Bc6hEncoder.h
            include/kay/bake/Denoiser.h
            include/kay/bake/LevelBaker.h
            include/kay/bake/LightmapAtlas.h
            include/kay/bake/LightmapFilter.h
            include/kay/bake/LightmapGBuffer.h
            include/kay/bake/LightmapImage.h
            include/kay/bake/LightmapSeams.h
            include/kay/bake/PathTracer.h
            include/kay/bake/ProbeBuilder.h
            include/kay/bake/ReflectionBaker.h
            include/kay/bake/ReflectionCapture.h
            include/kay/bake/ReflectionFilter.h)

target_link_libraries(kay-bake-library
    PUBLIC kay::core kay::math kay::assets kay::import kay::render
    PRIVATE kay::rhi kay::scene kay::game kay-oidn kay-engine-options)

# Its own shaders, beside those of the engine: no game loads them.
kay_add_shaders(kay-bake-shaders
    OUTPUT_DIR "${KAY_SHADER_OUTPUT_DIR}"
    SOURCES shaders/bc6h_encoder.slang shaders/path_tracer.slang shaders/reflection_filter.slang)
add_dependencies(kay-bake-library kay-bake-shaders)

add_executable(kay-bake
    program/main.cpp
    program/BakeCommand.cpp
    program/BakeCommand.h)
target_link_libraries(kay-bake
    PRIVATE kay::core kay::math kay::platform kay::io kay::rhi kay::assets kay::scene kay::render kay::import kay::bake
            kay-engine-options)

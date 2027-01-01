# SPDX-License-Identifier: MIT
# kay-bake, the library that computes the lightmaps of a level: for the tools, never in a game.
add_library(kay-bake STATIC)
add_library(kay::bake ALIAS kay-bake)

target_sources(kay-bake
    PRIVATE
        src/LightmapAtlas.cpp
        src/LightmapGBuffer.cpp
        src/PathTracer.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/bake/LightmapAtlas.h
            include/kay/bake/LightmapGBuffer.h
            include/kay/bake/PathTracer.h)

target_link_libraries(kay-bake
    PUBLIC kay::core kay::math kay::assets kay::render
    PRIVATE kay::rhi kay::scene kay::game kay-engine-options)

# Its own shaders, beside those of the engine: no game loads them.
kay_add_shaders(kay-bake-shaders
    OUTPUT_DIR "${KAY_SHADER_OUTPUT_DIR}"
    SOURCES shaders/path_tracer.slang)
add_dependencies(kay-bake kay-bake-shaders)

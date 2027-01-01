# SPDX-License-Identifier: MIT
# kay-bake, the library that computes the lightmaps of a level: for the tools, never in a game.
add_library(kay-bake STATIC)
add_library(kay::bake ALIAS kay-bake)

target_sources(kay-bake
    PRIVATE
        src/LightmapAtlas.cpp
        src/LightmapGBuffer.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/bake/LightmapAtlas.h
            include/kay/bake/LightmapGBuffer.h)

target_link_libraries(kay-bake
    PUBLIC kay::core kay::math kay::assets
    PRIVATE kay::scene kay-engine-options)

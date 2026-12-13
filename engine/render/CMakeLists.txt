# SPDX-License-Identifier: MIT
add_library(kay-render STATIC)
add_library(kay::render ALIAS kay-render)

target_sources(kay-render
    PRIVATE
        src/RenderGraph.cpp
        src/TexturePool.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/render/RenderGraph.h
            include/kay/render/TexturePool.h)

# render does not know scene (ARCHITECTURE.md §3): every frame the program copies what render needs out of the
# scene. It draws through rhi only, never with Vulkan directly.
target_link_libraries(kay-render
    PUBLIC kay::core kay::rhi
    PRIVATE kay-engine-options)

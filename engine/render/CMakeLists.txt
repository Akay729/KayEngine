# SPDX-License-Identifier: MIT
add_library(kay-render STATIC)
add_library(kay::render ALIAS kay-render)

target_sources(kay-render
    PRIVATE
        src/ImGuiRenderer.cpp
        src/RenderGraph.cpp
        src/TexturePool.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/render/ImGuiRenderer.h
            include/kay/render/RenderGraph.h
            include/kay/render/TexturePool.h)

# render does not know scene (ARCHITECTURE.md §3): every frame the program copies what render needs out of the
# scene. It draws through rhi only, never with Vulkan directly. platform brings the input for ImGui, and
# kay-imgui is public: the program builds its interface with ImGui's own functions.
target_link_libraries(kay-render
    PUBLIC kay::core kay::platform kay::rhi kay-imgui
    PRIVATE kay-engine-options)

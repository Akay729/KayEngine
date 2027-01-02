# SPDX-License-Identifier: MIT
add_library(kay-render STATIC)
add_library(kay::render ALIAS kay-render)

target_sources(kay-render
    PRIVATE
        src/AmbientOcclusionPass.cpp
        src/Console.cpp
        src/DebugDraw.cpp
        src/DebugDrawPass.cpp
        src/DebugPanel.cpp
        src/DfgTable.cpp
        src/DynamicResolution.cpp
        src/ExposurePass.cpp
        src/FrameConstantsBuffer.cpp
        src/FrameGeometry.cpp
        src/FrameHistory.cpp
        src/FrameUploadBuffer.cpp
        src/FrameUploadBuffer.h
        src/Fsr3Upscaler.cpp
        src/FxaaPass.cpp
        src/GBufferPass.cpp
        src/GBufferViewPass.cpp
        src/GpuAssets.cpp
        src/GpuLightmaps.cpp
        src/GpuReflections.cpp
        src/GpuTypes.h
        src/ImGuiRenderer.cpp
        src/LightClustersPass.cpp
        src/LightingPass.cpp
        src/LightmapViewPass.cpp
        src/QualityPresets.cpp
        src/Reflection.cpp
        src/RenderCVars.cpp
        src/RenderGraph.cpp
        src/Renderer.cpp
        src/RenderSettings.cpp
        src/SceneLights.h
        src/PickingPass.cpp
        src/ShadowPass.cpp
        src/Sgsr2Upscaler.cpp
        src/SmaaPass.cpp
        src/TaaPass.cpp
        src/TextureResidency.cpp
        src/TexturePool.cpp
        src/TimingAverages.cpp
        src/TonemapPass.cpp
        src/TransparentPass.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/render/AmbientOcclusionPass.h
            include/kay/render/Console.h
            include/kay/render/DebugDraw.h
            include/kay/render/DebugDrawPass.h
            include/kay/render/DebugPanel.h
            include/kay/render/DfgTable.h
            include/kay/render/ExposurePass.h
            include/kay/render/FrameConstantsBuffer.h
            include/kay/render/FrameGeometry.h
            include/kay/render/FrameHistory.h
            include/kay/render/FxaaPass.h
            include/kay/render/GBufferPass.h
            include/kay/render/GBufferViewPass.h
            include/kay/render/GpuAssets.h
            include/kay/render/GpuLightmaps.h
            include/kay/render/GpuReflections.h
            include/kay/render/ImGuiRenderer.h
            include/kay/render/LightClustersPass.h
            include/kay/render/LightingPass.h
            include/kay/render/LightmapViewPass.h
            include/kay/render/QualityPresets.h
            include/kay/render/Reflection.h
            include/kay/render/RenderCVars.h
            include/kay/render/RenderGraph.h
            include/kay/render/Renderer.h
            include/kay/render/RenderSettings.h
            include/kay/render/RenderView.h
            include/kay/render/PickingPass.h
            include/kay/render/ShadowPass.h
            include/kay/render/SmaaPass.h
            include/kay/render/TaaPass.h
            include/kay/render/TextureResidency.h
            include/kay/render/TexturePool.h
            include/kay/render/TimingAverages.h
            include/kay/render/TonemapPass.h
            include/kay/render/TransparentPass.h)

# render does not know scene (ARCHITECTURE.md §3): every frame the program copies what render needs out of the
# scene into a RenderView, made of math's matrices and assets' light types. It draws through rhi only, never
# with Vulkan directly. platform brings the input for ImGui, and kay-imgui is public: the program builds its
# interface with ImGui's own functions.
target_link_libraries(kay-render
    PUBLIC kay::core kay::math kay::io kay::platform kay::rhi kay::assets kay-imgui
    PRIVATE kay-smaa kay-engine-options)

// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <memory>
#include <optional>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"
#include "kay/render/ExposurePass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/GpuReflections.h"
#include "kay/render/LightClustersPass.h"
#include "kay/render/PickingPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

class DebugDraw;

struct RendererDesc
{
    // The folder of the compiled shaders, bin/shaders/ next to the program: the Renderer reads the SPIR-V of
    // its passes from there, and its pipelines remember the paths, so that Device::reloadShaders (F5)
    // rebuilds them when the files change.
    std::filesystem::path shaderFolder;
    // The format of the texture the frame ends in: Device::backbufferFormat, or a test image's.
    rhi::Format outputFormat = rhi::Format::Undefined;
    // Added to the usages of the G-buffer and of the image of the G-buffer view, for example CopySource to
    // read the frame's image back (FrameResult::image).
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
    // Draws the final image a second time into FrameResult::capture, which can be read back, as the
    // backbuffer cannot: the pass "Capture", one more in the frame.
    bool capture = false;
    // Can tell what is under a point of the image (Renderer::pick), for the programs where one chooses things
    // with the pointer.
    bool picking = false;
};

// The format of FrameResult::capture: the colors in sRGB, as a screen shows them.
inline constexpr rhi::Format kCaptureFormat = rhi::Format::Rgba8Srgb;

// The texture the frame ends in, imported into the graph in state ColorAttachment: the backbuffer, or a test
// image. Its format is RendererDesc::outputFormat.
struct FrameOutput
{
    GraphTexture texture;
    platform::Extent2D size; // in pixels
};

// The light that kay-bake has computed for a level, on the GPU (game::LevelLight has it).
struct BakedLight
{
    const GpuLightmaps* lightmaps = nullptr;
    const GpuReflections* reflections = nullptr; // only with the lightmaps: both have the same lamps
};

// What Renderer::addFrame added to the graph.
struct FrameResult
{
    // The image the pass "Tonemap" brings onto the output: hdr, with the luminances of the scene in cd/m²,
    // or the image of the G-buffer view (RenderSettings::gbufferView), both in kGBufferHdrFormat with linear
    // colors. A texture of the graph: RenderGraph::texture gives it after execute, for example to read it
    // back.
    GraphTexture image;
    // The size of the 3D image and of the G-buffer: RenderSettings::sceneExtent of the output, or less when
    // the resolution is dynamic (RenderSettings::hasDynamicResolution).
    platform::Extent2D imageSize;
    // The size of `image`: imageSize, or that of the output when the TAA has brought a smaller 3D image to
    // it. The textures of the graph may be larger than either, and hold them in their top-left corner
    // (RenderGraph::usedPart).
    platform::Extent2D shownSize;
    // With RendererDesc::capture, the final image as the pass "Tonemap" draws it onto the output: as large as
    // the output, in kCaptureFormat, and it can be read back. Invalid without.
    GraphTexture capture;
    // The velocity the pass "GBuffer" wrote (GBufferTargets::velocity), when the frame computed it: with
    // RenderSettings::jitter, or for the view Velocity. Invalid otherwise. With the TAA only the parts that
    // move write theirs: elsewhere it holds kVelocityFromDepth, and the TAA computes it from the depth.
    GraphTexture velocity;
    // How far the jitter moved the projection of this frame, in pixels (jitterOffset); 0 without it.
    math::Vec2 jitter{0.0f};
};

// Builds the standard frame (ARCHITECTURE.md §5) out of a RenderView: it owns the passes and their pipelines
// and adds them to the render graph of every frame. The program keeps the window, the input, the scene, the
// interface and the capture: it fills the RenderView, imports its output into the graph, calls addFrame,
// adds its own passes (ImGui) and executes the graph. Created after the Device and destroyed before it.
//
// The frame today: "GBuffer" draws what the camera sees of the view into the G-buffer, at the resolution of
// the settings, with the emitted light in hdr; "AmbientOcclusion" and "AmbientOcclusionFilter", at half
// resolution between "AmbientOcclusionDepth" and "AmbientOcclusionUpsample", compute how much of the ambient
// light reaches each pixel; "LightClusters" lists the lights that reach each block of the view; "Lighting"
// adds to hdr the light of the view's lights and of the ambient light, or that of the lightmaps, which
// "GBuffer" has read, where a surface has one; "Transparent" draws the transparent
// surfaces over it, with the same lights; "Exposure" measures hdr, when the
// settings ask for the automatic exposure; "Tonemap" brings hdr onto the output with the exposure and the
// tonemapping curve, stretching it when it is smaller and averaging it when it is larger. When the settings
// ask for a target of the G-buffer, or for the ambient occlusion, "GBufferView" draws it and takes the place
// of "Exposure": "Tonemap" then shows that image as it is. When the program gives a DebugDraw with lines,
// "DebugDraw" draws them before "Tonemap", which lays them over the final image. "Shadow" draws the shadow
// map of a spot light before "Lighting". The antialiasing is "TAA", between "Transparent" and "Exposure", or
// the MSAA: a G-buffer with more samples per pixel, which "GBuffer" resolves and "Lighting" reads sample by
// sample on the edges. Renderer::pick adds "Picking" and "PickingRead" to one frame.
class Renderer
{
public:
    // Reads the shaders of the passes from desc.shaderFolder and creates the passes; nullopt (logged) when a
    // shader is missing or a pipeline or buffer cannot be created.
    [[nodiscard]] static std::optional<Renderer> create(rhi::Device& device, const RendererDesc& desc);
    // Destroys the passes; the device lets their pipelines and buffers go once the GPU has finished with
    // them.
    ~Renderer();
    Renderer(Renderer&& other) noexcept;
    Renderer& operator=(Renderer&& other) noexcept;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Declares in `settings` the passes that can be turned off (RenderSettings::declarePass), so that the
    // debug panel lists them: "GBuffer", which then only clears the G-buffer; "AmbientOcclusion", without
    // which its filter does not run either and only the occlusion of the materials' maps counts;
    // "LightClusters", without which every pixel computes all the lights: the same image, slower; "Lighting",
    // without which hdr holds the emitted light alone; "Transparent", without which the transparent surfaces
    // are not drawn; "DebugDraw", without which the lines of the debug
    // drawing are not drawn. It needs no Renderer: a program can declare them before it has a device.
    static void declarePasses(RenderSettings& settings);

    // Adds the passes of the frame to `graph`, ending in `output`, and returns the image the frame shows.
    // `view` is drawn with the meshes and materials of `assets`, at the resolution, with the passes and the
    // view of the G-buffer that `settings` ask for. The frame's data (the constants of the frame, the
    // instances) goes into buffers of this frame now, so call it once per frame, between Device::beginFrame
    // and the execution of the graph; `view` and `assets` must live until the graph has executed. With
    // `debugDraw` the frame takes in its shapes (DebugDraw::beginFrame, with RenderView::deltaSeconds) and
    // draws its lines; its labels are for drawDebugLabels. With `bakedLight`, unless it has no lightmaps
    // or RenderSettings::lightmaps is off, they light the instances that have one (RenderInstance::lightmap),
    // the lights of the view that are all in them (assets::BakeMode::Baked) are left out, and the surfaces
    // reflect its reflection probes (RenderSettings::reflectionProbes). It must live until the graph has
    // executed too. nullopt (logged) when a buffer of the frame, or a pipeline that it is
    // the first to need, cannot be created: then the graph is incomplete and must not be executed.
    [[nodiscard]] std::optional<FrameResult> addFrame(RenderGraph& graph, const FrameOutput& output,
                                                      const RenderView& view, const GpuAssets& assets,
                                                      const RenderSettings& settings,
                                                      DebugDraw* debugDraw = nullptr,
                                                      const BakedLight& bakedLight = {});

    // Asks what the next addFrame will show at `position`, in pixels from the top left corner of its output
    // (the center of the first pixel is at 0.5): takePick gives the answer, once, rhi::kFramesInFlight frames
    // later. Another question before then takes the place of the one that is waiting for a frame. It adds the
    // passes "Picking" and "PickingRead" to that frame alone. With RendererDesc::picking only (assert).
    void pick(const math::Vec2& position);
    // The size of the 3D image of the last addFrame (FrameResult::imageSize), which the dynamic resolution
    // changes.
    [[nodiscard]] platform::Extent2D imageSize() const;
    [[nodiscard]] std::optional<PickResult> takePick();

    // About the last addFrame: the draw calls of the pass "GBuffer", one for each part of a mesh; the parts
    // it left out because the camera does not see them (RenderSettings::frustumCulling); the instances of the
    // view whose mesh is not in the GpuAssets.
    [[nodiscard]] u32 drawCount() const;
    [[nodiscard]] u32 culledCount() const;
    // The draw calls of the pass "Transparent" (TransparentPass::drawCount); 0 when it is turned off.
    [[nodiscard]] u32 transparentDrawCount() const;
    // The triangles of the draw calls of those two passes, with the levels of detail that
    // RenderSettings::levelsOfDetail chose, and of those of the shadow map (0 without one).
    [[nodiscard]] u64 triangleCount() const;
    [[nodiscard]] u64 shadowTriangleCount() const;
    [[nodiscard]] u32 skippedInstances() const;
    // The CPU time of the last addFrame that went into choosing what to draw, in milliseconds: the data of
    // the instances, the boxes of their parts and the culling.
    [[nodiscard]] f64 cullingMilliseconds() const;
    // The view and projection of the camera whose frustum the last addFrame compared the parts with: the
    // camera of the view, or the one RenderSettings::freezeCulling holds, to draw it with DebugDraw::frustum.
    // nullopt before the first frame.
    [[nodiscard]] std::optional<math::Mat4> cullingClipFromWorld() const;
    // The view and projection of the shadow map the last addFrame drew (ShadowCamera::clipFromWorld), to draw
    // its frustum; nullopt when no light cast a shadow.
    [[nodiscard]] std::optional<math::Mat4> shadowClipFromWorld() const;
    // The parts the last addFrame drew into the shadow map; 0 without one.
    [[nodiscard]] u32 shadowDrawCount() const;
    // How many frames the image of the last addFrame blends, with a temporal antialiasing
    // (Upscaler::historyFrames): 1 when its history has just started over. 0 when the frame had none.
    [[nodiscard]] u32 historyFrames() const;
    // The samples per pixel of the G-buffer of the last addFrame: 1 without MSAA, otherwise the count of
    // MsaaSettings::samples or, when the GPU does not support it, the nearest one it supports.
    [[nodiscard]] u32 msaaSamples() const;
    // About the last addFrame: the lights of the view, and those the pass "Lighting" used: at most
    // LightingPass::kMaxLights, without those that are all in the lightmaps when the frame shows them; none
    // when the pass is turned off.
    [[nodiscard]] u32 lightCount() const;
    [[nodiscard]] u32 shadedLightCount() const;
    // Whether the last addFrame has shown the lightmaps.
    [[nodiscard]] bool showsLightmaps() const;
    // The reflection probes it used: those that the camera could see, at most GpuReflections::kMaxVisible.
    [[nodiscard]] u32 reflectionCount() const;
    // About the lists of the lights, as the GPU counted them rhi::kFramesInFlight frames before the last
    // addFrame; nullopt in the first frames, and when that frame made no lists
    // (LightClustersPass::statistics).
    [[nodiscard]] std::optional<LightClusterStatistics> lightClusters() const;
    // The exposure value of the last addFrame, without the compensation of the settings: the one of the
    // camera or of the settings, with a pixelCount of 0. With ExposureMode::Automatic the GPU works it out:
    // this is what it did rhi::kFramesInFlight frames before, and nullopt in the first frames. nullopt also
    // for a view of the G-buffer, which is shown without an exposure (but for GBufferView::Lightmap), and
    // before the first frame.
    [[nodiscard]] std::optional<ExposureReading> exposure() const;
    // The bytes of system memory that the passes hold: the lists of the parts to draw, and the SPIR-V they
    // keep. The video memory is in Device::memoryStats.
    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    struct Impl;
    explicit Renderer(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render

// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/RenderGraph.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

class GpuAssets;
struct RenderView;

struct LightmapViewPassDesc
{
    // SPIR-V of shaders/lightmap_view.slang (bin/shaders/lightmap_view.spv). Copied: it can be freed
    // afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipelines when it changes (F5).
    std::filesystem::path shaderPath;
};

// What one frame of the pass shows.
struct LightmapViewParams
{
    math::Mat4 clipFromWorld{1.0f}; // the camera's view and projection, with reversed Z
    platform::Extent2D size;        // of the image
    platform::Extent2D reserved;    // of its texture, when it is larger (TransientTextureDesc::reservedWidth)
    bool drawInstances = true;      // false: the image is black
    // As for GBufferPassParams: nullopt draws every part, and all of its triangles.
    std::optional<math::Frustum> frustum;
    std::optional<DetailView> detail;
    // Added to the usages of the image the pass draws, for example CopySource to read it back.
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
};

// The pass "LightmapView": draws the opaque surfaces with the layout of their lightmaps
// (GBufferView::LightmapUv), to check how large the texels are and where the pieces of the layout end. A
// checkerboard has one square for each texel; each instance has a tint of its own, from RenderInstance::id;
// where the texels are smaller than the pixels the squares fade into their average. A mesh without a layout
// is flat dark red, and where nothing is drawn the image is black. It draws the meshes again, with a depth
// of its own and one sample for each pixel, and is in the graph only in the frames that show it. Created
// after the Device and destroyed before it.
class LightmapViewPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "LightmapView";

    // Creates the pipelines; nullopt (logged) when one cannot be created.
    [[nodiscard]] static std::optional<LightmapViewPass> create(rhi::Device& device,
                                                                const LightmapViewPassDesc& desc);
    // Destroys the pipelines; the device lets them go once the GPU has finished with them.
    ~LightmapViewPass();
    LightmapViewPass(LightmapViewPass&& other) noexcept;
    LightmapViewPass& operator=(LightmapViewPass&& other) noexcept;
    LightmapViewPass(const LightmapViewPass&) = delete;
    LightmapViewPass& operator=(const LightmapViewPass&) = delete;

    // Adds the pass to `graph` and returns the image it draws, a new temporary texture of the graph in
    // kGBufferHdrFormat: the program shows it as it is, without exposure and tonemapping. `geometry` has the
    // instances of `view`. This object, `graph`, `geometry`, `view` and `assets` must live until the graph
    // has executed. Once per frame.
    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, const FrameGeometry& geometry,
                                       const RenderView& view, const GpuAssets& assets,
                                       const LightmapViewParams& params);

    // The bytes of system memory that the list of what it draws holds: none until the view is shown.
    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    struct Impl;
    explicit LightmapViewPass(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render

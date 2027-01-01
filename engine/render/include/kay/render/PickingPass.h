// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/RenderGraph.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

class GpuAssets;

// What is under a point of the image.
struct PickResult
{
    // RenderInstance::id of what is there; nullopt where nothing is drawn.
    std::optional<u32> id;
    math::Vec3 position{0.0f}; // of its surface there, in the world; with an id only
};

struct PickingPassDesc
{
    // SPIR-V of shaders/picking.slang (bin/shaders/picking.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipelines when it changes (F5).
    std::filesystem::path shaderPath;
};

// The passes "Picking" and "PickingRead": draw what a camera sees through one pixel of the image into an
// image of that size, with the number of each instance in the place of its color, and copy it for the CPU.
// They are in the graph only in the frame where somebody asks, and cost next to nothing: the frustum of a
// pixel leaves out nearly everything. What is transparent is there too, but for what its alpha makes
// invisible. Created after the Device and destroyed before it.
class PickingPass
{
public:
    static constexpr std::string_view kName = "Picking";
    static constexpr std::string_view kReadName = "PickingRead";
    // The largest RenderInstance::id that it can tell.
    static constexpr u32 kMaxId = (1u << 24) - 2;

    // nullopt (logged) when the pipelines or the buffers cannot be created.
    [[nodiscard]] static std::optional<PickingPass> create(rhi::Device& device, const PickingPassDesc& desc);
    ~PickingPass();
    PickingPass(PickingPass&& other) noexcept;
    PickingPass& operator=(PickingPass&& other) noexcept;
    PickingPass(const PickingPass&) = delete;
    PickingPass& operator=(const PickingPass&) = delete;

    // Once per frame, before addPasses: takes in what the GPU has found rhi::kFramesInFlight frames ago.
    void beginFrame();
    // Adds the passes for `pixel`, in pixels from the top left corner of an image of `size`, with fractions:
    // the center of the first one is at 0.5. `clipFromWorld` is the camera's view and projection, without the
    // jitter; `detail` chooses the levels of detail, as in the pass "GBuffer". Call it after
    // FrameGeometry::update, at most once per frame; `view` is the one given there.
    void addPasses(RenderGraph& graph, const FrameGeometry& geometry, const RenderView& view,
                   const GpuAssets& assets, const math::Mat4& clipFromWorld, const math::Vec2& pixel,
                   platform::Extent2D size, const std::optional<DetailView>& detail);

    // The answer to the last addPasses that has one, once: nullopt until the GPU has found it.
    [[nodiscard]] std::optional<PickResult> takeResult();

private:
    struct Impl;
    explicit PickingPass(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

// `clipFromWorld` narrowed to one pixel of an image of `size`, the one around `pixel`.
[[nodiscard]] math::Mat4 pixelProjection(const math::Mat4& clipFromWorld, const math::Vec2& pixel,
                                         platform::Extent2D size);

} // namespace kay::render

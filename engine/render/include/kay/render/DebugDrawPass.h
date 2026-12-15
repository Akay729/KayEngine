// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/RenderGraph.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

// The image the pass draws into: the colors in sRGB, as the screen shows them; the alpha is 1 where there is
// a line and 0 elsewhere.
inline constexpr rhi::Format kDebugDrawFormat = rhi::Format::Rgba8Srgb;

struct DebugDrawPassDesc
{
    // SPIR-V of shaders/debug_draw.slang (bin/shaders/debug_draw.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipeline when it changes (F5).
    std::filesystem::path shaderPath;
};

// The pass "DebugDraw": draws the lines of a DebugDraw into an image of their own, hidden by what the depth
// of the scene has in front of them. The pass "Tonemap" lays that image over the final one
// (TonemapParams::overlay), so the lines keep their colors whatever the exposure. Created after the Device
// and destroyed before it.
class DebugDrawPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "DebugDraw";

    // Creates the pipeline; nullopt (logged) when it cannot be created.
    [[nodiscard]] static std::optional<DebugDrawPass> create(rhi::Device& device,
                                                             const DebugDrawPassDesc& desc);
    // Destroys the pipeline and the buffers; the device lets them go once the GPU has finished with them.
    ~DebugDrawPass();
    DebugDrawPass(DebugDrawPass&& other) noexcept;
    DebugDrawPass& operator=(DebugDrawPass&& other) noexcept;
    DebugDrawPass(const DebugDrawPass&) = delete;
    DebugDrawPass& operator=(const DebugDrawPass&) = delete;

    // Adds the pass to `graph` and returns the image it draws, as large as `depth`: `size` pixels. `depth` is
    // the one the scene left, in kGBufferDepthFormat, and the pass does not change it. The lines are seen by
    // the camera of `frameConstants`, the address FrameConstantsBuffer::write returned for this frame; they
    // go into a buffer of this frame now, so call it once per frame. Without lines, or when the buffer cannot
    // be created (logged), it adds nothing and returns an invalid texture.
    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, GraphTexture depth, platform::Extent2D size,
                                       u64 frameConstants, std::span<const DebugLine> lines);

private:
    struct Impl;
    explicit DebugDrawPass(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render

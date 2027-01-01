// SPDX-License-Identifier: MIT
#pragma once

// The picture of a reflection probe: what the game would show all around a point of a level.

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/Renderer.h"

namespace kay::render
{
class GpuAssets;
struct RenderView;
} // namespace kay::render
namespace kay::rhi
{
class Device;
} // namespace kay::rhi

namespace kay::bake
{

// Draws with the renderer of the game, so that a mirror shows the room as the player sees it. Each face is
// drawn twice as large and averaged down, and a little wider than it is, because near the border of the image
// the ambient occlusion does not know what is outside. Destroyed before the GpuAssets and the Device.
class ReflectionCapture
{
public:
    // `shaderFolder` has the compiled shaders of the engine (render::RendererDesc); `emissiveScale` is that
    // of render::RenderSettings. `assets` must live as long as the capture. nullopt, after logging why, when
    // the renderer cannot be created.
    [[nodiscard]] static std::optional<ReflectionCapture> create(rhi::Device& device,
                                                                 const render::GpuAssets& assets,
                                                                 const std::filesystem::path& shaderFolder,
                                                                 f32 emissiveScale = 1.0f);
    ~ReflectionCapture();
    ReflectionCapture(ReflectionCapture&& other) noexcept;
    ReflectionCapture& operator=(ReflectionCapture&& other) noexcept;
    ReflectionCapture(const ReflectionCapture&) = delete;
    ReflectionCapture& operator=(const ReflectionCapture&) = delete;

    // The six faces of a cubemap seen from `position`, of `side` x `side` pixels, one after the other as
    // math::cubeDirection turns them, in linear colors and cd/m². `view` has what there is to draw: its
    // camera does not count. Nothing reflects other probes. Waits for the GPU: not while commands are
    // recorded. nullopt, after logging why, when something is missing for the frames.
    [[nodiscard]] std::optional<std::vector<math::Vec3>> draw(const render::RenderView& view,
                                                              const render::GpuLightmaps& lightmaps,
                                                              const math::Vec3& position, u32 side);

private:
    struct Impl;
    explicit ReflectionCapture(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::bake

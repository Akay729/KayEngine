// SPDX-License-Identifier: MIT
#pragma once

// The reflection probes of a level, from the pictures of the rooms to the compressed cubemaps: the last thing
// that LevelBaker does, when it has the rest of the light.

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "kay/bake/PathTracer.h"
#include "kay/core/Types.h"
#include "kay/import/LightmapFile.h"

namespace kay::assets
{
struct SceneAsset;
} // namespace kay::assets
namespace kay::math
{
struct Aabb;
} // namespace kay::math
namespace kay::render
{
class GpuAssets;
} // namespace kay::render
namespace kay::rhi
{
class Device;
} // namespace kay::rhi
namespace kay::scene
{
struct Level;
} // namespace kay::scene

namespace kay::bake
{

class Bc6hEncoder;

struct ReflectionBakerDesc
{
    std::filesystem::path shaderFolder; // the compiled shaders of the engine
    std::span<const std::byte> filter;  // SPIR-V of reflection_filter.slang
    // What the level looks like: as for the path tracer.
    PathTracerSettings light;
};

// A probe at a time. Destroyed before the GpuAssets and the Device.
class ReflectionBaker
{
public:
    // `still` is stillScene of the level, with the meshes that are in `assets`, and `bounds` the box of what
    // is in it. `light` has the lightmaps and the light probes, already computed: the pictures show them.
    // `assets` must live as long as the baker. nullopt, after logging why, when something of it cannot be
    // read or created, or the level asks for too many probes (scene::reflectionPlaces).
    [[nodiscard]] static std::optional<ReflectionBaker>
    create(rhi::Device& device, const render::GpuAssets& assets, const StillScene& still,
           const math::Aabb& bounds, const scene::Level& level, const import::BakedLightmaps& light,
           const ReflectionBakerDesc& desc);
    ~ReflectionBaker();
    ReflectionBaker(ReflectionBaker&& other) noexcept;
    ReflectionBaker& operator=(ReflectionBaker&& other) noexcept;
    ReflectionBaker(const ReflectionBaker&) = delete;
    ReflectionBaker& operator=(const ReflectionBaker&) = delete;

    [[nodiscard]] bool isDone() const;
    [[nodiscard]] u32 doneCount() const;
    // The next probe: a second or two. Waits for the GPU: not while commands are recorded. False, after
    // logging why, when it cannot go on. Nothing once it is done.
    [[nodiscard]] bool step(Bc6hEncoder& encoder);
    // All of them, once it is done.
    [[nodiscard]] std::vector<import::BakedReflection> takeResult();

private:
    struct Impl;
    explicit ReflectionBaker(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::bake

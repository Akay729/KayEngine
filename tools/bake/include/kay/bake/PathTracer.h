// SPDX-License-Identifier: MIT
#pragma once

// The light that reaches the texels of the lightmaps, and the light probes, computed on the GPU by following
// paths of light among the surfaces (tools/bake/shaders/path_tracer.slang).

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "kay/assets/LightProbes.h"
#include "kay/bake/LightmapGBuffer.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"
#include "kay/render/RenderView.h"

namespace kay::assets
{
struct SceneAsset;
} // namespace kay::assets
namespace kay::render
{
class GpuAssets;
} // namespace kay::render
namespace kay::rhi
{
class CommandList;
class Device;
} // namespace kay::rhi
namespace kay::scene
{
struct Level;
} // namespace kay::scene

namespace kay::bake
{

// A mesh that the light meets.
struct StillInstance
{
    u32 mesh = 0; // its number in render::GpuAssets
    math::Mat4 world{1.0f};
    bool emits = true; // the light of its emissive surfaces counts
    u32 node = 0;      // its id in the level (scene::LevelNode::id), which names its lightmap
};

// What is in a level when nobody has touched anything: what the light meets, and where it comes from.
struct StillScene
{
    std::vector<StillInstance> instances;
    std::vector<render::RenderLight> lights; // of every mode (assets::BakeMode) but Realtime
};

// The meshes and the lights of a level that never move (scene::stillNodes): the meshes without a lightmap
// too, which hide the light and reflect it as the others, but not the lights that the lightmaps must not have
// (assets::BakeMode::Realtime). `asset` is what scene::buildLevel has made of the level,
// and `firstMesh` the number of its first mesh in render::GpuAssets.
[[nodiscard]] StillScene stillScene(const scene::Level& level, const assets::SceneAsset& asset,
                                    u32 firstMesh);

struct PathTracerSettings
{
    static constexpr u32 kMaxBounces = 64;

    // The surfaces that a path meets at most, from 1 to kMaxBounces. With 1 a texel sees the surfaces that
    // emit light, and the others as the lamps alone light them.
    u32 bounces = kMaxBounces;
    // After so many, a path ends at random, the more likely the less light is left, and the others count for
    // it: the light is right on average, a little noisier, and in a white room a path meets five surfaces or
    // six instead of all. With `bounces` or more, no path ends before.
    u32 sureBounces = 3;
    // What is outside, where a path meets nothing: the same in every direction, a linear color in cd/m².
    math::Vec3 sky{0.0f};
    f32 emissiveScale = 1.0f; // as render::RenderSettings::emissiveScale
    // Meters: who has something nearer than this in front has no room to be looked at
    // (TexelLight::insideFraction). 0: only what is inside a solid counts.
    f32 gap = 0.02f;
    // Another number gives other samples, and another noise. The same always gives the same light.
    u32 seed = 1;
};

struct PathTracerDesc
{
    // SPIR-V of tools/bake/shaders/path_tracer.slang (bin/shaders/path_tracer.spv). Copied: it can be freed
    // afterwards.
    std::span<const std::byte> shader;
    PathTracerSettings settings;
};

// The light that reaches a texel, on the side of its normal: linear color, in lux.
struct TexelLight
{
    // Straight from the lamps whose light is all in the lightmaps (assets::BakeMode::Baked): that of the
    // others is up to the game. Computed once: without noise.
    math::Vec3 direct{0.0f};
    // What the surfaces reflect, of all the lamps, what the emissive ones emit, the sky. The average of the
    // samples.
    math::Vec3 indirect{0.0f};
    // Where each of the two comes from: the average of the directions toward it, each as important as its
    // luminance. Shorter than 1 the more the directions are different; 0 without light.
    math::Vec3 directDirection{0.0f};
    math::Vec3 indirectDirection{0.0f};
    // The part of its paths, from 0 to 1, that first meet the back of something: of a solid
    // (assets::MeshPart::closed), or of a surface whose material has one side; or something nearer than
    // PathTracerSettings::gap. Near 0 for a texel where somebody could be; near 1 for one inside a wall, or
    // behind a piece of furniture that stands against it, whose light means nothing.
    f32 insideFraction = 0.0f;
    // How many of its paths have found a light. Few: `indirect` is rough, and another texel as lit as this
    // one can have found none (buildLightmapImage).
    u32 litPaths = 0;
};

// A point of the space for which to compute the light that comes from every direction.
struct ProbePoint
{
    math::Vec3 position{0.0f};
    f32 range = 1.0f; // meters, above 0: of ProbeLight::distances
};
static_assert(sizeof(ProbePoint) == 16, "must match ProbePoint in path_tracer.slang");

struct ProbeLight
{
    // Of a surface that faces each direction, in lux: the two lights that TexelLight has.
    math::SphericalHarmonics direct;
    math::SphericalHarmonics indirect;
    std::array<u8, assets::kProbeDirectionCount> distances{}; // assets::LightProbe::distances
    f32 insideFraction = 0.0f; // the part of its paths that first meet the back of something
};

// Computes the light a little at a time, so that a program goes on drawing meanwhile:
//
//     tracer.begin(gBuffer.texels)
//     while (!tracer.isDone(256))
//         device.submitImmediate([&](rhi::CommandList& commands) { tracer.record(commands, 256, rays); });
//     tracer.readLight()
//
// The result does not depend on how the work is split. Needs a Device with ray queries
// (rhi::Device::rayQueriesSupported). Destroyed before the GpuAssets and the Device.
class PathTracer
{
public:
    // Builds what the rays need to find the surfaces: `assets` must have been made for it
    // (render::GpuAssetsDesc::rayGeometry), with the meshes of `scene` already on the GPU, and stay as it is.
    // A material that blends, such as glass, lets all the light through. nullopt, after logging why, when the
    // GPU cannot.
    [[nodiscard]] static std::optional<PathTracer> create(rhi::Device& device, const PathTracerDesc& desc,
                                                          const render::GpuAssets& assets,
                                                          const StillScene& scene);
    ~PathTracer();
    PathTracer(PathTracer&& other) noexcept;
    PathTracer& operator=(PathTracer&& other) noexcept;
    PathTracer(const PathTracer&) = delete;
    PathTracer& operator=(const PathTracer&) = delete;

    // Starts again with other texels, for example those of the next page: 88 bytes of video memory each.
    // False, after logging why, when there is no room for them.
    [[nodiscard]] bool begin(std::span<const LightmapTexel> texels);
    // The same with probes, which readProbes reads: 264 bytes each, or 4 KiB when they are few. A sample of
    // theirs costs as one of a texel, but they look everywhere around them: they need more.
    [[nodiscard]] bool beginProbes(std::span<const ProbePoint> probes);
    // One dispatch, of about `maxRays` rays, that goes on toward `samples` samples for each of them; nothing
    // when they are already there. Returns about how many rays they are. The GPU must not be kept busy for
    // seconds, or the system takes it away from the program. The light is the same, to the last bit, whatever
    // the rays of each dispatch.
    u32 record(rhi::CommandList& commands, u32 samples, u32 maxRays);
    // True when each of them has the light of the lamps and at least `samples` samples of the rest.
    [[nodiscard]] bool isDone(u32 samples) const;
    // How many samples each of them has by now: for a probe, they go up a few at a time.
    [[nodiscard]] u32 samplesDone() const;
    // The light computed so far, one for each texel of begin. Waits for the GPU. Not while commands are
    // recorded, nor before isDone(0). nullopt, after logging why, when it cannot be read.
    [[nodiscard]] std::optional<std::vector<TexelLight>> readLight();
    // The same for those of beginProbes.
    [[nodiscard]] std::optional<std::vector<ProbeLight>> readProbes();

private:
    struct Impl;
    explicit PathTracer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::bake

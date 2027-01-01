// SPDX-License-Identifier: MIT
#pragma once

// Computes the light of a whole level, from its meshes to what the game reads: the compressed pages of its
// lightmaps, its light probes and its reflection probes. All the pieces of this library, one after the other.

#include <filesystem>
#include <memory>
#include <optional>

#include "kay/bake/PathTracer.h"
#include "kay/core/Types.h"
#include "kay/import/LightmapFile.h"

namespace kay
{
class JobSystem;
} // namespace kay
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
class Device;
} // namespace kay::rhi
namespace kay::scene
{
struct Level;
} // namespace kay::scene

namespace kay::bake
{

struct LevelBakerDesc
{
    // The compiled shaders of the engine and of this library: bin/shaders, next to the program.
    std::filesystem::path shaderFolder;
    // For each texel, at least 1. Four times as many halve the noise that the denoiser has to remove: 256
    // leave a few faint spots on narrow surfaces, as door frames, 1024 hardly any.
    // A light probe has kProbeSamples times as many.
    u32 samples = 256;
    PathTracerSettings light;
    // About how long the GPU works at each step. Shorter, it is free more often for the other programs, and
    // for who draws with the same device, and the whole takes longer: with 0.025 s instead of 0.1, a fifth.
    f64 stepSeconds = 0.1;
};

// A probe has no denoiser, only the probes beside it (buildLightProbes). They are a hundred times fewer than
// the texels: with so many samples they take a tenth of the time.
inline constexpr u32 kProbeSamples = 8;

struct LevelBakerProgress
{
    u32 page = 0;            // the one it is working on: pageCount when it is at the probes, or has finished
    bool reflecting = false; // it is at the reflection probes, after the light probes
    u32 pageCount = 0;
    u32 objects = 0; // that get a lightmap
    u32 texels = 0;  // of all the pages, those with a surface
    u32 probes = 0;  // of light, those inside something too
    u32 reflections = 0;
    f32 done =
        0.0f; // from 0 to 1: how much of the rays and of the pictures, which are nearly all of the time
};

// Works a piece at a time, so that a program can show how it goes, and stop:
//
//     while (!baker->isDone())
//         if (!baker->step()) return false;
//     import::BakedLightmaps lightmaps = baker->takeResult();
//
// The light straight from a lamp is there only when the lamp is assets::BakeMode::Baked: that of the others
// is up to the game. Destroyed before the GpuAssets and the Device.
class LevelBaker
{
public:
    // `asset` is what scene::buildLevel has made of `level`, with its meshes and its images, and `firstMesh`
    // the number of its first mesh in `assets`, which has been made for it (render::GpuAssetsDesc::
    // rayGeometry). All of them, and `jobs`, must live as long as the baker, without changes. The device must
    // have ray queries (rhi::Device::rayQueriesSupported). nullopt, after logging why, when the GPU cannot,
    // when the level has nothing to light, or asks for too many probes (scene::probeGrids,
    // scene::reflectionPlaces).
    [[nodiscard]] static std::optional<LevelBaker>
    create(rhi::Device& device, const render::GpuAssets& assets, u32 firstMesh, const scene::Level& level,
           const assets::SceneAsset& asset, const LevelBakerDesc& desc, JobSystem& jobs);
    ~LevelBaker();
    LevelBaker(LevelBaker&& other) noexcept;
    LevelBaker& operator=(LevelBaker&& other) noexcept;
    LevelBaker(const LevelBaker&) = delete;
    LevelBaker& operator=(const LevelBaker&) = delete;

    [[nodiscard]] bool isDone() const;
    // Goes on: LevelBakerDesc::stepSeconds of rays, or a reflection probe or, when a page has all its rays,
    // the seconds that it takes to denoise and compress it. Waits for the GPU: not while commands are
    // recorded. False, after logging why, when it cannot go on. Nothing once it is done.
    [[nodiscard]] bool step();
    [[nodiscard]] LevelBakerProgress progress() const;

    // The pages, the places of the objects and the probes, once it is done: BakedLightmaps::key is up to who
    // knows where the level comes from.
    [[nodiscard]] import::BakedLightmaps takeResult();

private:
    struct Impl;
    explicit LevelBaker(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::bake

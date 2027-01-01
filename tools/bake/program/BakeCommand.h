// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "kay/bake/PathTracer.h"
#include "kay/core/Types.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::bake
{

struct BakeOptions
{
    std::filesystem::path contentFolder; // with what kay-cook has made of it, in assets::kCookedFolder
    std::string level;                   // inside contentFolder: "levels/room.level.json"
    std::filesystem::path shaderFolder;  // as LevelBakerDesc
    u32 samples = 256;                   // as LevelBakerDesc
    PathTracerSettings light;
    // Compute it again, also when nothing has changed.
    bool force = false;
    // Leave the GPU to the other programs more often, as for who works in the editor meanwhile: it takes
    // longer, and the lightmaps are the same.
    bool background = false;
    // Called a few times a second while the rays go on, and when they are over: how much of them is done,
    // from 0 to 1, and about how many seconds are left. What comes after them has no measure. Can be empty.
    std::function<void(f32 done, f64 secondsLeft)> onProgress;
};

struct BakeReport
{
    bool upToDate = false; // the file was there, of the same level with the same settings: nothing was done
    u32 objects = 0;       // these only when something was
    u32 pages = 0;
    u32 texels = 0;
    u32 probes = 0; // of light
    u32 reflections = 0;
};

// Computes the lightmaps and the light probes of a level and writes them beside it
// (import::lightmapFilePath), on a GPU with ray queries; the log says how it goes. The meshes, their layouts
// and the materials are those that kay-cook has made, and the level too: one that has changed since is an
// error. To put the result in the game, run kay-cook again. nullopt, after logging why, when it cannot: the
// file that was there stays.
[[nodiscard]] std::optional<BakeReport> bakeLevel(const BakeOptions& options, JobSystem& jobs);

// A line for the program that has started this one, with what BakeOptions::onProgress gives:
// "progress 0.4250 31.5", and the end of the line. kay-editor reads them (editor::lastBakeProgress).
[[nodiscard]] std::string progressLine(f32 done, f64 secondsLeft);

} // namespace kay::bake

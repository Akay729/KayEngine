// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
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
    std::filesystem::path shaderFolder;  // with path_tracer.spv and bc6h_encoder.spv
    u32 samples = 256;                   // as LevelBakerDesc
    PathTracerSettings light;
    // Compute it again, also when nothing has changed.
    bool force = false;
};

struct BakeReport
{
    bool upToDate = false; // the file was there, of the same level with the same settings: nothing was done
    u32 objects = 0;       // these only when something was
    u32 pages = 0;
    u32 texels = 0;
};

// Computes the lightmaps of a level and writes them beside it (import::lightmapFilePath), on a GPU with ray
// queries; the log says how it goes. The meshes, their layouts and the materials are those that kay-cook has
// made, and the level too: one that has changed since is an error. To put the result in the game, run
// kay-cook again. nullopt, after logging why, when it cannot: the file that was there stays.
[[nodiscard]] std::optional<BakeReport> bakeLevel(const BakeOptions& options, JobSystem& jobs);

} // namespace kay::bake

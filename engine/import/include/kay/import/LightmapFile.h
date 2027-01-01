// SPDX-License-Identifier: MIT
#pragma once

// What kay-bake has computed for a level, lightmaps, light probes and reflection probes, in one file beside
// it: "levels/room.lightmaps" for "levels/room.level.json". kay-cook makes of it the files that the engine
// reads (kay/assets/Lightmaps.h, kay/assets/LightProbes.h, kay/assets/ReflectionProbes.h).
//
// The file is a package (kay/io/Package.h) with a table, in JSON, two KTX2 images for each page, the probes,
// as writeCookedLightProbes and writeCookedReflections write them, and a KTX2 image for each reflection
// probe. It is a source, not something to throw away: computing it again can take hours. So its table has a
// version of its own, and an object whose mesh has changed since can be told from the others.

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kay/assets/LightProbes.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"

namespace kay
{
class JobSystem;
} // namespace kay
namespace kay::assets
{
struct SceneMesh;
} // namespace kay::assets

namespace kay::import
{

inline constexpr std::string_view kLightmapFileSuffix = ".lightmaps";

struct BakedPage
{
    u32 width = 0; // as assets::LightmapPage
    u32 height = 0;
    std::vector<std::byte> light; // KTX2 files (writeKtx2), with what LightmapPage says
    std::vector<std::byte> direction;
};

struct BakedPlace
{
    assets::LightmapPlace place;
    Hash128 layout; // lightmapLayoutHash of its mesh, when the light was computed
};

struct BakedReflection
{
    assets::ReflectionProbe probe; // without its image, whose Guid is up to kay-cook
    std::vector<std::byte> image;  // a KTX2 file, with what ReflectionProbe::image says
};

struct BakedLightmaps
{
    Hash128 key; // of what the light was computed from: the level, its models, the settings
    std::vector<BakedPage> pages;
    std::vector<BakedPlace> places;           // from the lowest node, each with one place
    assets::LightProbes probes;               // empty in a file that was written before there were any
    std::vector<BakedReflection> reflections; // the same
};

// The file of the lightmaps of the level `level`, a path that ends with scene::kLevelFileSuffix.
[[nodiscard]] std::string lightmapFilePath(std::string_view level);

// Of the triangles of `mesh`, without its levels of detail, and of where its LightmapLayout has them: while
// it stays the same, the light computed for the mesh is where the mesh looks for it. It does not depend on
// the order of the vertices and of the triangles, which another version of kay-cook can change.
[[nodiscard]] Hash128 lightmapLayoutHash(const assets::SceneMesh& mesh);

// Writes the file all at once: until it is complete, the one that was there stays. False, after logging why,
// when it cannot.
[[nodiscard]] bool writeLightmapFile(const std::filesystem::path& path, const BakedLightmaps& lightmaps,
                                     JobSystem& jobs);

// nullopt, after logging why, when the file is not there, is damaged, or its images and its table do not
// agree.
[[nodiscard]] std::optional<BakedLightmaps> readLightmapFile(const std::filesystem::path& path);
// BakedLightmaps::key alone, without reading the images.
[[nodiscard]] std::optional<Hash128> readLightmapFileKey(const std::filesystem::path& path);

} // namespace kay::import

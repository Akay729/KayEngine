// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>

#include "kay/core/Types.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::cook
{

struct CookOptions
{
    std::filesystem::path contentFolder; // the sources
    std::filesystem::path cookedFolder;  // what is made of them: created when it is not there
    // Where to put a package (kay/io/Package.h) with the index and all the cooked files, under the folder
    // assets::kCookedFolder as they are in the content folder, and with the data files, where they are there.
    // Empty: none is made. It is made again when what it holds has changed.
    std::filesystem::path package;
    // Make everything again, also what is up to date.
    bool force = false;
};

struct CookReport
{
    // Sources.
    u32 cooked = 0;
    u32 upToDate = 0;
    u32 skipped = 0; // levels whose models are not there: see cookContent
    u32 failed = 0;  // what was made of them the time before, if anything, is still there; data files too
    // Cooked files.
    u32 filesWritten = 0;
    u32 filesReused = 0; // of a source that changed, those that stayed the same
    u32 filesRemoved = 0;
    u64 totalBytes = 0; // of all the files that the index lists
    bool packageWritten = false;
};

// Turns the sources of a content folder into the files that the engine reads (kay/assets/CookedAssets.h), and
// lists them in index.json (kay/assets/CookedIndex.h):
// - every .gltf and .glb is a scene, with a file for each of its images and two for each of its meshes, what
//   is drawn and its shapes for the collisions (import::buildCollision), but for the files of lights
//   (import::kLightsFileSuffix);
// - every .png, .jpg and .jpeg that no scene uses is an image;
// - every .level.json (scene::kLevelFileSuffix) is a level, whose meshes must be in its models. One whose
//   models are not in the folder is left out with a warning, and is not a failure: the large files that are
//   downloaded apart may not be there yet. The lightmaps that kay-bake has written beside it
//   (import::kLightmapFileSuffix) go with it, but for those of the objects whose mesh has changed since.
// Every .json, and every sound (.wav, .ogg), is a data file, which the engine reads as it is: it goes into
// the package, without a .meta file or a place in the index. One that is not valid JSON, not a sound that the
// engine can play from its start to its end (audio::checkSound), or not a file of sound events
// (audio::kSoundBankSuffix) whose sounds are there and can stay in memory, is logged and counted as failed,
// and left out.
//
// Folders and files whose name starts with a dot are left alone. Each source gets a .meta file beside it
// (AssetMeta.h).
//
// Only what has changed is made again. A source is up to date while its bytes, those of the files it is made
// of, its settings and the version of the cooker are the same; of one that changed, the meshes and the images
// that are still the same keep their files. The files that no source needs any more are removed.
//
// It needs a physics::PhysicsLibrary. The work is split between the threads of `jobs`. Two cooks of the same
// folder wait for each other. nullopt, after logging why, when one of the folders cannot be used or the
// package cannot be written; a source that cannot be cooked is logged and counted.
[[nodiscard]] std::optional<CookReport> cookContent(const CookOptions& options, JobSystem& jobs);

} // namespace kay::cook

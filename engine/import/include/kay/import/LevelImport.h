// SPDX-License-Identifier: MIT
#pragma once

#include <span>

#include "kay/assets/SceneAsset.h"
#include "kay/math/Pose.h"
#include "kay/scene/Level.h"

namespace kay::import
{

// A level (kay/scene/Level.h) that places what the glTF file `asset` places, which becomes its only model:
// its nodes, with their meshes, their lights and their masses, and its cells. From then on the level says
// what is where, and the glTF file only what the meshes look like. The ids of the nodes are their numbers,
// from 1.
//
// The nodes that only gave the shape of a cell, of a portal or of a collision (loadGltf) are left out, but
// for those that have others under them. `poses` are the transforms of the nodes as the file writes them
// (GltfFile::poses), in any order: a node with the matrix of one of them gets its numbers, and is placed as
// it was to the last bit. The numbers of the others come from their matrices (math::poseFromMatrix), which
// can change the last digits.
[[nodiscard]] scene::Level levelFromScene(const assets::SceneAsset& asset, std::span<const math::Pose> poses,
                                          const scene::LevelModel& model);

// Puts the lights of `lights`, a file of lights alone (LightsFile.h), in the place of those of `level`, each
// on a node of its own. The nodes that had nothing but a light go away.
void replaceLights(scene::Level& level, const assets::SceneAsset& lights, std::span<const math::Pose> poses);

} // namespace kay::import

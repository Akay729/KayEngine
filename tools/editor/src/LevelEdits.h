// SPDX-License-Identifier: MIT
#pragma once

// What one does to the nodes of a level, besides giving their fields other values: a level that had no
// problem (scene::findProblem) has none afterwards.

#include <span>
#include <vector>

#include "NodeMove.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

// Puts nodes elsewhere. Those that the level does not have are left out, here and below.
void setPoses(scene::Level& level, std::span<const NodePose> poses);

// Adds a node, whose parent is there already, and returns the id that it gets.
u32 addNode(scene::Level& level, scene::LevelNode node);

// A light of that type that one sees when it is added to a room.
[[nodiscard]] assets::Light makeLight(assets::LightType type);

// Takes nodes away, with all that is below them.
void removeNodes(scene::Level& level, std::span<const u32> nodes);

// Adds a copy of each of `nodes`, none of which is below another (Selection::roots), with all that is below
// it, beside it: the same parent, the same place. Returns the ids of the copies, in the same order.
std::vector<u32> duplicateNodes(scene::Level& level, std::span<const u32> nodes);

// Makes `nodes`, none of which is below another, go with `parent`, or with nothing for 0. They stay where
// they are in the world, but for what a pose cannot hold (math::poseFromMatrix). False, and nothing changes,
// when `parent` is one of them or below one.
[[nodiscard]] bool setParent(scene::Level& level, std::span<const u32> nodes, u32 parent);

// Adds a model, unless the level has it.
void addModel(scene::Level& level, const scene::LevelModel& model);

} // namespace kay::editor

// SPDX-License-Identifier: MIT
#pragma once

// The level: what is where, in a file of our own. A glTF file is where meshes, materials and images come
// from, its "models"; a level places them, with the lights, the rooms and the settings that go with the
// place. People and the editor write it in JSON (content/levels/<name>.level.json), and kay-cook makes of it
// the binary file that the game reads.

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/CVar.h"
#include "kay/core/Guid.h"
#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::scene
{

// How the name of the source of a level ends: kay-cook knows it by this.
inline constexpr std::string_view kLevelFileSuffix = ".level.json";

// A glTF file whose meshes the level places.
struct LevelModel
{
    Guid guid;        // of its .meta: what counts
    std::string path; // inside the content folder, "scenes/room.glb": for people, and to read the source

    [[nodiscard]] bool operator==(const LevelModel& other) const = default;
};

// Something in a place: a mesh, a light, or only a place for others.
// A reflection probe put by hand on a node: a picture of everything around it, which the shiny surfaces
// inside a box reflect (reflectionPlaces). For a corner that the one of its cell shows badly, or a level
// without cells.
struct LevelReflection
{
    // 0: as the others of the level (LevelReflections::side).
    static constexpr std::array<u32, 5> kSides = {0, 128, 256, 512, 1024};

    // Of the box, in the axes of the node, which stands at its center: as large as the room, because the
    // picture is taken to show its sides. The scale of the node counts too.
    math::Vec3 size{4.0f, 3.0f, 4.0f};
    math::Vec3 offset{0.0f}; // from the node to where the picture is drawn from: inside the box
    f32 fade = 0.5f;         // meters outside the box over which it goes away
    u32 side = 0;            // of the six images that make the picture, in texels

    [[nodiscard]] bool operator==(const LevelReflection& other) const = default;
};

struct LevelNode
{
    // From 1, and of no other node of the level: it stays the same when nodes are added, moved or removed.
    u32 id = 0;
    // The id of the node it goes with, which comes before it in the level; 0: none.
    u32 parent = 0;
    std::string name; // for people and for the game: several nodes can have the same one
    // Relative to the parent: scaled, then turned, then moved (math::Pose).
    math::Vec3 position{0.0f};
    math::Quat rotation = glm::identity<math::Quat>();
    math::Vec3 scale{1.0f};
    Guid mesh; // of a model (assets::cookedMeshGuids); all zeros: none
    // It shines along -Z. Its name is not used: it is that of the node.
    std::optional<assets::Light> light;
    // Kilograms of what the physics can move; 0 for what never moves (assets::Node::mass).
    f32 mass = 0.0f;
    // The texels of its lightmap, compared with those of the level (LevelLightmaps::texelsPerMeter): 0.5 for
    // half as many per meter, 0 for no lightmap. What moves has none (lightmapNodes).
    f32 lightmapDensity = 1.0f;
    // Whether the light that its surfaces emit goes into the lightmaps. Not for the panel of a lamp, whose
    // light is already that of the lamp: it would be there twice.
    bool bakeEmission = true;
    std::optional<LevelReflection> reflection;
    // Who plays starts here, standing on this point, and looks along -Z. The first one counts.
    bool start = false;

    [[nodiscard]] math::Pose pose() const { return {position, rotation, scale}; }
    void setPose(const math::Pose& pose);
    [[nodiscard]] bool operator==(const LevelNode& other) const = default;
};

// A room or a corridor (assets::Cell).
struct LevelCell
{
    std::string name; // without dots; no other cell has it
    math::Vec3 min{0.0f};
    math::Vec3 max{0.0f};
    // Only for a cell that is not the box itself: the planes around it, the normal, which points inside, then
    // the offset.
    std::vector<math::Vec4> planes;
    // Meters from one light probe to the next, where the light changes more than elsewhere; 0: as in the rest
    // of the level (LevelProbes::spacing).
    f32 probeSpacing = 0.0f;

    [[nodiscard]] bool operator==(const LevelCell& other) const = default;
};

// An opening between two cells (assets::Portal).
struct LevelPortal
{
    std::string name;
    std::string from; // the names of the cells
    std::string to;
    std::vector<math::Vec3> corners; // in order around it

    [[nodiscard]] bool operator==(const LevelPortal& other) const = default;
};

// A variable of the engine (CVarRegistry) that this level wants to be different: "r.exposure.ev100", "4.5".
struct LevelSetting
{
    std::string name;
    std::string value; // as one types it in the console

    [[nodiscard]] bool operator==(const LevelSetting& other) const = default;
};

// The lightmaps of the level: the textures with the light that is computed ahead, for what never moves.
struct LevelLightmaps
{
    static constexpr std::array<u32, 2> kPageSides = {1024, 2048};
    static_assert(kPageSides.back() == assets::kMaxLightmapSide);
    static constexpr f32 kMinTexelsPerMeter = 1.0f;
    static constexpr f32 kMaxTexelsPerMeter = 200.0f;

    f32 texelsPerMeter = 20.0f;
    u32 pageSide = 2048; // of each texture, in texels, at most: one of kPageSides

    [[nodiscard]] bool operator==(const LevelLightmaps& other) const = default;
};

// The light probes of the level: the same light in many points of its space, for what moves (probeGrids).
struct LevelProbes
{
    static constexpr f32 kMinSpacing = 0.1f;
    static constexpr f32 kMaxSpacing = 10.0f;

    f32 spacing = 0.5f; // meters from one to the next

    [[nodiscard]] bool operator==(const LevelProbes& other) const = default;
};

// The reflection probes of the level: pictures of what is around, for the surfaces that are shiny
// (reflectionPlaces).
struct LevelReflections
{
    // One for each cell, as large as it is, or one for the whole level when it has none. Without, only those
    // of the nodes (LevelNode::reflection).
    bool perCell = true;
    u32 side = 512; // of the six images of each, in texels: one of assets::kReflectionSides

    [[nodiscard]] bool operator==(const LevelReflections& other) const = default;
};

struct Level
{
    LevelLightmaps lightmaps;
    LevelProbes probes;
    LevelReflections reflections;
    std::vector<LevelModel> models;
    std::vector<LevelNode> nodes; // the parents before their children
    std::vector<LevelCell> cells;
    std::vector<LevelPortal> portals;
    std::vector<LevelSetting> settings;

    [[nodiscard]] bool operator==(const Level& other) const = default;
};

KAY_DESCRIBED(LevelModel);
KAY_DESCRIBED(LevelReflection);
KAY_DESCRIBED(LevelNode);
KAY_DESCRIBED(LevelCell);
KAY_DESCRIBED(LevelPortal);
KAY_DESCRIBED(LevelSetting);
KAY_DESCRIBED(LevelLightmaps);
KAY_DESCRIBED(LevelProbes);
KAY_DESCRIBED(LevelReflections);
KAY_DESCRIBED(Level);

// Why `level` cannot be used: an id that is there twice, a parent that comes after its child, a portal to a
// cell that is not there... Empty when nothing is wrong. Whether the meshes are in the models is up to
// buildLevel. The readers below have called it.
[[nodiscard]] std::string findProblem(const Level& level);

// The source of a level: the text of a .level.json, which `name` tells in the log. nullopt, after logging
// why, when it is not one or findProblem finds something.
[[nodiscard]] std::optional<Level> levelFromText(std::string_view text, std::string_view name);
// The same level always gives the same text, and the text of a level that was read is the one it was read
// from, if this function had written it. nullopt, after logging why, for a level with a problem.
[[nodiscard]] std::optional<std::string> levelToText(const Level& level);

// What kay-cook has made of a level (CookedKind::Level): reads the file, or opens the level `guid` in
// `folder`, such as "content:/.cooked". nullopt, after logging why, when it cannot be read.
[[nodiscard]] std::optional<Level> readCookedLevel(std::span<const std::byte> file, std::string_view name);
[[nodiscard]] std::optional<Level> openCookedLevel(const io::FileSystem& files, std::string_view folder,
                                                   const Guid& guid);

// The level as the engine draws it: the meshes, the materials and the images of `models`, one for each of
// level.models and in their order, one model after the other, with a node for each of level.nodes, in their
// order, and the cells. The nodes and the cells of the models themselves do not count. nullopt, after logging
// why with `name`, when a node has a mesh that no model has.
//
// Who loads the meshes gets them with the materials of the whole (CookedScene::firstMaterials). Models that
// have theirs already, because they come from their sources, get them here.
[[nodiscard]] std::optional<assets::CookedScene>
buildLevel(const Level& level, std::vector<assets::CookedScene> models, std::string_view name);
// The same with the models that kay-cook has made, in `folder`.
[[nodiscard]] std::optional<assets::CookedScene> openLevelParts(const io::FileSystem& files,
                                                                std::string_view folder, const Level& level,
                                                                std::string_view name);

// Gives the variables that the level names the values that it wants, and returns how many have changed. Call
// it after the choices of the user and those of the command line: a variable that is not at its default any
// more keeps what it has. One that is not there, that is up to the user alone (CVarFlags::Saved) or that
// refuses the value is a warning.
u32 applySettings(const Level& level, CVarRegistry& variables);

// The place in level.nodes of the node `id`; nullopt when there is none.
[[nodiscard]] std::optional<usize> findNode(const Level& level, u32 id);
// An id that no node has: one more than the largest.
[[nodiscard]] u32 unusedId(const Level& level);

} // namespace kay::scene

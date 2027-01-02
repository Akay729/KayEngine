// SPDX-License-Identifier: MIT
#pragma once

// How the sandbox sets up what --scene names: the asset and its lights, how large it is, and where the camera
// starts. Compiled into the tests too (tests/sandbox/).

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/Ktx2.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/import/LightsFile.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Level.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::sandbox
{

// The file that --scene names: `argument` itself when that file exists (an absolute path, or one relative to
// the working folder), otherwise `argument` inside `scenesFolder` (bin/content/scenes/).
[[nodiscard]] std::filesystem::path resolveScenePath(std::string_view argument,
                                                     const std::filesystem::path& scenesFolder);

// The world-space box around the meshes of `asset` as its nodes place them: for each node with a mesh, the
// box of the mesh (assets::SceneMesh::bounds) carried by the node's world transform. Empty when no node has a
// mesh with a box.
[[nodiscard]] math::Aabb sceneBounds(const assets::SceneAsset& asset);

// True when a material of `asset` says how bright it is, with KHR_materials_emissive_strength: then its light
// is in cd/m², as glTF wants. In the files that never do, an emissive color of 1 is the white of the screen.
[[nodiscard]] bool givesLuminances(const assets::SceneAsset& asset);

// Where the camera starts, the point it looks at, and its vertical field of view (radians).
struct StartingView
{
    math::Vec3 position{0.0f};
    math::Vec3 target{0.0f, 0.0f, -1.0f};
    f32 verticalFov = scene::Camera{}.verticalFov;
};

// Smallest width, depth and height, in meters, of a scene the camera starts inside: a room one can stand in.
inline constexpr f32 kMinWalkableSize = 2.0f;

// The view of a scene the camera starts with. Inside a room (bounds at least kMinWalkableSize on every
// side), the camera stands at the center of the box, which for a room is about at eye height, and looks along
// its longer horizontal side, towards -Z or -X. Around a smaller object it stands outside, in front, to the
// right and above, far enough for the whole box to fit in `verticalFov` (radians), and looks at its center.
// An empty box gives the view from the origin along -Z.
[[nodiscard]] StartingView startingView(const math::Aabb& bounds, f32 verticalFov);

// The height of the eyes of who stands on the floor, in meters.
inline constexpr f32 kEyeHeight = 1.7f;

// The view of a level with cells: from the middle of its first cell, with the eyes at kEyeHeight from its
// floor, or at half its height in a lower one, towards the first portal of the cell; along -Z when it has
// none.
[[nodiscard]] StartingView levelView(const assets::SceneAsset& asset, f32 verticalFov);

// The view of the box from straight in front, towards -Z, with a little more than its height in `verticalFov`
// (radians): the smaller the angle, the farther the camera and the less the perspective stretches the
// corners.
[[nodiscard]] StartingView frontView(const math::Aabb& bounds, f32 verticalFov);

// What kay-cook made of the content, in SceneFolders::cooked.
inline constexpr std::string_view kCookedPath = "content:/.cooked";

// The cooked files of what the sandbox shows, to load it a piece at a time (SceneLoader) and to load again
// what changes (ContentReloader).
struct CookedContent
{
    // The file of the scene; nullopt when there is none, as for a level, and for the cube, of which only the
    // image is cooked.
    std::optional<Guid> scene;
    // The level, whose models are the files.
    std::optional<scene::Level> level;
    // Of the level, when it is one of the content: its lightmaps go by it. nullopt for one with a path of its
    // own.
    std::optional<Guid> levelGuid;
    // As openCookedParts gives it: the meshes and the images have only their names, and the boxes.
    assets::CookedScene parts;
};

// The cooked scenes that `content` is made of: its own, or the models of its level.
[[nodiscard]] std::vector<Guid> cookedScenes(const CookedContent& content);
// Reads them again from `folder`, all but the meshes and the images. nullopt, after logging why, when one
// cannot be read.
[[nodiscard]] std::optional<assets::CookedScene>
openCookedParts(const io::FileSystem& files, std::string_view folder, const CookedContent& content);

// What the sandbox shows, in CPU memory, before the GPU and the scene have their copies.
struct SceneSetup
{
    // Without lights: they are in `lights`, each to be placed by a node of its own (addLight). Those of a
    // level stay on its nodes, and go where they go.
    assets::SceneAsset asset;
    std::vector<import::PlacedLight> lights;
    // With --level: asset.nodes are its nodes, in the same order.
    std::optional<scene::Level> level;
    std::string name; // "cube", "spheres", "physics" or the name of the file
    StartingView start;
    bool fromFile = false;               // a glTF file or a level, not a scene that the program makes
    std::optional<CookedContent> cooked; // nullopt when it comes from the sources, or there are no files
    // With SceneFolders::stream, for a scene that has been cooked: `asset` has only the names of the meshes
    // and of the images, and the boxes, and a SceneLoader brings the rest from `cooked`.
    bool toLoad = false;
    // The files the lights are saved into (SceneLights.h), those of the level itself for a level; empty when
    // there is no scene file to go with.
    std::vector<std::filesystem::path> lightsSavePaths;
};

// The same for two sandboxes that have set up the same scene: its name, and its nodes, where they are and
// what the physics can move. Who shares a session must agree on them, for the nodes are known by their
// number. The source of a glTF is not the same scene as its cooked file, to which its .meta adds the objects
// that move.
[[nodiscard]] u64 sceneHash(const SceneSetup& setup);

// The name that --scene gives to the sphere grid (assets::makeSphereGrid).
inline constexpr std::string_view kSphereGridName = "spheres";

// True when `argument` of --scene names a glTF file, not the cube (empty), the spheres or the scene of the
// physics (PhysicsScene.h): what SceneSetup::fromFile says once the scene is there.
[[nodiscard]] bool namesSceneFile(std::string_view argument);

// The most objects that the copies of setUpScene may add up to: 20000 cubes, or 408 grids of 49 spheres.
inline constexpr u32 kMaxCopiedNodes = 20000;

// Where setUpScene finds its files.
struct SceneFolders
{
    std::filesystem::path content; // bin/content/
    std::filesystem::path source;  // the content/ folder of the repository, for lightsSavePaths
    // With `content`, or the package made of it, mounted as "content": what kay-cook made is read from
    // "content:/.cooked", where it is there. nullptr: the sources are read.
    const io::FileSystem* cooked = nullptr;
    // A cooked scene is read without its meshes and its images (SceneSetup::toLoad).
    bool stream = false;
};

// Sets up what --scene names in `argument`:
// - nothing (an empty argument): the cube, with textures/checker.png of the content;
// - kSphereGridName: the grid, seen from the front through a long lens;
// - kPhysicsSceneName: what does not move of the scene of the physics (makePhysicsScene);
// - anything else: a glTF file, where resolveScenePath finds it in scenes/ of the content. One of the content
//   is read as it was cooked, one with a path of its own is always converted from the source. When there is a
//   lights file beside it (lightsPath), its lights replace those of the scene.
// nullopt, after logging why, when a file cannot be loaded, the lights file included. With `jobs` the files
// of a scene are decoded in parallel. With `copies` more than 1, the cube or the spheres are there that many
// times (at most kMaxCopiedNodes objects), side by side in rows and columns with the same meshes and
// materials, seen from the front: many draws, to measure what recording them costs. The others have no
// copies: nullopt. The levels of the images larger than `maxImageSize` pixels are left out
// (render::RenderSettings::textureMaxSize).
[[nodiscard]] std::optional<SceneSetup> setUpScene(std::string_view argument, const SceneFolders& folders,
                                                   JobSystem* jobs = nullptr, u32 copies = 1,
                                                   u32 maxImageSize = assets::kAnyImageSize);

// The file that --level names: `argument` itself when that file exists, otherwise the level of that name in
// `levelsFolder` (bin/content/levels/), with or without scene::kLevelFileSuffix.
[[nodiscard]] std::filesystem::path resolveLevelPath(std::string_view argument,
                                                     const std::filesystem::path& levelsFolder);

// Sets up the level that --level names in `argument` (resolveLevelPath), with the models it names in the
// content. A level of the content is read as it was cooked, one with a path of its own from its source, and
// its models are cooked ones all the same; without SceneFolders::cooked everything is read from the sources,
// where the corrections of the .meta files to the materials are not. The camera starts where the level says
// that who plays does, or else as for a scene. nullopt, after logging why, when something cannot be read.
[[nodiscard]] std::optional<SceneSetup> setUpLevel(std::string_view argument, const SceneFolders& folders,
                                                   JobSystem* jobs = nullptr,
                                                   u32 maxImageSize = assets::kAnyImageSize);

} // namespace kay::sandbox

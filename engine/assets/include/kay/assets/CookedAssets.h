// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/assets/Image.h"
#include "kay/assets/Ktx2.h"
#include "kay/assets/LightProbes.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::io
{
class AsyncReader;
class FileSystem;
} // namespace kay::io

namespace kay::assets
{

// The readers of the files that kay-cook makes. Each one takes a whole file in memory and checks everything
// that the engine relies on (indices inside their lists, sizes, counts) before giving it out: the files come
// from the disk. nullopt, after logging why with `name`, for a file that is damaged, of another version or of
// another kind.

// A mesh. Its name is in the scene that uses it.
[[nodiscard]] std::optional<SceneMesh> readCookedMesh(std::span<const std::byte> file, std::string_view name);

// The shapes of a mesh for the collisions (cookedCollisionGuid), as kay::physics saves them: only that module
// knows what the bytes are, and `format` tells it whether it can still read them.
struct CookedCollision
{
    u32 format = 0;
    std::vector<std::byte> surface; // empty for a mesh that has none
    std::vector<std::byte> solid;
};
[[nodiscard]] std::optional<CookedCollision> readCookedCollision(std::span<const std::byte> file,
                                                                 std::string_view name);

// A scene, whose meshes and images are files of their own.
struct CookedScene
{
    // Complete but for its meshes, which have only their names and their bounds, and its images, which have
    // only their names.
    SceneAsset asset;
    std::vector<Guid> meshes; // one for each of asset.meshes
    std::vector<Guid> images; // one for each of asset.images
    // One for each mesh, where the meshes come from more than one file (scene::buildLevel): the place in
    // asset.materials of the first material of its file, to add to those that its parts name. Empty: 0 for
    // all.
    std::vector<u32> firstMaterials;
};

// The Guids of the meshes of a scene, the source whose Guid is `scene`: they follow the names, so that a mesh
// that is added does not change those of the others. Two with the same name have a number after it.
[[nodiscard]] std::vector<Guid> cookedMeshGuids(const Guid& scene, std::span<const SceneMesh> meshes);

[[nodiscard]] std::optional<CookedScene> readCookedScene(std::span<const std::byte> file,
                                                         std::string_view name);

// Reads the file of the scene `guid` in `folder`, such as "content:/.cooked", without its meshes and its
// images: enough to place its nodes, its lights and the camera. nullopt, after logging why, when it cannot be
// read.
[[nodiscard]] std::optional<CookedScene> openCookedScene(const io::FileSystem& files, std::string_view folder,
                                                         const Guid& guid);

// Who receives what streamCookedScene reads. Each function is called once for each mesh or image, by
// AsyncReader::update or waitForAll, with its index in CookedScene::asset; nullptr when its file cannot be
// read: the log says why.
struct CookedSceneReceiver
{
    std::function<void(u32 index, std::shared_ptr<const SceneMesh> mesh)> mesh;
    // Empty: the images are not read, for who streams them (streamCookedImageStart).
    std::function<void(u32 index, std::shared_ptr<const SceneImage> image)> image;
};

// Asks `reader` for the meshes and the images of `scene`, which openCookedScene has read from `folder`, and
// returns at once: the meshes first, then the images, each decoded on the job system. `maxImageSize` as for
// loadCookedScene. They arrive as loadCookedScene would give them.
void streamCookedScene(io::AsyncReader& reader, std::string_view folder, const CookedScene& scene,
                       CookedSceneReceiver receiver, u32 maxImageSize = kAnyImageSize);

// Asks `reader` for the light probes of the level whose Guid is `level`, in `folder`, and returns at once.
// `receive` gets them on the main thread, by AsyncReader::update or waitForAll: nullptr when they cannot be
// read, and the log has why. Nothing is called, and false comes back, for a level that has none.
bool streamCookedLightProbes(io::AsyncReader& reader, const io::FileSystem& files, std::string_view folder,
                             const Guid& level,
                             std::function<void(std::shared_ptr<const LightProbes>)> receive);

// Asks `reader` for one image, called `name` in its scene, and returns at once. `receive` gets it as
// CookedSceneReceiver::image does.
void streamCookedImage(io::AsyncReader& reader, std::string_view folder, const Guid& guid,
                       const std::string& name,
                       std::function<void(std::shared_ptr<const SceneImage>)> receive,
                       u32 maxImageSize = kAnyImageSize);

// Reads the scene `guid` with its meshes and its images from `folder`, such as "content:/.cooked": the same
// SceneAsset that kay::import::loadGltf gives for the source, but for what the cooker improved, the order of
// the triangles, the levels of detail and the compressed images among it. The levels of the images larger
// than `maxImageSize` pixels on either side are left out (readKtx2). With `jobs` the files are read and
// decoded on its threads; without, one after the other. nullopt, after logging why, when one of the files
// cannot be read.
[[nodiscard]] std::optional<SceneAsset> loadCookedScene(const io::FileSystem& files, std::string_view folder,
                                                        const Guid& guid, JobSystem* jobs = nullptr,
                                                        u32 maxImageSize = kAnyImageSize);

// The same for a scene that has been opened already, which `name` tells in the log.
[[nodiscard]] std::optional<SceneAsset> loadCookedParts(const io::FileSystem& files, std::string_view folder,
                                                        CookedScene scene, std::string_view name,
                                                        JobSystem* jobs = nullptr,
                                                        u32 maxImageSize = kAnyImageSize);

// The largest side of a level that CookedImageStart brings.
inline constexpr u32 kImageStartSide = 128;

// The small levels of an image, and what its file has.
struct CookedImageStart
{
    Ktx2Layout layout;
    u32 level = 0; // of the file: the largest that `image` has
    SceneImage image;
};

// Asks `reader` for the small levels alone of the image `guid` of `folder`, which are at the start of its
// file: those with no side longer than kImageStartSide, or fewer when they take more than usual. `receive` as
// for streamCookedImage.
void streamCookedImageStart(io::AsyncReader& reader, std::string_view folder, const Guid& guid,
                            const std::string& name,
                            std::function<void(std::shared_ptr<const CookedImageStart>)> receive);
// Then for the levels from `level` on, without reading the larger ones. nullptr also when the file is not the
// one of `layout` any more.
void streamCookedImageLevels(io::AsyncReader& reader, std::string_view folder, const Guid& guid,
                             const std::string& name, const Ktx2Layout& layout, u32 level,
                             std::function<void(std::shared_ptr<const SceneImage>)> receive);

// Reads the image `guid` from `folder`; `maxImageSize` as for loadCookedScene.
[[nodiscard]] std::optional<Image> loadCookedImage(const io::FileSystem& files, std::string_view folder,
                                                   const Guid& guid, u32 maxImageSize = kAnyImageSize);

} // namespace kay::assets

// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/TextureBuilder.h"
#include "kay/math/Pose.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::import
{

// Loads a glTF 2.0 file: a .gltf whose buffers and images are separate files, or a .glb. It reads the
// default scene (or the first, when the file names none) with its nodes, and every mesh, material and light
// of the file:
// - meshes keep their triangles; other primitives (points, lines, strips) are skipped with a warning.
//   Missing normals become flat normals; missing tangents stay zero, with a warning when a normal map
//   needs them; missing uvs are zero. The bounds are computed from the vertices, not read from the file;
// - images are PNG or JPEG files, or PNG and JPEG data inside a .glb, decoded with mipmaps. One that cannot
//   be loaded is logged as an error and leaves empty the texture slots that use it;
// - a material with alpha mode BLEND whose alpha is 1 everywhere, in its factor and in its image, is opaque;
// - a node called "cell.<name>" is a cell of the level (assets::Cell) and one called "portal.<cell>.<cell>",
//   or "portal.<cell>.<cell>.<anything>", an opening between two of them (assets::Portal). Their meshes, a
//   convex volume and a flat, convex polygon, give the shape and are not drawn: those that nothing else uses
//   are left out;
// - a node called "<name>.collision" gives the shape for the collisions (assets::SceneMesh::collision) of the
//   mesh of the node "<name>", or of the mesh "<name>" as the first node that uses it places it. It goes over
//   the object, where it should be, and it is not drawn;
// - the extensions read are KHR_lights_punctual, KHR_materials_emissive_strength and KHR_mesh_quantization.
//   Others are ignored when the file only uses them, as glTF allows (KHR_texture_transform with a
//   warning).
// Returns nullopt, after logging why, when the file or one of its buffers cannot be read, the file is not
// valid glTF 2.0, it requires an extension that is not read, such as Draco or meshopt compression, or a
// cell, a portal or a shape for the collisions makes no sense, for example because a portal names a cell that
// is not there.
// With `jobs` the images are decoded on the threads of the job system, one job each, which is where the time
// of a scene goes; without, one after the other. The result is the same; the call returns when everything is
// loaded.
[[nodiscard]] std::optional<assets::SceneAsset> loadGltf(const std::filesystem::path& path,
                                                         kay::JobSystem* jobs = nullptr);

// An image as its file has it: PNG or JPEG.
struct EncodedImage
{
    std::string name; // like assets::SceneImage::name
    // What all the materials that use it read in it, and the largest alpha cutoff among those that cut its
    // surface (TextureOptions::alphaCutoff).
    TextureUse use = TextureUse::Color;
    f32 alphaCutoff = 0.0f;
    std::vector<std::byte> bytes; // decodeImage reads them
};

// A glTF file whose images are not decoded.
struct GltfFile
{
    assets::SceneAsset asset;         // as loadGltf gives it, but its images have only their names
    std::vector<EncodedImage> images; // one for each of asset.images
    // One for each of asset.nodes: its local transform as the file writes it, in three parts.
    // poses[i].matrix() is the same as asset.nodes[i].localTransform to the last bit, but for a node that the
    // file gives a matrix, whose parts are found from it.
    std::vector<math::Pose> poses;
    // False when an image could not be read: it is logged, and the texture slots that use it are empty.
    bool complete = true;
    // The other files that the .gltf is made of, its buffers and its images, relative to its folder.
    std::vector<std::filesystem::path> dependencies;
};

// Reads a glTF file as loadGltf does, without the longest part of the work, the decoding of its images: for
// the cooker, which decodes only those that have changed. nullopt, after logging why, in the same cases as
// loadGltf.
[[nodiscard]] std::optional<GltfFile> readGltf(const std::filesystem::path& path);

} // namespace kay::import

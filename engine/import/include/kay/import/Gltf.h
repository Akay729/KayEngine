// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>

#include "kay/assets/SceneAsset.h"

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
// - the extensions read are KHR_lights_punctual, KHR_materials_emissive_strength and KHR_mesh_quantization.
//   Others are ignored when the file only uses them, as glTF allows (KHR_texture_transform with a
//   warning).
// Returns nullopt, after logging why, when the file or one of its buffers cannot be read, the file is not
// valid glTF 2.0, or it requires an extension that is not read, such as Draco or meshopt compression.
// With `jobs` the images are decoded on the threads of the job system, one job each, which is where the time
// of a scene goes; without, one after the other. The result is the same; the call returns when everything is
// loaded.
[[nodiscard]] std::optional<assets::SceneAsset> loadGltf(const std::filesystem::path& path,
                                                         kay::JobSystem* jobs = nullptr);

} // namespace kay::import

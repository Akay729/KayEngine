// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "kay/assets/Image.h"
#include "kay/assets/Mesh.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::assets
{

// "None", for the indices that link the parts of a SceneAsset to each other.
inline constexpr u32 kNoIndex = 0xFFFF'FFFFu;

// A range of a SceneMesh's indices drawn with one material: one primitive of the glTF mesh.
struct MeshPart
{
    u32 firstIndex = 0;
    u32 indexCount = 0;      // a multiple of 3: triangles
    u32 material = kNoIndex; // into SceneAsset::materials; kNoIndex: glTF's default material
    // Around the vertices the indices use, in the mesh's space (computeBounds). Empty when nobody has
    // computed it: the part is then drawn even when the camera cannot see it.
    math::Aabb bounds;
};

// A mesh: the vertices and indices of all its parts, one part after the other. The indices point straight
// into `vertices`, without a base vertex per part. Front faces are counter-clockwise, as in glTF, unless the
// node that places the mesh mirrors it: a world transform with a negative determinant makes them clockwise.
struct SceneMesh
{
    std::string name;
    std::vector<MeshVertex> vertices;
    std::vector<u32> indices; // three per triangle
    std::vector<MeshPart> parts;
    math::Aabb bounds; // around those of the parts
};

// Fills the bounds of the parts of `mesh`, and its own, from the positions of the vertices. loadGltf has done
// it already: it is for the meshes a program makes, and for those whose vertices it changes.
void computeBounds(SceneMesh& mesh);

enum class AlphaMode : u8
{
    Opaque, // alpha is ignored
    Mask,   // fragments whose alpha is below Material::alphaCutoff are discarded
    Blend,  // blended over what is behind
};

// A PBR metallic-roughness material, as glTF defines it. Each factor multiplies its texture; a texture is
// kNoIndex when the material has none, and then the factor alone applies. Textures index SceneAsset::images
// and are read with the mesh's uv (TEXCOORD_0), linear filtering and repeat addressing.
struct Material
{
    std::string name;
    std::array<f32, 4> baseColorFactor = {1.0f, 1.0f, 1.0f, 1.0f}; // linear RGBA
    u32 baseColorTexture = kNoIndex;                               // sRGB: color, and alpha
    f32 metallicFactor = 1.0f;
    f32 roughnessFactor = 1.0f;
    u32 metallicRoughnessTexture = kNoIndex; // linear: roughness in green, metallic in blue
    u32 normalTexture = kNoIndex;            // linear: tangent space; needs the mesh's tangents
    f32 normalScale = 1.0f;                  // scales the x and y of the normal map
    u32 occlusionTexture = kNoIndex;         // linear: ambient occlusion in red
    f32 occlusionStrength = 1.0f;
    std::array<f32, 3> emissiveFactor = {0.0f, 0.0f, 0.0f}; // linear RGB
    f32 emissiveStrength = 1.0f;                            // multiplies emissiveFactor
    u32 emissiveTexture = kNoIndex;                         // sRGB
    AlphaMode alphaMode = AlphaMode::Opaque;
    f32 alphaCutoff = 0.5f; // for AlphaMode::Mask
    bool doubleSided = false;
};

// An image of the scene, decoded with its mipmaps (loadImage) in the color space its use asks for: sRGB for
// base color and emissive textures, linear for the others. An image of the file that is used both ways is
// here twice, once for each color space.
struct SceneImage
{
    std::string name; // the glTF image's name, or else its file name: for logs and debug names
    Image image;
};

enum class LightType : u8
{
    Directional,
    Point,
    Spot,
};

// A light of the glTF extension KHR_lights_punctual. It shines along the -Z axis of the node that places it.
struct Light
{
    std::string name;
    LightType type = LightType::Point;
    std::array<f32, 3> color = {1.0f, 1.0f, 1.0f}; // linear RGB
    // Point and spot lights: luminous intensity in candela (lm/sr). Directional lights: illuminance in lux
    // (lm/m²).
    f32 intensity = 1.0f;
    // Distance in meters beyond which the light can be ignored; 0 means no limit (the inverse-square falloff
    // alone).
    f32 range = 0.0f;
    // Spot lights: angles from the axis, in radians, where the light starts to fade and where it ends.
    f32 innerConeAngle = 0.0f;
    f32 outerConeAngle = 0.785398163f; // pi / 4
    // Casts a shadow: KayEngine's own flag, which glTF does not have. It is kept in the light's extras, the
    // place glTF leaves to programs, as {"castsShadow": true} (saveLights writes it).
    bool castsShadow = false;
};

// A node of the scene: a transform, and what it places.
struct Node
{
    std::string name;
    u32 parent = kNoIndex; // an earlier node: parents come before their children
    // Column-major 4x4 matrices: relative to the parent, and relative to the scene (the parent's world
    // transform times the local one).
    std::array<f32, 16> localTransform{};
    std::array<f32, 16> worldTransform{};
    u32 mesh = kNoIndex;  // into SceneAsset::meshes
    u32 light = kNoIndex; // into SceneAsset::lights
};

// What a glTF file holds for the engine, in CPU memory: the nodes of its scene, and every mesh, material,
// light and used image of the file. Units and axes are glTF's, which are also the engine's: meters,
// right-handed, Y up.
struct SceneAsset
{
    std::vector<Node> nodes;
    std::vector<SceneMesh> meshes;
    std::vector<Material> materials;
    std::vector<SceneImage> images;
    std::vector<Light> lights;
};

// The bytes of system memory that `asset` holds, those it has reserved included: nearly all are the pixels of
// its images and the vertices of its meshes. Not for every frame: it goes through all of its lists.
[[nodiscard]] u64 systemMemoryBytes(const SceneAsset& asset);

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
[[nodiscard]] std::optional<SceneAsset> loadGltf(const std::filesystem::path& path,
                                                 kay::JobSystem* jobs = nullptr);

} // namespace kay::assets

// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <string>
#include <vector>

#include "kay/assets/Image.h"
#include "kay/assets/Mesh.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace kay::assets
{

// "None", for the indices that link the parts of a SceneAsset to each other.
inline constexpr u32 kNoIndex = 0xFFFF'FFFFu;

// A simpler version of a part, for when it is far away: fewer triangles over the same vertices.
struct MeshLod
{
    u32 firstIndex = 0; // into SceneMesh::indices
    u32 indexCount = 0;
    f32 error = 0.0f; // how far its surface is from that of the full part, in meters, in the mesh's space
};

// The most levels of detail of a part, besides the full one.
inline constexpr u32 kMaxMeshLods = 4;

// A range of a SceneMesh's indices drawn with one material: one primitive of the glTF mesh.
struct MeshPart
{
    u32 firstIndex = 0;
    u32 indexCount = 0;      // a multiple of 3: triangles
    u32 material = kNoIndex; // into SceneAsset::materials; kNoIndex: glTF's default material
    // Around the vertices the indices use, in the mesh's space (computeBounds). Empty when nobody has
    // computed it: the part is then drawn even when the camera cannot see it.
    math::Aabb bounds;
    // The cooker found that the part is the whole surface of solid objects, with its front faces outside:
    // from outside, its back faces are always hidden, even when the material is double-sided.
    bool closed = false;
    // How many times its textures repeat along a meter of it, in the space of the mesh: where they are most
    // stretched, leaving out a few triangles. With the size on the screen it gives the level of a texture
    // that the part needs. 0: nobody has measured it, or the whole part is of the color of one texel.
    f32 uvDensity = 0.0f;
    // The levels of detail that the cooker made, each with fewer triangles and a larger error than the one
    // before; none for a part that is not cooked. Only the first `lodCount` count.
    u32 lodCount = 0;
    std::array<MeshLod, kMaxMeshLods> lods{};
};

// Triangles for the collisions alone, three indices each, counterclockwise as seen from outside.
struct CollisionTriangles
{
    std::vector<math::Vec3> positions;
    std::vector<u32> indices;
};

// The longest side of a page of lightmaps, and so of the layout of a mesh, in texels.
inline constexpr u32 kMaxLightmapSide = 2048;

// How the surface of a mesh lies flat on a lightmap: a rectangle of texels in which every piece of it, a
// "chart", has a place of its own. Each instance of the mesh that has a lightmap gets such a rectangle.
struct LightmapLayout
{
    u32 width = 0; // in texels, with the free ones around the charts; 0: the mesh has no layout
    u32 height = 0;
    // The texels that a length of 1 in the space of the mesh takes, at least: small charts have more.
    f32 texelsPerUnit = 0.0f;
    // One for each vertex: from 0, the left and the top of the rectangle, to 65535, its right and its bottom.
    // In a list of their own, and on the GPU in a buffer of their own, because only what reads the lightmaps
    // needs them.
    std::vector<std::array<u16, 2>> uvs;

    [[nodiscard]] bool isEmpty() const { return width == 0; }
};

// A mesh: the vertices and indices of all its parts, one part after the other. The indices point straight
// into `vertices`, without a base vertex per part. Front faces are counter-clockwise, as in glTF, unless the
// node that places the mesh mirrors it: a world transform with a negative determinant makes them clockwise.
struct SceneMesh
{
    std::string name;
    std::vector<MeshVertex> vertices;
    std::vector<u32>
        indices; // three per triangle; those of the levels of detail come after those of the parts
    std::vector<MeshPart> parts;
    math::Aabb bounds; // around those of the parts
    // Made by hand in the file, in the space of the mesh, to take the place of what the cooker would compute
    // (import::buildCollision). Empty for nearly all the meshes, and for those that are cooked: their shapes
    // are in a file of their own (CookedCollision).
    CollisionTriangles collision;
    // Only of a cooked mesh that a level lights with lightmaps.
    LightmapLayout lightmap;
    // The second uvs of the file (TEXCOORD_1), one for each vertex, when all of its parts have them: where
    // people put those for a lightmap. Only for the cooker, which makes `lightmap` of them if it can
    // (import::unwrapLightmap).
    std::vector<std::array<f32, 2>> secondUvs;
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
    // What it is made of, for the physics and the sounds: a name such as "wood" (physics::surfaceId). glTF
    // has nothing for it: it comes from the .meta of the scene, and is empty when nobody has said.
    std::string surface;

    [[nodiscard]] bool operator==(const Material& other) const = default;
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

// How much of a light is computed ahead, in the lightmaps of a level, and how much in each frame.
enum class BakeMode : u8
{
    // What the surfaces reflect of it is in the lightmaps; what comes straight from it is computed in each
    // frame, with its highlights and its shadow.
    Mixed,
    // All of it is in the lightmaps: it costs nothing in a frame, but it has no highlights, and what has no
    // lightmap, as all that moves, does not receive it.
    Baked,
    // None of it is in the lightmaps: it can move, change and go out, and the surfaces do not reflect it on
    // the others.
    Realtime,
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
    // For the lights of a level alone: neither glTF nor the cooked scenes, which have no lightmaps, keep it.
    BakeMode bakeMode = BakeMode::Mixed;

    [[nodiscard]] bool operator==(const Light& other) const = default;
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
    // Kilograms of what the physics can move, such as a chair; 0 for what never moves. From the .meta of the
    // scene, as Material::surface.
    f32 mass = 0.0f;
    // Who it is in the lightmaps of its level (LightmapPlace::node): scene::LevelNode::id. 0 for a node that
    // is not of a level.
    u32 lightmap = 0;

    [[nodiscard]] bool operator==(const Node& other) const = default;
};

// A cell of a level: a room or a corridor, the convex space behind its planes. Together with the portals it
// says what can be seen from where (scene::CellGraph). In the space of the scene.
struct Cell
{
    std::string name;                // without dots; no other cell has it
    std::vector<math::Plane> planes; // their normals point inside
    math::Aabb bounds;               // around the volume

    [[nodiscard]] bool operator==(const Cell& other) const = default;
};

// An opening between two cells, such as a door: a flat, convex polygon. In the space of the scene.
struct Portal
{
    std::string name;
    std::array<u32, 2> cells{};      // into SceneAsset::cells, not the same twice
    std::vector<math::Vec3> corners; // at least three, in order around it

    [[nodiscard]] bool operator==(const Portal& other) const = default;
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
    // Of a level divided into rooms; both empty for the other scenes.
    std::vector<Cell> cells;
    std::vector<Portal> portals;
};

// The bytes of system memory that `asset` holds, those it has reserved included: nearly all are the pixels of
// its images and the vertices of its meshes. Not for every frame: it goes through all of its lists.
[[nodiscard]] u64 systemMemoryBytes(const SceneAsset& asset);

} // namespace kay::assets

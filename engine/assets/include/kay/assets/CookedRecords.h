// SPDX-License-Identifier: MIT
#pragma once

// The records in the sections of the cooked files, as they are on the disk: for who writes them (kay::import)
// and who reads them (CookedAssets.cpp). A change here needs a new cookedVersion of the kind of file it
// touches.

#include <array>
#include <type_traits>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"

namespace kay::assets
{

// A text in the section Strings of a scene.
struct CookedText
{
    u32 offset = 0;
    u32 size = 0;
};

// CookedKind::Mesh.
enum class CookedMeshSection : u32
{
    Vertices = 1, // MeshVertex, in the vertex codec of meshoptimizer
    Indices = 2,  // u32, in its index codec: those of the full parts, then those of their levels of detail
    Parts = 3,    // CookedMeshPart
    Lods = 4,     // CookedMeshLod: those of the first part, from the finest, then those of the second...
};

struct CookedMeshPart
{
    u32 firstIndex = 0;
    u32 indexCount = 0;
    u32 material = 0; // into the materials of the scene, or kNoIndex
    u32 closed = 0;   // MeshPart::closed
    u32 firstLod = 0;
    u32 lodCount = 0;
    std::array<f32, 3> boundsMin{};
    std::array<f32, 3> boundsMax{};
};
static_assert(sizeof(CookedMeshPart) == 48);

struct CookedMeshLod
{
    u32 firstIndex = 0;
    u32 indexCount = 0;
    f32 error = 0.0f; // meters
};
static_assert(sizeof(CookedMeshLod) == 12);

// CookedKind::Image.
enum class CookedImageSection : u32
{
    Info = 1,   // one CookedImageInfo
    Pixels = 2, // u8: RGBA8, every level from the largest, without padding
};

// The largest side of a cooked image: what every GPU of a desktop takes.
inline constexpr u32 kMaxCookedImageSize = 16384;

struct CookedImageInfo
{
    u32 width = 0;
    u32 height = 0;
    u32 levelCount = 0;
    u32 colorSpace = 0; // ColorSpace
};
static_assert(sizeof(CookedImageInfo) == 16);

// CookedKind::Scene.
enum class CookedSceneSection : u32
{
    Strings = 1, // char: every name, one after the other
    Nodes = 2,
    Meshes = 3, // CookedReference
    Images = 4, // CookedReference
    Materials = 5,
    Lights = 6,
};

// Another cooked file that the scene uses.
struct CookedReference
{
    Guid guid;
    CookedText name;
    std::array<u32, 2> reserved{};
};
static_assert(sizeof(CookedReference) == 32);

struct CookedNode
{
    std::array<f32, 16> localTransform{};
    std::array<f32, 16> worldTransform{};
    CookedText name;
    u32 parent = 0; // these three: kNoIndex for none
    u32 mesh = 0;
    u32 light = 0;
    std::array<u32, 3> reserved{};
};
static_assert(sizeof(CookedNode) == 160);

struct CookedMaterial
{
    CookedText name;
    std::array<f32, 4> baseColorFactor{};
    std::array<f32, 3> emissiveFactor{};
    f32 emissiveStrength = 0.0f;
    f32 metallicFactor = 0.0f;
    f32 roughnessFactor = 0.0f;
    f32 normalScale = 0.0f;
    f32 occlusionStrength = 0.0f;
    f32 alphaCutoff = 0.0f;
    u32 baseColorTexture = 0; // into the section Images, kNoIndex for none, like the other textures
    u32 metallicRoughnessTexture = 0;
    u32 normalTexture = 0;
    u32 occlusionTexture = 0;
    u32 emissiveTexture = 0;
    u32 alphaMode = 0; // AlphaMode
    u32 doubleSided = 0;
};
static_assert(sizeof(CookedMaterial) == 88);

struct CookedLight
{
    CookedText name;
    u32 type = 0; // LightType
    std::array<f32, 3> color{};
    f32 intensity = 0.0f;
    f32 range = 0.0f;
    f32 innerConeAngle = 0.0f;
    f32 outerConeAngle = 0.0f;
    u32 castsShadow = 0;
};
static_assert(sizeof(CookedLight) == 44);

} // namespace kay::assets

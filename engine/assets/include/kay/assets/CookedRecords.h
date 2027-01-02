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
    // Only of a mesh with a LightmapLayout:
    Lightmap = 5,    // one CookedLightmapLayout
    LightmapUvs = 6, // LightmapLayout::uvs, in the vertex codec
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
    f32 uvDensity = 0.0f; // MeshPart::uvDensity
};
static_assert(sizeof(CookedMeshPart) == 52);

struct CookedMeshLod
{
    u32 firstIndex = 0;
    u32 indexCount = 0;
    f32 error = 0.0f; // meters
};
static_assert(sizeof(CookedMeshLod) == 12);

struct CookedLightmapLayout
{
    u32 width = 0;
    u32 height = 0;
    f32 texelsPerUnit = 0.0f;
};
static_assert(sizeof(CookedLightmapLayout) == 12);

// CookedKind::Collision.
enum class CookedCollisionSection : u32
{
    Format = 1,  // one u32: CookedCollision::format
    Surface = 2, // bytes, as the physics writes them
    Solid = 3,
};

// CookedKind::Level.
enum class CookedLevelSection : u32
{
    Level = 1, // bytes, as io::toBinary writes a scene::Level
};

// CookedKind::Lightmaps.
enum class CookedLightmapsSection : u32
{
    Pages = 1,
    Places = 2,
};

// LightmapPage.
struct CookedLightmapPage
{
    Guid light;
    Guid direction;
    u32 width = 0;
    u32 height = 0;
    std::array<u32, 2> reserved{};
};
static_assert(sizeof(CookedLightmapPage) == 48);

// LightmapPlace.
struct CookedLightmapPlace
{
    u32 node = 0;
    u32 page = 0;
    u32 x = 0;
    u32 y = 0;
    u32 width = 0;
    u32 height = 0;
};
static_assert(sizeof(CookedLightmapPlace) == 24);

// CookedKind::LightProbes.
enum class CookedLightProbesSection : u32
{
    Grids = 1,
    Probes = 2, // LightProbe, as it is in memory
};

// LightProbeGrid.
struct CookedLightProbeGrid
{
    std::array<f32, 3> min{};
    std::array<f32, 3> max{};
    std::array<u32, 3> counts{};
    u32 first = 0;
    f32 range = 0.0f;
    u32 reserved = 0;
};
static_assert(sizeof(CookedLightProbeGrid) == 48);

// CookedKind::Reflections.
enum class CookedReflectionsSection : u32
{
    Probes = 1,
};

// ReflectionProbe.
struct CookedReflectionProbe
{
    Guid image;
    std::array<f32, 3> position{};
    std::array<f32, 3> center{};
    std::array<f32, 3> halfSize{};
    std::array<f32, 4> rotation{}; // x, y, z, w
    f32 fade = 0.0f;
    f32 luminance = 0.0f;
    u32 side = 0;
};
static_assert(sizeof(CookedReflectionProbe) == 80);

// CookedKind::Scene.
enum class CookedSceneSection : u32
{
    Strings = 1, // char: every name, one after the other
    Nodes = 2,
    Meshes = 3, // CookedMeshReference
    Images = 4, // CookedReference
    Materials = 5,
    Lights = 6,
    Cells = 7,
    CellPlanes = 8, // CookedPlane: those of the first cell, then those of the second...
    Portals = 9,
    PortalCorners = 10, // CookedPoint: in the same way
};

// A mesh that the scene uses, with its box: a program knows how large the scene is before the meshes arrive.
struct CookedMeshReference
{
    Guid guid;
    CookedText name;
    std::array<f32, 3> boundsMin{}; // SceneMesh::bounds
    std::array<f32, 3> boundsMax{};
};
static_assert(sizeof(CookedMeshReference) == 48);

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
    f32 mass = 0.0f;
    std::array<u32, 2> reserved{};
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
    CookedText surface;
};
static_assert(sizeof(CookedMaterial) == 96);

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

struct CookedCell
{
    CookedText name;
    u32 firstPlane = 0;
    u32 planeCount = 0;
    std::array<f32, 3> boundsMin{};
    std::array<f32, 3> boundsMax{};
};
static_assert(sizeof(CookedCell) == 40);

struct CookedPlane
{
    std::array<f32, 3> normal{};
    f32 offset = 0.0f;
};
static_assert(sizeof(CookedPlane) == 16);

struct CookedPortal
{
    CookedText name;
    std::array<u32, 2> cells{}; // into the section Cells
    u32 firstCorner = 0;
    u32 cornerCount = 0;
};
static_assert(sizeof(CookedPortal) == 24);

struct CookedPoint
{
    std::array<f32, 3> position{};
};
static_assert(sizeof(CookedPoint) == 12);

} // namespace kay::assets

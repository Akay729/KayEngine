// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

// A part of a mesh on the GPU: a range of its indices, drawn with one material.
struct GpuMeshPart
{
    u32 firstIndex = 0;
    u32 indexCount = 0;
    u32 material = 0;  // into GpuAssets' materials; 0 is glTF's default material
    math::Aabb bounds; // of the asset's part (assets::MeshPart::bounds), in the mesh's space
    // The surface of a solid (assets::MeshPart::closed): from outside, its back faces are never seen.
    bool closed = false;
    f32 uvDensity = 0.0f; // assets::MeshPart::uvDensity
    // Simpler versions of the part, from the finest: ranges of the same indices (assets::MeshPart::lods).
    u32 lodCount = 0;
    std::array<assets::MeshLod, assets::kMaxMeshLods> lods{};

    [[nodiscard]] std::span<const assets::MeshLod> levelsOfDetail() const
    {
        return std::span(lods).first(lodCount);
    }
};

// A mesh on the GPU: its vertices (assets::MeshVertex), which shaders read through the buffer's address, and
// its 32-bit indices. A mesh without triangles has no buffers and no parts.
struct GpuMesh
{
    rhi::BufferHandle vertices;
    rhi::BufferHandle indices;
    // Where each vertex is in the mesh's lightmap (assets::LightmapLayout::uvs): two u16 a vertex, from 0 to
    // 65535 over the rectangle of lightmapWidth x lightmapHeight texels. Invalid, and the sides 0, when the
    // mesh has no layout.
    rhi::BufferHandle lightmapUvs;
    u32 lightmapWidth = 0;
    u32 lightmapHeight = 0;
    std::vector<GpuMeshPart> parts;
    math::Aabb bounds; // of the asset's mesh
};

// What the pipelines need to know about a material, on the CPU.
struct GpuMaterialInfo
{
    assets::AlphaMode alphaMode = assets::AlphaMode::Opaque;
    bool doubleSided = false;
};

// An asset whose meshes and images arrive a few at a time (GpuAssets::beginAsset).
struct LoadingAsset
{
    u32 id = 0; // for GpuAssets::addMesh and addImage
    // The number of its first mesh, for scene::AssetPlacement::firstMesh: its meshes have their numbers from
    // the start, and until one is on the GPU it has no parts, so nothing of it is drawn.
    u32 firstMesh = 0;
    // The number of its first material, which GpuMeshPart::material counts from.
    u32 firstMaterial = 0;
};

// How far the assets of beginAsset have got.
struct LoadingProgress
{
    u32 total = 0;  // meshes and images
    u32 ready = 0;  // that the frames can use; not those that addImage is replacing
    u32 failed = 0; // that will never be there: they could not be read, or the GPU has no room for them
    // Of those that addMesh and addImage gave and that are still in system memory, waiting for their turn.
    u64 waitingBytes = 0;

    [[nodiscard]] bool isDone() const { return ready + failed == total; }
};

struct GpuAssetsDesc
{
    // The vertices and the indices of the meshes can be the rhi::RayGeometry of an acceleration structure:
    // for the tools, on a device with rhi::Device::rayQueriesSupported.
    bool rayGeometry = false;
    // Added to the usages of the textures, for example CopySource to read them back (Device::readTexture).
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
};

// The meshes, materials and images of SceneAssets on the GPU, for the passes that draw them:
// - meshes are numbered from 0 in the order they arrive. addAsset returns the number of an asset's first
//   mesh: give it to scene::Scene::addAsset (AssetPlacement::firstMesh), and RenderInstance::mesh names the
//   mesh here;
// - materials are a table in a GPU buffer (Material in shaders/common/gbuffer.slang). Material 0 is glTF's
//   default one, for the parts that name none;
// - images become sampled textures of the bindless set, with their mip levels.
//
// An asset comes whole (addAsset), and the program waits for the copies; or a piece at a time while frames go
// on:
//
//     const LoadingAsset loading = assets.beginAsset(scene); // no vertices and no pixels yet
//     ... each time a mesh or an image has been read:
//     assets.addMesh(loading.id, index, mesh);
//     ... at every frame, after Device::beginFrame:
//     assets.update();
//
// A mesh appears when it is on the GPU. Until a texture is there, the materials that use it do without: a
// dark color in place of the base color, no light in place of the emissive one, the factors alone for the
// rest.
//
// An image or the materials of an asset that is already there can change too, for a program that loads again
// the files that somebody is working on (addImage, setMaterials). Created after the Device and destroyed
// before it.
class GpuAssets
{
public:
    explicit GpuAssets(rhi::Device& device, const GpuAssetsDesc& desc = {});
    // Destroys the buffers and textures; the device lets them go once the GPU has finished with them.
    ~GpuAssets();
    GpuAssets(GpuAssets&& other) noexcept;
    GpuAssets& operator=(GpuAssets&& other) noexcept;
    GpuAssets(const GpuAssets&) = delete;
    GpuAssets& operator=(const GpuAssets&) = delete;

    // Uploads the meshes (a vertex and an index buffer each, and the uvs of the lightmap for those with a
    // layout), the images (Rgba8Srgb or Rgba8Unorm, as their color space says) and the materials of `asset`.
    // The copies reach the GPU at the device's next flushUploads, beginFrame or endFrame. Returns the number
    // of the asset's first mesh; nullopt (logged) when a buffer or texture cannot be created, and then
    // nothing of the asset stays. Not inside Device::submitImmediate, which does not allow uploads.
    [[nodiscard]] std::optional<u32> addAsset(const assets::SceneAsset& asset);

    // Makes room for the meshes, the materials and the images of `asset`, of which only the lists count:
    // their vertices, indices and pixels are not looked at, and come later with addMesh and addImage, from
    // the asset or from elsewhere. Never waits.
    [[nodiscard]] LoadingAsset beginAsset(const assets::SceneAsset& asset);
    // Gives the mesh or the image number `index` of an asset of beginAsset, in any order; nullptr for one
    // that could not be read. It goes to the GPU in the next updates, and stays in memory until then. A mesh
    // comes once. An image that has already come, or that addAsset brought, takes the place of the one that
    // was there, which is drawn until then and stays when the new one is nullptr: the size and the format can
    // be others.
    void addMesh(u32 asset, u32 index, std::shared_ptr<const assets::SceneMesh> mesh);
    void addImage(u32 asset, u32 index, std::shared_ptr<const assets::SceneImage> image);
    // The same image with other levels, in place of the one that is there, for who keeps on the GPU only
    // those that it needs: loadingProgress does not count it. Never nullptr. One at a time for each image:
    // see isImageArriving.
    void streamImage(u32 asset, u32 index, std::shared_ptr<const assets::SceneImage> image);
    // Something given to addImage or streamImage is not in use yet.
    [[nodiscard]] bool isImageArriving(u32 asset, u32 index) const;
    // The texture of an image, the one in use; invalid until the first is there. Another handle means
    // another image: when nothing is arriving any more and it is the same as before, the GPU had no room.
    [[nodiscard]] rhi::TextureHandle imageTexture(u32 asset, u32 index) const;
    // The asset, for addImage and setMaterials, that has the mesh number `mesh` < meshCount().
    [[nodiscard]] u32 assetOf(u32 mesh) const;
    // Gives the materials of an asset other values, in the same places: as many as they were, with textures
    // among the same images. The next updates put them in use.
    void setMaterials(u32 asset, std::span<const assets::Material> materials);
    // Sends what has been given to the GPU, as much as the device copies in a couple of frames
    // (Device::uploadBufferAsync), and starts using what is there. Once per frame, after Device::beginFrame
    // and before the frame is drawn. When nothing is loading it costs nothing.
    void update();
    // Returns when all that has been given is on the GPU and in use. Not between beginFrame and endFrame.
    void waitForUploads();
    // Of all the assets of beginAsset.
    [[nodiscard]] LoadingProgress loadingProgress() const;

    [[nodiscard]] u32 meshCount() const;
    // `number` < meshCount().
    [[nodiscard]] const GpuMesh& mesh(u32 number) const;
    // Materials, default one included.
    [[nodiscard]] u32 materialCount() const;
    [[nodiscard]] const GpuMaterialInfo& materialInfo(u32 material) const;
    // The material table, read by shaders through its address; invalid until the first asset is there. It has
    // the materials of every mesh that has parts.
    [[nodiscard]] rhi::BufferHandle materialBuffer() const;
    // The textures that the materials can use.
    [[nodiscard]] u32 textureCount() const;
    // The bytes of system memory that the lists above hold; the video memory is in Device::memoryStats.
    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render

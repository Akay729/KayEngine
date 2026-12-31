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
    std::vector<GpuMeshPart> parts;
    math::Aabb bounds; // of the asset's mesh
};

// What the pipelines need to know about a material, on the CPU.
struct GpuMaterialInfo
{
    // Opaque or Mask: Blend materials are drawn as masks until a pass for transparent surfaces exists.
    assets::AlphaMode alphaMode = assets::AlphaMode::Opaque;
    bool doubleSided = false;
};

// The meshes, materials and images of SceneAssets on the GPU, for the passes that draw them:
// - meshes are numbered from 0 in the order they arrive. addAsset returns the number of an asset's first
//   mesh: give it to scene::Scene::addAsset (AssetPlacement::firstMesh), and RenderInstance::mesh names the
//   mesh here;
// - materials are a table in a GPU buffer (Material in shaders/common/gbuffer.slang). Material 0 is glTF's
//   default one, for the parts that name none;
// - images become sampled textures of the bindless set, with their mip levels.
// Created after the Device and destroyed before it.
class GpuAssets
{
public:
    explicit GpuAssets(rhi::Device& device);
    // Destroys the buffers and textures; the device lets them go once the GPU has finished with them.
    ~GpuAssets();
    GpuAssets(GpuAssets&& other) noexcept;
    GpuAssets& operator=(GpuAssets&& other) noexcept;
    GpuAssets(const GpuAssets&) = delete;
    GpuAssets& operator=(const GpuAssets&) = delete;

    // Uploads the meshes (a vertex and an index buffer each), the images (Rgba8Srgb or Rgba8Unorm, as their
    // color space says) and the materials of `asset`. The copies reach the GPU at the device's next
    // flushUploads, beginFrame or endFrame. Returns the number of the asset's first mesh; nullopt (logged)
    // when a buffer or texture cannot be created, and then nothing of the asset stays. Not inside
    // Device::submitImmediate, which does not allow uploads.
    [[nodiscard]] std::optional<u32> addAsset(const assets::SceneAsset& asset);

    [[nodiscard]] u32 meshCount() const;
    // `number` < meshCount().
    [[nodiscard]] const GpuMesh& mesh(u32 number) const;
    // Materials, default one included.
    [[nodiscard]] u32 materialCount() const;
    [[nodiscard]] const GpuMaterialInfo& materialInfo(u32 material) const;
    // The material table, read by shaders through its address; invalid until the first addAsset.
    [[nodiscard]] rhi::BufferHandle materialBuffer() const;
    [[nodiscard]] u32 textureCount() const;
    // The bytes of system memory that the lists above hold; the video memory is in Device::memoryStats.
    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render

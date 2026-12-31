// SPDX-License-Identifier: MIT
#include "kay/render/GpuAssets.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

struct GpuAssets::Impl
{
    rhi::Device* device = nullptr;
    std::vector<GpuMesh> meshes;
    std::vector<GpuMaterial> materials; // the table's contents, kept to rewrite it when assets arrive
    std::vector<GpuMaterialInfo> infos; // one for each material
    rhi::BufferHandle materialBuffer;   // the table on the GPU
    std::vector<rhi::TextureHandle> textures;

    void destroyAll()
    {
        for (const GpuMesh& mesh : meshes)
        {
            device->destroyBuffer(mesh.vertices);
            device->destroyBuffer(mesh.indices);
        }
        for (const rhi::TextureHandle texture : textures)
        {
            device->destroyTexture(texture);
        }
        device->destroyBuffer(materialBuffer);
        meshes.clear();
        textures.clear();
        materialBuffer = {};
    }
};

namespace
{

// What one addAsset has created so far: destroyed again when a later step fails.
struct Created
{
    std::vector<rhi::BufferHandle> buffers;
    std::vector<rhi::TextureHandle> textures;

    void destroy(rhi::Device& device) const
    {
        for (const rhi::BufferHandle buffer : buffers)
        {
            device.destroyBuffer(buffer);
        }
        for (const rhi::TextureHandle texture : textures)
        {
            device.destroyTexture(texture);
        }
    }
};

// A buffer of GpuOnly memory with `bytes` uploaded into it; invalid (logged) on failure, after which the
// buffer, if any, is in `created` to be destroyed.
[[nodiscard]] rhi::BufferHandle createBufferWith(rhi::Device& device, std::span<const std::byte> bytes,
                                                 bool indexData, std::string debugName, Created& created)
{
    rhi::BufferDesc desc;
    desc.size = bytes.size();
    desc.indexData = indexData;
    desc.debugName = std::move(debugName);
    const rhi::BufferHandle buffer = device.createBuffer(desc);
    if (!buffer)
    {
        return {}; // createBuffer has logged why
    }
    created.buffers.push_back(buffer);
    if (!device.uploadBuffer(buffer, 0, bytes))
    {
        return {}; // uploadBuffer has logged why
    }
    return buffer;
}

[[nodiscard]] rhi::Format textureFormat(const assets::Image& image)
{
    const bool srgb = image.colorSpace == assets::ColorSpace::Srgb;
    switch (image.format)
    {
        case assets::PixelFormat::Rgba8:
            return srgb ? rhi::Format::Rgba8Srgb : rhi::Format::Rgba8Unorm;
        case assets::PixelFormat::Bc4:
            return rhi::Format::Bc4Unorm;
        case assets::PixelFormat::Bc5:
            return rhi::Format::Bc5Unorm;
        case assets::PixelFormat::Bc7:
            return srgb ? rhi::Format::Bc7Srgb : rhi::Format::Bc7Unorm;
    }
    return rhi::Format::Undefined;
}

// A sampled texture with every mip level of `image` uploaded; invalid (logged) on failure.
[[nodiscard]] rhi::TextureHandle createTextureWith(rhi::Device& device, const assets::SceneImage& image,
                                                   Created& created)
{
    rhi::TextureDesc desc;
    desc.width = image.image.width;
    desc.height = image.image.height;
    desc.mipLevels = static_cast<u32>(image.image.levels.size());
    desc.format = textureFormat(image.image);
    desc.usage = rhi::TextureUsage::Sampled;
    desc.debugName = image.name;
    const rhi::TextureHandle texture = device.createTexture(desc);
    if (!texture)
    {
        return {}; // createTexture has logged why
    }
    created.textures.push_back(texture);
    for (u32 level = 0; level < desc.mipLevels; ++level)
    {
        if (!device.uploadTexture(texture, level, image.image.levelPixels(level)))
        {
            return {}; // uploadTexture has logged why
        }
    }
    return texture;
}

[[nodiscard]] GpuMaterial convertMaterial(const assets::Material& material,
                                          const std::vector<u32>& textureIndices)
{
    // The bindless index of a texture of the asset, or kNoTexture.
    const auto texture = [&textureIndices](u32 image)
    {
        return image < textureIndices.size() ? textureIndices[image] : kNoTexture;
    };
    GpuMaterial gpu;
    gpu.baseColorFactor = material.baseColorFactor;
    for (usize i = 0; i < gpu.emissive.size(); ++i)
    {
        gpu.emissive[i] = material.emissiveFactor[i] * material.emissiveStrength;
    }
    gpu.metallicFactor = material.metallicFactor;
    gpu.roughnessFactor = material.roughnessFactor;
    gpu.normalScale = material.normalScale;
    gpu.occlusionStrength = material.occlusionStrength;
    gpu.alphaCutoff = material.alphaCutoff;
    gpu.baseColorTexture = texture(material.baseColorTexture);
    gpu.metallicRoughnessTexture = texture(material.metallicRoughnessTexture);
    gpu.normalTexture = texture(material.normalTexture);
    gpu.occlusionTexture = texture(material.occlusionTexture);
    gpu.emissiveTexture = texture(material.emissiveTexture);
    if (material.alphaMode != assets::AlphaMode::Opaque)
    {
        gpu.flags |= kMaterialAlphaMask;
    }
    if (material.alphaMode == assets::AlphaMode::Blend)
    {
        gpu.alphaCutoff = 0.5f;
    }
    if (material.doubleSided)
    {
        gpu.flags |= kMaterialDoubleSided;
    }
    return gpu;
}

} // namespace

GpuAssets::GpuAssets(rhi::Device& device) : m_impl(std::make_unique<Impl>())
{
    m_impl->device = &device;
    // Material 0: glTF's default material, for the parts that name none.
    m_impl->materials.emplace_back();
    m_impl->infos.emplace_back();
}

GpuAssets::~GpuAssets()
{
    if (m_impl != nullptr)
    {
        m_impl->destroyAll();
    }
}

GpuAssets::GpuAssets(GpuAssets&& other) noexcept = default;

GpuAssets& GpuAssets::operator=(GpuAssets&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            m_impl->destroyAll();
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

std::optional<u32> GpuAssets::addAsset(const assets::SceneAsset& asset)
{
    KAY_PROFILE_ZONE("Scene to GPU");
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    rhi::Device& device = *impl.device;
    Created created;
    const auto fail = [&]() -> std::optional<u32>
    {
        created.destroy(device);
        logError("The meshes, materials and images of a scene could not be loaded on the GPU: see above");
        return std::nullopt;
    };

    // Images, as textures of the bindless set.
    std::vector<u32> textureIndices;
    textureIndices.reserve(asset.images.size());
    for (const assets::SceneImage& image : asset.images)
    {
        const rhi::TextureHandle texture = createTextureWith(device, image, created);
        if (!texture)
        {
            return fail();
        }
        textureIndices.push_back(device.textureIndex(texture));
    }

    // Materials, appended to the table; their parts will name them from firstMaterial on.
    const auto firstMaterial = static_cast<u32>(impl.materials.size());
    std::vector<GpuMaterial> materials = impl.materials;
    std::vector<GpuMaterialInfo> infos = impl.infos;
    for (const assets::Material& material : asset.materials)
    {
        materials.push_back(convertMaterial(material, textureIndices));
        GpuMaterialInfo info;
        info.alphaMode = material.alphaMode == assets::AlphaMode::Opaque ? assets::AlphaMode::Opaque
                                                                         : assets::AlphaMode::Mask;
        info.doubleSided = material.doubleSided;
        infos.push_back(info);
        if (material.alphaMode == assets::AlphaMode::Blend)
        {
            logWarn("Material '{}' is transparent (alpha mode Blend): until there is a pass for transparent "
                    "surfaces it is drawn as a mask, with alpha cutoff 0.5",
                    material.name);
        }
    }

    // Meshes: a vertex and an index buffer each.
    std::vector<GpuMesh> meshes;
    meshes.reserve(asset.meshes.size());
    for (const assets::SceneMesh& source : asset.meshes)
    {
        GpuMesh mesh;
        if (!source.parts.empty() && !source.vertices.empty() && !source.indices.empty())
        {
            mesh.vertices = createBufferWith(device, std::as_bytes(std::span(source.vertices)), false,
                                             source.name + " vertices", created);
            mesh.indices = createBufferWith(device, std::as_bytes(std::span(source.indices)), true,
                                            source.name + " indices", created);
            if (!mesh.vertices || !mesh.indices)
            {
                return fail();
            }
            for (const assets::MeshPart& part : source.parts)
            {
                GpuMeshPart gpuPart;
                gpuPart.firstIndex = part.firstIndex;
                gpuPart.indexCount = part.indexCount;
                gpuPart.material = part.material < asset.materials.size() ? firstMaterial + part.material : 0;
                gpuPart.bounds = part.bounds;
                gpuPart.closed = part.closed;
                gpuPart.lodCount = part.lodCount;
                gpuPart.lods = part.lods;
                mesh.parts.push_back(gpuPart);
            }
            mesh.bounds = source.bounds;
        }
        meshes.push_back(std::move(mesh));
    }

    // The material table, rewritten whole: a new buffer replaces the old one, which the frames in flight may
    // still read and which goes when they have finished.
    const rhi::BufferHandle materialBuffer =
        createBufferWith(device, std::as_bytes(std::span(materials)), false, "Materials", created);
    if (!materialBuffer)
    {
        return fail();
    }

    // Everything was created: the asset is in.
    const auto firstMesh = static_cast<u32>(impl.meshes.size());
    device.destroyBuffer(impl.materialBuffer);
    impl.materialBuffer = materialBuffer;
    impl.materials = std::move(materials);
    impl.infos = std::move(infos);
    for (GpuMesh& mesh : meshes)
    {
        impl.meshes.push_back(std::move(mesh));
    }
    for (const rhi::TextureHandle texture : created.textures)
    {
        impl.textures.push_back(texture);
    }
    logDebug("On the GPU: meshes {} to {}, {} materials, {} textures", firstMesh, impl.meshes.size(),
             impl.materials.size(), impl.textures.size());
    return firstMesh;
}

u32 GpuAssets::meshCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return static_cast<u32>(m_impl->meshes.size());
}

const GpuMesh& GpuAssets::mesh(u32 number) const
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(number < m_impl->meshes.size(), "GpuAssets::mesh: no mesh has this number");
    return m_impl->meshes[number];
}

u32 GpuAssets::materialCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return static_cast<u32>(m_impl->materials.size());
}

const GpuMaterialInfo& GpuAssets::materialInfo(u32 material) const
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(material < m_impl->infos.size(), "GpuAssets::materialInfo: no material has this number");
    return m_impl->infos[material];
}

rhi::BufferHandle GpuAssets::materialBuffer() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->materialBuffer;
}

u32 GpuAssets::textureCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return static_cast<u32>(m_impl->textures.size());
}

u64 GpuAssets::systemMemoryBytes() const
{
    KAY_ASSERT(m_impl != nullptr);
    u64 bytes = heapBytes(m_impl->meshes) + heapBytes(m_impl->materials) + heapBytes(m_impl->infos) +
                heapBytes(m_impl->textures);
    for (const GpuMesh& mesh : m_impl->meshes)
    {
        bytes += heapBytes(mesh.parts);
    }
    return bytes;
}

} // namespace kay::render

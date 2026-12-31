// SPDX-License-Identifier: MIT
#include "kay/render/GpuAssets.h"

#include <algorithm>
#include <deque>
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
#include "kay/core/Time.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

namespace
{

// How the material table does without a texture that is not there yet, or never will be: the base color of a
// surface of the average room, less bright than the white of the factors alone, which would light the image
// up for a moment.
constexpr f32 kMissingBaseColor = 0.2f;

// How long an update may take to create resources, besides the limit on their bytes: past it, the rest waits
// for the next one. Most cost a few microseconds, but one that finds no room makes the device ask the driver
// for more memory, which takes milliseconds: two in the same frame would show.
constexpr f64 kMaxCreationMilliseconds = 1.0;
// How many frames of copies wait in the device at most: enough for beginFrame to always have something to do.
constexpr u64 kFramesOfUploads = 2;

// An asset of beginAsset, until everything it waits for has arrived.
struct LoadingAssetState
{
    u32 id = 0;
    u32 firstMesh = 0;
    u32 meshCount = 0;
    u32 firstMaterial = 0;
    std::vector<assets::Material> materials;
    std::vector<u32> textures; // for each image: its index in the bindless set, kNoTexture until it is there
    u32 awaited = 0;           // meshes and images that are neither ready nor failed
};

// A mesh or an image that addMesh or addImage gave: the one that is not null.
struct ArrivedPiece
{
    u32 asset = 0;
    u32 index = 0;
    std::shared_ptr<const assets::SceneMesh> mesh;
    std::shared_ptr<const assets::SceneImage> image;
    u64 bytes = 0;
};

// The same, once its copy to the GPU has been asked for.
struct UploadingPiece
{
    u32 asset = 0;
    u32 index = 0;
    GpuMesh mesh;
    rhi::TextureHandle texture; // valid for an image
    rhi::UploadTicket ticket;   // the last one: they complete in order
};

} // namespace

struct GpuAssets::Impl
{
    rhi::Device* device = nullptr;
    std::vector<GpuMesh> meshes;
    std::vector<GpuMaterial> materials; // the table's contents, kept to rewrite it when assets arrive
    std::vector<GpuMaterialInfo> infos; // one for each material
    rhi::BufferHandle materialBuffer;   // the table on the GPU
    u32 materialsInBuffer = 0;          // how many it has: the first ones of `materials`
    std::vector<rhi::TextureHandle> textures;

    // For the assets that arrive a piece at a time.
    std::vector<LoadingAssetState> loading;
    u32 nextLoadingId = 1;
    std::deque<ArrivedPiece> arrived;
    std::deque<UploadingPiece> uploading;
    LoadingProgress progress;
    // The table is written again, in a new buffer, when a texture or an asset has arrived: one at a time.
    bool materialsChanged = false;
    // The assets of the textures that are on the GPU, once for each, but that the table in use does not name
    // yet: those that wait for a table to be made, and those that the next one names.
    std::vector<u32> unnamedTextures;
    std::vector<u32> nextTextures;
    rhi::BufferHandle nextMaterialBuffer;
    u32 nextMaterialCount = 0;
    rhi::UploadTicket nextMaterialTicket;

    void destroyAll();

    [[nodiscard]] LoadingAssetState* findLoading(u32 id);
    void addPiece(ArrivedPiece piece, bool given);
    // One more mesh or image of the asset is ready, or has failed.
    void endPiece(u32 asset, bool succeeded);
    // endPiece for each of a list of textures, which it empties.
    void endTextures(std::vector<u32>& pieces, bool succeeded);
    // Creates the resources of a piece and asks for their copies. False (logged) when it cannot.
    [[nodiscard]] bool startPiece(const ArrivedPiece& piece);
    // startPiece for the first pieces that have arrived; `limited` as update does, or all of them.
    void startPieces(bool limited);
    // Puts in use what is on the GPU.
    void finishPieces();
    // Asks for a copy of the table, when it has changed and no other is on its way.
    void startMaterials();
    [[nodiscard]] bool isIdle() const
    {
        return arrived.empty() && uploading.empty() && !materialsChanged && !nextMaterialBuffer.isValid();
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

// The parts of `source` on the GPU; its materials start at `firstMaterial` in the table.
[[nodiscard]] std::vector<GpuMeshPart> convertParts(const assets::SceneMesh& source, u32 firstMaterial,
                                                    usize materialCount)
{
    std::vector<GpuMeshPart> parts;
    parts.reserve(source.parts.size());
    for (const assets::MeshPart& part : source.parts)
    {
        GpuMeshPart& gpuPart = parts.emplace_back();
        gpuPart.firstIndex = part.firstIndex;
        gpuPart.indexCount = part.indexCount;
        gpuPart.material = part.material < materialCount ? firstMaterial + part.material : 0;
        gpuPart.bounds = part.bounds;
        gpuPart.closed = part.closed;
        gpuPart.lodCount = part.lodCount;
        gpuPart.lods = part.lods;
    }
    return parts;
}

[[nodiscard]] bool hasTriangles(const assets::SceneMesh& mesh)
{
    return !mesh.parts.empty() && !mesh.vertices.empty() && !mesh.indices.empty();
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

[[nodiscard]] rhi::TextureDesc textureDesc(const assets::SceneImage& image)
{
    rhi::TextureDesc desc;
    desc.width = image.image.width;
    desc.height = image.image.height;
    desc.mipLevels = static_cast<u32>(image.image.levels.size());
    desc.format = textureFormat(image.image);
    desc.usage = rhi::TextureUsage::Sampled;
    desc.debugName = image.name;
    return desc;
}

// A sampled texture with every mip level of `image` uploaded; invalid (logged) on failure.
[[nodiscard]] rhi::TextureHandle createTextureWith(rhi::Device& device, const assets::SceneImage& image,
                                                   Created& created)
{
    const rhi::TextureDesc desc = textureDesc(image);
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

// `textures` has the bindless index of each image of the asset, or kNoTexture for one that is not there.
[[nodiscard]] GpuMaterial convertMaterial(const assets::Material& material, const std::vector<u32>& textures)
{
    const auto texture = [&textures](u32 image)
    {
        return image < textures.size() ? textures[image] : kNoTexture;
    };
    const auto isMissing = [&textures](u32 image)
    {
        return image < textures.size() && textures[image] == kNoTexture;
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
    if (isMissing(material.baseColorTexture))
    {
        for (usize i = 0; i < 3; ++i)
        {
            gpu.baseColorFactor[i] *= kMissingBaseColor;
        }
    }
    if (isMissing(material.emissiveTexture))
    {
        gpu.emissive = {};
    }
    return gpu;
}

// What the pipelines need to know about the materials of `asset`, after those of `infos`.
void addInfos(const assets::SceneAsset& asset, std::vector<GpuMaterialInfo>& infos)
{
    for (const assets::Material& material : asset.materials)
    {
        GpuMaterialInfo& info = infos.emplace_back();
        info.alphaMode = material.alphaMode == assets::AlphaMode::Opaque ? assets::AlphaMode::Opaque
                                                                         : assets::AlphaMode::Mask;
        info.doubleSided = material.doubleSided;
        if (material.alphaMode == assets::AlphaMode::Blend)
        {
            logWarn("Material '{}' is transparent (alpha mode Blend): until there is a pass for transparent "
                    "surfaces it is drawn as a mask, with alpha cutoff 0.5",
                    material.name);
        }
    }
}

[[nodiscard]] u64 geometryBytes(const assets::SceneMesh& mesh)
{
    return mesh.vertices.size() * sizeof(assets::MeshVertex) + mesh.indices.size() * sizeof(u32);
}

} // namespace

void GpuAssets::Impl::destroyAll()
{
    for (const UploadingPiece& piece : uploading)
    {
        device->destroyBuffer(piece.mesh.vertices);
        device->destroyBuffer(piece.mesh.indices);
        device->destroyTexture(piece.texture);
    }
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
    device->destroyBuffer(nextMaterialBuffer);
    uploading.clear();
    meshes.clear();
    textures.clear();
    materialBuffer = {};
    nextMaterialBuffer = {};
}

LoadingAssetState* GpuAssets::Impl::findLoading(u32 id)
{
    const auto found = std::ranges::find(loading, id, &LoadingAssetState::id);
    return found != loading.end() ? &*found : nullptr;
}

void GpuAssets::Impl::addPiece(ArrivedPiece piece, bool given)
{
    if (!given)
    {
        endPiece(piece.asset, false);
        return;
    }
    progress.waitingBytes += piece.bytes;
    arrived.push_back(std::move(piece));
}

void GpuAssets::Impl::endPiece(u32 asset, bool succeeded)
{
    ++(succeeded ? progress.ready : progress.failed);
    LoadingAssetState* const state = findLoading(asset);
    KAY_ASSERT(state != nullptr && state->awaited > 0);
    if (--state->awaited == 0)
    {
        logDebug("Asset {} has loaded: {} of {} meshes and images are ready", asset, progress.ready,
                 progress.total);
        loading.erase(loading.begin() + (state - loading.data()));
    }
}

void GpuAssets::Impl::endTextures(std::vector<u32>& pieces, bool succeeded)
{
    for (const u32 asset : pieces)
    {
        endPiece(asset, succeeded);
    }
    pieces.clear();
}

bool GpuAssets::Impl::startPiece(const ArrivedPiece& piece)
{
    UploadingPiece upload;
    upload.asset = piece.asset;
    upload.index = piece.index;
    if (piece.image != nullptr)
    {
        const assets::Image& image = piece.image->image;
        upload.texture = device->createTexture(textureDesc(*piece.image));
        if (!upload.texture)
        {
            return false; // logged
        }
        std::vector<std::span<const std::byte>> levels;
        for (u32 level = 0; level < image.levels.size(); ++level)
        {
            levels.push_back(image.levelPixels(level));
        }
        upload.ticket = device->uploadTextureAsync(upload.texture, levels, piece.image);
        if (!upload.ticket.isValid())
        {
            device->destroyTexture(upload.texture);
            return false;
        }
        uploading.push_back(std::move(upload));
        return true;
    }

    const assets::SceneMesh& source = *piece.mesh;
    const auto create = [&](std::span<const std::byte> bytes, bool indexData, std::string debugName)
    {
        rhi::BufferDesc desc;
        desc.size = bytes.size();
        desc.indexData = indexData;
        desc.debugName = std::move(debugName);
        const rhi::BufferHandle buffer = device->createBuffer(desc);
        if (buffer)
        {
            upload.ticket = device->uploadBufferAsync(buffer, 0, bytes, piece.mesh);
        }
        return buffer;
    };
    const LoadingAssetState& asset = *findLoading(piece.asset);
    upload.mesh.vertices =
        create(std::as_bytes(std::span(source.vertices)), false, source.name + " vertices");
    const bool verticesSent = upload.ticket.isValid();
    upload.ticket = {};
    upload.mesh.indices = create(std::as_bytes(std::span(source.indices)), true, source.name + " indices");
    if (!verticesSent || !upload.ticket.isValid())
    {
        device->destroyBuffer(upload.mesh.vertices);
        device->destroyBuffer(upload.mesh.indices);
        return false;
    }
    upload.mesh.parts = convertParts(source, asset.firstMaterial, asset.materials.size());
    upload.mesh.bounds = source.bounds;
    uploading.push_back(std::move(upload));
    return true;
}

void GpuAssets::Impl::startPieces(bool limited)
{
    const u64 enough = kFramesOfUploads * device->uploadStats().bytesPerFrame;
    const Stopwatch stopwatch;
    while (!arrived.empty())
    {
        if (limited && (stopwatch.elapsedMilliseconds() > kMaxCreationMilliseconds ||
                        device->uploadStats().pendingBytes >= enough))
        {
            return;
        }
        const ArrivedPiece piece = std::move(arrived.front());
        arrived.pop_front();
        progress.waitingBytes -= piece.bytes;
        if (piece.mesh != nullptr && !hasTriangles(*piece.mesh))
        {
            endPiece(piece.asset, true); // nothing to draw, and nothing to copy
        }
        else if (!startPiece(piece))
        {
            logError("'{}' could not be loaded on the GPU: see above",
                     piece.mesh != nullptr ? piece.mesh->name : piece.image->name);
            endPiece(piece.asset, false);
        }
    }
}

void GpuAssets::Impl::finishPieces()
{
    if (nextMaterialBuffer && device->isUploadComplete(nextMaterialTicket))
    {
        // The frames in flight may still read the old one, which goes when they have finished.
        device->destroyBuffer(materialBuffer);
        materialBuffer = std::exchange(nextMaterialBuffer, {});
        materialsInBuffer = nextMaterialCount;
        endTextures(nextTextures, true);
    }
    while (!uploading.empty() && device->isUploadComplete(uploading.front().ticket))
    {
        UploadingPiece& piece = uploading.front();
        LoadingAssetState& asset = *findLoading(piece.asset);
        if (piece.texture)
        {
            textures.push_back(piece.texture);
            asset.textures[piece.index] = device->textureIndex(piece.texture);
            for (usize i = 0; i < asset.materials.size(); ++i)
            {
                materials[asset.firstMaterial + i] = convertMaterial(asset.materials[i], asset.textures);
            }
            materialsChanged = true;
            unnamedTextures.push_back(piece.asset); // ready with the table that names it
            uploading.pop_front();
        }
        else
        {
            const bool hasMaterials = materialsInBuffer >= asset.firstMaterial + asset.materials.size();
            if (!hasMaterials && (materialsChanged || nextMaterialBuffer))
            {
                return; // they are on their way
            }
            if (hasMaterials)
            {
                meshes[asset.firstMesh + piece.index] = std::move(piece.mesh);
            }
            else // startMaterials has failed
            {
                device->destroyBuffer(piece.mesh.vertices);
                device->destroyBuffer(piece.mesh.indices);
            }
            const u32 id = piece.asset;
            uploading.pop_front();
            endPiece(id, hasMaterials);
        }
    }
}

void GpuAssets::Impl::startMaterials()
{
    if (!materialsChanged || nextMaterialBuffer)
    {
        return;
    }
    const auto copy = std::make_shared<const std::vector<GpuMaterial>>(materials);
    rhi::BufferDesc desc;
    desc.size = copy->size() * sizeof(GpuMaterial);
    desc.debugName = "Materials";
    nextMaterialBuffer = device->createBuffer(desc);
    if (nextMaterialBuffer)
    {
        nextMaterialTicket =
            device->uploadBufferAsync(nextMaterialBuffer, 0, std::as_bytes(std::span(*copy)), copy);
        nextMaterialCount = static_cast<u32>(copy->size());
    }
    nextTextures.swap(unnamedTextures); // empty until now
    if (!nextMaterialBuffer || !nextMaterialTicket.isValid())
    {
        // Out of memory. The frames go on with the table they have; the next change tries again.
        logError("The material table could not be loaded on the GPU: see above");
        device->destroyBuffer(std::exchange(nextMaterialBuffer, {}));
        endTextures(nextTextures, false);
    }
    materialsChanged = false;
}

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
    std::vector<u32> textures;
    textures.reserve(asset.images.size());
    for (const assets::SceneImage& image : asset.images)
    {
        const rhi::TextureHandle texture = createTextureWith(device, image, created);
        if (!texture)
        {
            return fail();
        }
        textures.push_back(device.textureIndex(texture));
    }

    // Materials, appended to the table; their parts will name them from firstMaterial on.
    const auto firstMaterial = static_cast<u32>(impl.materials.size());
    std::vector<GpuMaterial> materials = impl.materials;
    std::vector<GpuMaterialInfo> infos = impl.infos;
    for (const assets::Material& material : asset.materials)
    {
        materials.push_back(convertMaterial(material, textures));
    }
    addInfos(asset, infos);

    // Meshes: a vertex and an index buffer each.
    std::vector<GpuMesh> meshes;
    meshes.reserve(asset.meshes.size());
    for (const assets::SceneMesh& source : asset.meshes)
    {
        GpuMesh mesh;
        if (hasTriangles(source))
        {
            mesh.vertices = createBufferWith(device, std::as_bytes(std::span(source.vertices)), false,
                                             source.name + " vertices", created);
            mesh.indices = createBufferWith(device, std::as_bytes(std::span(source.indices)), true,
                                            source.name + " indices", created);
            if (!mesh.vertices || !mesh.indices)
            {
                return fail();
            }
            mesh.parts = convertParts(source, firstMaterial, asset.materials.size());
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
    impl.materialsInBuffer = static_cast<u32>(materials.size());
    // One that is on its way does not have the new materials.
    device.destroyBuffer(std::exchange(impl.nextMaterialBuffer, {}));
    impl.materialsChanged = false;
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
    impl.endTextures(impl.nextTextures, true);
    impl.endTextures(impl.unnamedTextures, true);
    logDebug("On the GPU: meshes {} to {}, {} materials, {} textures", firstMesh, impl.meshes.size(),
             impl.materials.size(), impl.textures.size());
    return firstMesh;
}

LoadingAsset GpuAssets::beginAsset(const assets::SceneAsset& asset)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    LoadingAssetState state;
    state.id = impl.nextLoadingId++;
    state.firstMesh = static_cast<u32>(impl.meshes.size());
    state.meshCount = static_cast<u32>(asset.meshes.size());
    state.firstMaterial = static_cast<u32>(impl.materials.size());
    state.materials = asset.materials;
    state.textures.assign(asset.images.size(), kNoTexture);
    state.awaited = static_cast<u32>(asset.meshes.size() + asset.images.size());

    impl.meshes.resize(impl.meshes.size() + asset.meshes.size());
    for (const assets::Material& material : asset.materials)
    {
        impl.materials.push_back(convertMaterial(material, state.textures));
    }
    addInfos(asset, impl.infos);
    impl.materialsChanged = true;
    impl.progress.total += state.awaited;
    const LoadingAsset loading{state.id, state.firstMesh};
    if (state.awaited > 0)
    {
        impl.loading.push_back(std::move(state));
    }
    return loading;
}

void GpuAssets::addMesh(u32 asset, u32 index, std::shared_ptr<const assets::SceneMesh> mesh)
{
    KAY_ASSERT(m_impl != nullptr);
    const LoadingAssetState* const state = m_impl->findLoading(asset);
    KAY_ASSERT_MSG(state != nullptr && index < state->meshCount, "GpuAssets::addMesh: nobody waits for it");
    const bool given = mesh != nullptr;
    const u64 bytes = given ? geometryBytes(*mesh) : 0;
    m_impl->addPiece(ArrivedPiece{asset, index, std::move(mesh), nullptr, bytes}, given);
}

void GpuAssets::addImage(u32 asset, u32 index, std::shared_ptr<const assets::SceneImage> image)
{
    KAY_ASSERT(m_impl != nullptr);
    const LoadingAssetState* const state = m_impl->findLoading(asset);
    KAY_ASSERT_MSG(state != nullptr && index < state->textures.size(),
                   "GpuAssets::addImage: nobody waits for it");
    const bool given = image != nullptr;
    const u64 bytes = given ? image->image.pixels.size() : 0;
    m_impl->addPiece(ArrivedPiece{asset, index, nullptr, std::move(image), bytes}, given);
}

void GpuAssets::update()
{
    KAY_ASSERT(m_impl != nullptr);
    if (m_impl->isIdle())
    {
        return;
    }
    KAY_PROFILE_ZONE("Update GPU assets");
    m_impl->finishPieces();
    // The table before the rest: what has just arrived is seen one frame earlier.
    m_impl->startMaterials();
    m_impl->startPieces(true);
}

void GpuAssets::waitForUploads()
{
    KAY_ASSERT(m_impl != nullptr);
    while (!m_impl->isIdle())
    {
        m_impl->startMaterials();
        m_impl->startPieces(false);
        m_impl->device->waitForUploads();
        m_impl->finishPieces();
    }
}

LoadingProgress GpuAssets::loadingProgress() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->progress;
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
    u64 bytes = m_impl->progress.waitingBytes + heapBytes(m_impl->meshes) + heapBytes(m_impl->materials) +
                heapBytes(m_impl->infos) + heapBytes(m_impl->textures);
    for (const GpuMesh& mesh : m_impl->meshes)
    {
        bytes += heapBytes(mesh.parts);
    }
    return bytes;
}

} // namespace kay::render

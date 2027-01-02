// SPDX-License-Identifier: MIT
#include "kay/game/TextureStreamer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/scene/Components.h"

namespace kay::game
{
namespace
{

constexpr u64 kMiB = 1024 * 1024;
// What the automatic budget leaves free, for what the device allocates besides: the larger of the two.
constexpr u64 kMinHeadroom = 64 * kMiB;
constexpr u64 kHeadroomFraction = 10; // a tenth
// The automatic budget stays as it is while it would change by less than this: it follows what the rest of
// the engine holds, which changes a little at every frame.
constexpr u64 kBudgetStep = 16 * kMiB;

// The images of a material, kNoIndex for those it does without.
[[nodiscard]] std::array<u32, 5> imagesOf(const assets::Material& material)
{
    return {material.baseColorTexture, material.metallicRoughnessTexture, material.normalTexture,
            material.occlusionTexture, material.emissiveTexture};
}

} // namespace

struct TextureStreamer::Eye
{
    math::Vec3 position{0.0f};
    math::Vec3 forward{0.0f};
    math::Frustum frustum;
    f32 pixels = 0.0f;       // that a meter takes at one meter from the camera
    f32 cornerCosine = 1.0f; // of the angle between `forward` and the corners of the image
    f32 nearPlane = 0.0f;
    bool wantsAll = false; // every texture whole
};

TextureStreamer::TextureStreamer(rhi::Device& device, const io::FileSystem& files, JobSystem& jobs,
                                 render::GpuAssets& assets)
    : m_device(device), m_gpu(assets), m_reader(files, jobs)
{
}

std::optional<u32> TextureStreamer::findAsset(u32 asset) const
{
    for (u32 i = 0; i < m_assets.size(); ++i)
    {
        if (m_assets[i].loading.id == asset)
        {
            return i;
        }
    }
    return std::nullopt;
}

void TextureStreamer::addScene(std::string_view folder, const assets::CookedScene& scene,
                               const render::LoadingAsset& asset)
{
    KAY_ASSERT_MSG(!findAsset(asset.id), "TextureStreamer::addScene: the asset is already there");
    KAY_ASSERT(scene.images.size() == scene.asset.images.size());
    Asset& added = m_assets.emplace_back();
    added.loading = asset;
    added.folder = folder;
    added.materials = scene.asset.materials;
    added.meshes.resize(scene.asset.meshes.size());
    for (usize i = 0; i < scene.images.size(); ++i)
    {
        Image& image = added.images.emplace_back();
        image.guid = scene.images[i];
        image.name = scene.asset.images[i].name;
    }
    const auto number = static_cast<u32>(m_assets.size() - 1);
    for (u32 i = 0; i < added.images.size(); ++i)
    {
        m_running.push_back({number, i});
        readStart({number, i});
    }
}

bool TextureStreamer::reloadImage(u32 asset, u32 index, std::function<void(bool succeeded)> done)
{
    const std::optional<u32> found = findAsset(asset);
    if (!found)
    {
        return false;
    }
    const ImageId id{*found, index};
    KAY_ASSERT_MSG(index < m_assets[*found].images.size(), "TextureStreamer: the asset has no such image");
    Image& image = imageOf(id);
    endReload(image, false); // one before this, which never got to its end
    image.reloaded = std::move(done);
    if (image.state == ImageState::Resting || image.state == ImageState::Absent)
    {
        m_running.push_back(id);
        readStart(id);
    }
    else
    {
        image.isOutdated = true;
    }
    return true;
}

void TextureStreamer::setMaterials(u32 asset, std::span<const assets::Material> materials)
{
    const std::optional<u32> found = findAsset(asset);
    if (!found)
    {
        return;
    }
    Asset& changed = m_assets[*found];
    changed.materials.assign(materials.begin(), materials.end());
    changed.parts.clear();
    changed.uses.clear();
    std::ranges::fill(changed.meshes, Mesh{});
    m_planIsOld = true;
}

void TextureStreamer::endReload(Image& image, bool succeeded)
{
    if (image.reloaded)
    {
        std::exchange(image.reloaded, nullptr)(succeeded);
    }
}

void TextureStreamer::readStart(const ImageId& id)
{
    Image& image = imageOf(id);
    image.state = ImageState::ReadingStart;
    image.isOutdated = false;
    m_planIsOld = true;
    assets::streamCookedImageStart(
        m_reader, m_assets[id.asset].folder, image.guid, image.name,
        [this, id](std::shared_ptr<const assets::CookedImageStart> start)
        {
            Image& read = imageOf(id);
            if (start != nullptr)
            {
                read.layout = start->layout;
                read.tail = start->level;
            }
            read.replaced = m_gpu.imageTexture(m_assets[id.asset].loading.id, id.image);
            read.state = ImageState::StartingUp;
            // With nullptr too: nobody waits for it any more, and the one that is there stays.
            m_gpu.addImage(m_assets[id.asset].loading.id, id.image,
                           start != nullptr ? std::shared_ptr<const assets::SceneImage>(start, &start->image)
                                            : nullptr);
        });
}

void TextureStreamer::readLevels(const ImageId& id, u32 level)
{
    Image& image = imageOf(id);
    KAY_ASSERT(image.state == ImageState::Resting);
    image.state = ImageState::ReadingLevels;
    m_running.push_back(id);
    assets::streamCookedImageLevels(
        m_reader, m_assets[id.asset].folder, image.guid, image.name, image.layout, level,
        [this, id](std::shared_ptr<const assets::SceneImage> levels)
        {
            Image& read = imageOf(id);
            const u32 asset = m_assets[id.asset].loading.id;
            read.replaced = m_gpu.imageTexture(asset, id.image);
            read.state = ImageState::Changing;
            read.isUnreadable = levels == nullptr;
            if (levels != nullptr) // otherwise checkArrival finds the same texture
            {
                m_gpu.streamImage(asset, id.image, std::move(levels));
            }
        });
}

void TextureStreamer::checkArrival(const ImageId& id)
{
    Image& image = imageOf(id);
    const u32 asset = m_assets[id.asset].loading.id;
    if ((image.state != ImageState::StartingUp && image.state != ImageState::Changing) ||
        m_gpu.isImageArriving(asset, id.image))
    {
        return;
    }
    const bool succeeded = m_gpu.imageTexture(asset, id.image) != image.replaced;
    if (image.state == ImageState::Changing)
    {
        m_residency.finished(*image.texture, succeeded            ? render::TextureLoad::Done
                                             : image.isUnreadable ? render::TextureLoad::Unreadable
                                                                  : render::TextureLoad::NoMemory);
        image.state = ImageState::Resting;
    }
    else if (succeeded)
    {
        render::StreamedTextureDesc desc;
        desc.width = image.layout.width;
        desc.height = image.layout.height;
        desc.levelCount = static_cast<u32>(image.layout.ends.size());
        desc.format = image.layout.format;
        desc.tail = image.tail;
        if (image.texture)
        {
            m_residency.replace(*image.texture, desc);
        }
        else
        {
            image.texture = m_residency.add(desc);
            m_textures.push_back(id);
        }
        image.state = ImageState::Resting;
    }
    else
    {
        image.state = image.texture ? ImageState::Resting : ImageState::Absent;
    }
    m_planIsOld = true;
    if (image.isOutdated)
    {
        readStart(id);
        return;
    }
    if (image.reloaded)
    {
        endReload(image, succeeded);
    }
}

void TextureStreamer::update()
{
    if (m_running.empty())
    {
        return;
    }
    KAY_PROFILE_ZONE("Update textures");
    m_reader.update();
    m_gpu.update();
    for (usize i = 0; i < m_running.size(); ++i) // the functions of the program may add some
    {
        checkArrival(ImageId(m_running[i]));
    }
    std::erase_if(m_running,
                  [this](const ImageId& id)
                  {
                      const ImageState state = imageOf(id).state;
                      return state == ImageState::Resting || state == ImageState::Absent;
                  });
}

std::span<const TextureStreamer::Part> TextureStreamer::partsOf(Asset& asset, u32 mesh)
{
    Mesh& known = asset.meshes[mesh];
    if (!known.known)
    {
        const render::GpuMesh& gpu = m_gpu.mesh(asset.loading.firstMesh + mesh);
        if (gpu.parts.empty())
        {
            return {}; // not there yet, or without triangles
        }
        known.known = true;
        known.firstPart = static_cast<u32>(asset.parts.size());
        known.partCount = static_cast<u32>(gpu.parts.size());
        for (const render::GpuMeshPart& source : gpu.parts)
        {
            Part& part = asset.parts.emplace_back();
            part.bounds = source.bounds;
            part.firstUse = static_cast<u32>(asset.uses.size());
            // Material 0 is glTF's default one, and has no textures.
            if (source.material >= asset.loading.firstMaterial &&
                source.material - asset.loading.firstMaterial < asset.materials.size())
            {
                for (const u32 image :
                     imagesOf(asset.materials[source.material - asset.loading.firstMaterial]))
                {
                    const auto added = std::span(asset.uses).subspan(part.firstUse);
                    if (image < asset.images.size() &&
                        std::ranges::none_of(added, [image](const Use& use) { return use.image == image; }))
                    {
                        asset.uses.push_back({image, source.uvDensity});
                    }
                }
            }
            part.useCount = static_cast<u32>(asset.uses.size()) - part.firstUse;
        }
    }
    return std::span(asset.parts).subspan(known.firstPart, known.partCount);
}

void TextureStreamer::look(scene::Entity entity, const scene::MeshInstance& instance,
                           const scene::Scene& scene, const Eye& eye, const scene::VisibleCells* visible)
{
    const auto owner =
        std::ranges::find_if(m_assets,
                             [&instance](const Asset& asset)
                             {
                                 return instance.mesh() >= asset.loading.firstMesh &&
                                        instance.mesh() - asset.loading.firstMesh < asset.meshes.size();
                             });
    const auto* const place = scene.world().get<scene::WorldTransform>(entity);
    if (owner == m_assets.end() || place == nullptr)
    {
        return;
    }
    const std::span<const Part> parts = partsOf(*owner, instance.mesh() - owner->loading.firstMesh);
    if (parts.empty())
    {
        return;
    }
    const math::Mat4& world = place->matrix();
    const std::array<f32, 3> scales = {glm::length(math::Vec3(world[0])), glm::length(math::Vec3(world[1])),
                                       glm::length(math::Vec3(world[2]))};
    const auto [smallest, largest] = std::ranges::minmax(scales);
    if (!(smallest > 0.0f))
    {
        return; // flat, and nobody sees it
    }
    const bool isSeen =
        (visible == nullptr || visible->isVisible(instance.cells())) &&
        (instance.bounds().isEmpty() || eye.frustum.intersects(math::transform(world, instance.bounds())));
    // The distances in the space of the mesh, where the boxes are smallest. With a scale that is not the same
    // along the three axes, those that make the objects nearer and larger.
    const auto position = math::Vec3(glm::inverse(world) * math::Vec4(eye.position, 1.0f));
    for (const Part& part : parts)
    {
        f32 depth = eye.nearPlane;
        if (!part.bounds.isEmpty())
        {
            const math::Vec3 nearest = glm::clamp(position, part.bounds.min, part.bounds.max);
            const f32 distance = glm::distance(nearest, position) * smallest;
            // The size on the screen follows the distance along the view, which at the corners of the image
            // is shorter than the true one; that of the box may be longer than this.
            const auto center = math::Vec3(world * math::Vec4(part.bounds.center(), 1.0f));
            const math::Vec3 half = part.bounds.size() * 0.5f;
            const f32 along = glm::dot(center - eye.position, eye.forward) -
                              std::abs(glm::dot(math::Vec3(world[0]), eye.forward)) * half.x -
                              std::abs(glm::dot(math::Vec3(world[1]), eye.forward)) * half.y -
                              std::abs(glm::dot(math::Vec3(world[2]), eye.forward)) * half.z;
            depth = std::max({depth, distance * eye.cornerCosine, along});
        }
        for (const Use& use : std::span(owner->uses).subspan(part.firstUse, part.useCount))
        {
            const std::optional<u32> texture = owner->images[use.image].texture;
            if (texture)
            {
                const f32 side = eye.wantsAll || !(use.density > 0.0f)
                                     ? std::numeric_limits<f32>::infinity()
                                     : eye.pixels * largest / (use.density * depth);
                m_residency.want(*texture, side, isSeen || eye.wantsAll);
            }
        }
    }
}

render::TextureLimits TextureStreamer::limits(const render::RenderSettings& settings)
{
    render::TextureLimits limits;
    limits.maxSide = settings.textureMaxSize;
    if (!settings.textureStreaming)
    {
        limits.budgetBytes = std::numeric_limits<u64>::max();
    }
    else if (settings.textureBudgetMiB > 0)
    {
        limits.budgetBytes = u64{settings.textureBudgetMiB} * kMiB;
    }
    else
    {
        const rhi::MemoryStats memory = m_device.memoryStats();
        // What everything else takes: the targets, the meshes, the lightmaps.
        const u64 others =
            memory.videoMemoryUsed - std::min(memory.videoMemoryUsed, m_residency.committedBytes());
        const u64 kept = others + std::max(kMinHeadroom, memory.videoMemoryBudget / kHeadroomFraction);
        const u64 budget = memory.videoMemoryBudget - std::min(memory.videoMemoryBudget, kept);
        const u64 change = std::max(budget, m_automaticBudget) - std::min(budget, m_automaticBudget);
        if (change >= kBudgetStep || budget == 0)
        {
            m_automaticBudget = budget;
        }
        limits.budgetBytes = m_automaticBudget;
    }
    return limits;
}

void TextureStreamer::follow(const scene::Scene& scene, const render::RenderCamera& camera, u32 height,
                             const render::RenderSettings& settings, const scene::VisibleCells* visible)
{
    const f64 seconds = m_clock.elapsedSeconds();
    if (m_residency.count() == 0)
    {
        m_planIsOld = false; // nothing to plan for: a scene without textures, or none that can be read
        return;
    }
    if (m_nextObject == 0 && seconds < m_nextLook)
    {
        return;
    }
    KAY_PROFILE_ZONE("Follow textures");
    if (m_nextObject == 0)
    {
        m_nextLook = seconds + kSecondsBetweenPlans;
    }
    Eye eye;
    eye.position = camera.position;
    eye.forward = -math::Vec3(camera.view[0][2], camera.view[1][2], camera.view[2][2]);
    eye.frustum = math::Frustum::fromViewProjection(camera.projection * camera.view);
    eye.pixels = 0.5f * static_cast<f32>(height) * std::abs(camera.projection[1][1]);
    const f32 x = 1.0f / camera.projection[0][0];
    const f32 y = 1.0f / camera.projection[1][1];
    eye.cornerCosine = 1.0f / std::sqrt(1.0f + x * x + y * y);
    eye.nearPlane = camera.nearPlane;
    eye.wantsAll = !settings.textureStreaming;

    const auto& instances = scene.world().store<scene::MeshInstance>();
    const u32 end = std::min(instances.size(), m_nextObject + kObjectsPerFrame);
    for (u32 i = m_nextObject; i < end; ++i)
    {
        look(instances.entities()[i], instances.values()[i], scene, eye, visible);
    }
    m_nextObject = end;
    if (end < instances.size())
    {
        return;
    }
    m_nextObject = 0;
    const std::span<const render::TextureChange> changes = m_residency.plan(limits(settings), seconds);
    m_planIsOld = !changes.empty();
    for (const render::TextureChange& change : changes)
    {
        readLevels(m_textures[change.texture], change.level);
    }
}

bool TextureStreamer::isSettled() const
{
    return m_running.empty() && !m_planIsOld;
}

std::optional<u32> TextureStreamer::residentLevel(u32 asset, u32 index) const
{
    const std::optional<u32> found = findAsset(asset);
    KAY_ASSERT_MSG(found && index < m_assets[*found].images.size(),
                   "TextureStreamer: no image has this number");
    const std::optional<u32> texture = m_assets[*found].images[index].texture;
    return texture ? std::optional(m_residency.residentLevel(*texture)) : std::nullopt;
}

} // namespace kay::game

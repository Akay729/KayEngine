// SPDX-License-Identifier: MIT
#include "kay/render/GpuReflections.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "kay/assets/Image.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/math/Bounds.h"
#include "kay/math/Cubemap.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{
namespace
{

// A fade shorter than this is as good as none, and has an inverse.
constexpr f32 kMinFade = 1e-3f;

// The probes of one begin, the smallest first.
struct ReflectionSet
{
    std::vector<assets::ReflectionProbe> probes; // as begin got them
    std::vector<rhi::TextureHandle> textures;    // for each of them
    std::vector<bool> given;
    std::vector<rhi::UploadTicket> uploads;
    std::vector<GpuReflectionProbe> sorted;
    std::vector<math::Aabb> bounds; // of `sorted`, where they still give something
};

[[nodiscard]] GpuReflectionProbe gpuProbe(const assets::ReflectionProbe& probe, u32 texture)
{
    const math::Mat3 axes = glm::mat3_cast(probe.rotation);
    GpuReflectionProbe out;
    out.axisX = axes[0];
    out.axisY = axes[1];
    out.axisZ = axes[2];
    out.center = probe.center;
    out.halfSize = probe.halfSize;
    out.position = probe.position;
    out.fade = std::max(probe.fade, kMinFade);
    out.inverseLuminance = probe.luminance > 0.0f ? 1.0f / probe.luminance : 0.0f;
    out.lastLevel = static_cast<f32>(assets::reflectionLevelCount(probe.side) - 1);
    out.texture = texture;
    return out;
}

[[nodiscard]] math::Aabb reachOf(const assets::ReflectionProbe& probe)
{
    const math::Mat3 axes = glm::mat3_cast(probe.rotation);
    const math::Vec3 half = glm::abs(axes[0]) * probe.halfSize.x + glm::abs(axes[1]) * probe.halfSize.y +
                            glm::abs(axes[2]) * probe.halfSize.z + probe.fade;
    return {probe.center - half, probe.center + half};
}

[[nodiscard]] f32 volumeOf(const assets::ReflectionProbe& probe)
{
    return probe.halfSize.x * probe.halfSize.y * probe.halfSize.z;
}

[[nodiscard]] f32 distanceTo(const math::Aabb& box, const math::Vec3& point)
{
    return glm::length(glm::max(glm::max(box.min - point, point - box.max), math::Vec3(0.0f)));
}

} // namespace

struct GpuReflections::Impl
{
    rhi::Device* device = nullptr;
    ReflectionSet current;
    std::unique_ptr<ReflectionSet> next; // while some are loading
    u32 loading = 0;                     // the number of the last begin

    void destroy(ReflectionSet& set)
    {
        for (const rhi::TextureHandle texture : set.textures)
        {
            device->destroyTexture(texture); // invalid handles are ignored
        }
        set = {};
    }

    void giveUp()
    {
        if (next)
        {
            destroy(*next);
            next.reset();
        }
    }

    // The cubemaps of `next`, still without texels, and its table; false (logged) when one cannot be created.
    [[nodiscard]] bool fill(const assets::ReflectionProbes& probes)
    {
        ReflectionSet& set = *next;
        set.probes = probes.probes;
        set.given.resize(set.probes.size());
        std::vector<u32> order;
        for (const assets::ReflectionProbe& probe : set.probes)
        {
            rhi::TextureDesc desc;
            desc.width = probe.side;
            desc.height = probe.side;
            desc.mipLevels = assets::reflectionLevelCount(probe.side);
            desc.format = rhi::Format::Bc6hUfloat;
            desc.cube = true;
            desc.debugName = std::format("Reflection probe {}", set.textures.size());
            order.push_back(static_cast<u32>(set.textures.size()));
            set.textures.push_back(device->createTexture(desc));
            if (!set.textures.back())
            {
                return false; // createTexture has logged why
            }
        }
        std::ranges::stable_sort(order, {}, [&set](u32 index) { return volumeOf(set.probes[index]); });
        for (const u32 index : order)
        {
            set.sorted.push_back(gpuProbe(set.probes[index], device->textureIndex(set.textures[index])));
            set.bounds.push_back(reachOf(set.probes[index]));
        }
        return true;
    }

    [[nodiscard]] bool isComplete(const ReflectionSet& set) const
    {
        return std::ranges::all_of(set.given, [](bool given) { return given; }) &&
               std::ranges::all_of(set.uploads, [this](const rhi::UploadTicket& ticket)
                                   { return device->isUploadComplete(ticket); });
    }
};

GpuReflections::GpuReflections(rhi::Device& device) : m_impl(std::make_unique<Impl>())
{
    m_impl->device = &device;
}

GpuReflections::~GpuReflections()
{
    if (m_impl != nullptr)
    {
        m_impl->giveUp();
        m_impl->destroy(m_impl->current);
    }
}

GpuReflections::GpuReflections(GpuReflections&& other) noexcept = default;

GpuReflections& GpuReflections::operator=(GpuReflections&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            m_impl->giveUp();
            m_impl->destroy(m_impl->current);
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

u32 GpuReflections::begin(const assets::ReflectionProbes& probes)
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(assets::findProblem(probes).empty(), "GpuReflections::begin: {}",
                   assets::findProblem(probes));
    Impl& impl = *m_impl;
    impl.giveUp();
    impl.next = std::make_unique<ReflectionSet>();
    if (!impl.fill(probes))
    {
        logError("The reflection probes could not be loaded on the GPU: see above");
        impl.giveUp();
    }
    return ++impl.loading;
}

void GpuReflections::setImage(u32 loading, u32 probe, std::shared_ptr<const assets::Image> image)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    if (loading != impl.loading || !impl.next)
    {
        return; // of probes that nobody waits for anymore
    }
    ReflectionSet& set = *impl.next;
    KAY_ASSERT_MSG(probe < set.probes.size(), "GpuReflections::setImage: there is no probe {}", probe);
    KAY_ASSERT_MSG(!set.given[probe], "GpuReflections::setImage: an image comes once");
    if (image == nullptr)
    {
        logError("The reflection probes are not used: the image of number {} could not be read", probe);
        impl.giveUp();
        return;
    }
    const u32 side = set.probes[probe].side;
    const u32 levelCount = assets::reflectionLevelCount(side);
    if (image->format != assets::PixelFormat::Bc6h || image->levels.size() != levelCount ||
        image->width != side || image->height != side * math::kCubeFaceCount)
    {
        logError(
            "The reflection probes are not used: the image of number {} is {} x {} in {} with {} levels, "
            "and should be {} x {} in {} with {}",
            probe, image->width, image->height, toString(image->format), image->levels.size(), side,
            side * math::kCubeFaceCount, toString(assets::PixelFormat::Bc6h), levelCount);
        impl.giveUp();
        return;
    }
    std::vector<std::span<const std::byte>> levels;
    for (u32 level = 0; level < levelCount; ++level)
    {
        levels.push_back(image->levelPixels(level));
    }
    set.uploads.push_back(impl.device->uploadTextureAsync(set.textures[probe], levels, image));
    if (!set.uploads.back().isValid())
    {
        logError("The reflection probes could not be loaded on the GPU: see above");
        impl.giveUp();
        return;
    }
    set.given[probe] = true;
}

void GpuReflections::update()
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    if (!impl.next || !impl.isComplete(*impl.next))
    {
        return;
    }
    impl.destroy(impl.current); // the frames in flight may still read them
    impl.current = std::move(*impl.next);
    impl.next.reset();
}

void GpuReflections::waitForUploads()
{
    KAY_ASSERT(m_impl != nullptr);
    m_impl->device->waitForUploads();
    update();
}

bool GpuReflections::isLoading() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->next != nullptr;
}

bool GpuReflections::isEmpty() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->current.sorted.empty();
}

u32 GpuReflections::writeVisible(const math::Frustum& frustum, const math::Vec3& eye,
                                 std::span<std::byte> out) const
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT(out.size() >= kMaxVisible * sizeof(GpuReflectionProbe));
    const ReflectionSet& set = m_impl->current;
    // The nearest ones. They stay in the order of `sorted`: a nearer one goes at the end, in the room that
    // the farthest leaves.
    struct Visible
    {
        f32 distance = 0.0f;
        u32 index = 0; // into `sorted`
    };
    std::array<Visible, kMaxVisible> visible;
    u32 count = 0;
    const auto isNearer = [](const Visible& a, const Visible& b)
    {
        return a.distance < b.distance;
    };
    for (u32 index = 0; index < set.sorted.size(); ++index)
    {
        if (!frustum.intersects(set.bounds[index]))
        {
            continue;
        }
        const Visible found{distanceTo(set.bounds[index], eye), index};
        if (count < kMaxVisible)
        {
            visible[count++] = found;
            continue;
        }
        const auto farthest = std::ranges::max_element(visible, isNearer);
        if (isNearer(found, *farthest))
        {
            std::move(farthest + 1, visible.end(), farthest);
            visible.back() = found;
        }
    }
    for (u32 i = 0; i < count; ++i)
    {
        std::memcpy(out.data() + usize{i} * sizeof(GpuReflectionProbe), &set.sorted[visible[i].index],
                    sizeof(GpuReflectionProbe));
    }
    return count;
}

} // namespace kay::render

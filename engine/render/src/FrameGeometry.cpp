// SPDX-License-Identifier: MIT
#include "kay/render/FrameGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "FrameUploadBuffer.h"
#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"
#include "kay/rhi/Buffer.h"

namespace kay::render
{
namespace
{

constexpr std::array<rhi::CullMode, 3> kCullModes = {rhi::CullMode::Back, rhi::CullMode::Front,
                                                     rhi::CullMode::None};
static_assert(kCullModes.size() * 2 == kPartVariantCount);

// The buffer of a frame starts with room for this many instances, and doubles when needed.
constexpr u64 kMinInstanceBufferSize = 64 * sizeof(GpuInstance);

[[nodiscard]] rhi::BufferDesc instanceBufferDesc()
{
    rhi::BufferDesc desc;
    desc.size = kMinInstanceBufferSize;
    desc.debugName = "Instances";
    return desc;
}

// The most that `world` stretches a vector.
[[nodiscard]] f32 largestScale(const math::Mat4& world)
{
    const math::Mat3 axes(world);
    return std::sqrt(
        std::max({glm::dot(axes[0], axes[0]), glm::dot(axes[1], axes[1]), glm::dot(axes[2], axes[2])}));
}

// The distance of `position` from the nearest point of `bounds`; 0 inside it.
[[nodiscard]] f32 distanceFrom(const math::Aabb& bounds, const math::Vec3& position)
{
    return glm::distance(position, glm::clamp(position, bounds.min, bounds.max));
}

} // namespace

DetailView DetailView::of(const math::Vec3& position, const math::Mat4& projection, u32 imageHeight,
                          f32 maxError)
{
    return DetailView{position, 0.5f * static_cast<f32>(imageHeight) * std::abs(projection[1][1]), maxError};
}

PartVariant PartVariant::fromIndex(u32 index)
{
    KAY_ASSERT_MSG(index < kPartVariantCount, "PartVariant::fromIndex: there is no variant with this number");
    return PartVariant{kCullModes[index / 2], index % 2 != 0};
}

u32 PartVariant::index() const
{
    const auto cull = std::find(kCullModes.begin(), kCullModes.end(), cullMode) - kCullModes.begin();
    return static_cast<u32>(cull) * 2 + (masked ? 1u : 0u);
}

struct FrameGeometry::Impl
{
    explicit Impl(rhi::Device& owner) : device(&owner), instanceBuffer(owner, instanceBufferDesc()) {}

    rhi::Device* device = nullptr;
    FrameUploadBuffer instanceBuffer;
    // About the last update.
    std::vector<FramePart> parts;
    usize opaqueCount = 0; // the parts before the transparent ones
    u64 instanceData = 0;
    u64 ambientLightData = 0;
    u32 skipped = 0;
    std::vector<FramePart> inViewOrder; // update's working memory

    // Copies inViewOrder into parts, those of each variant next to each other and the transparent ones last.
    void groupByVariant()
    {
        const auto groupOf = [](const FramePart& part)
        {
            return part.transparent ? kPartVariantCount : part.variant;
        };
        std::array<u32, kPartVariantCount + 1> next{}; // where the next part of each group goes
        for (const FramePart& part : inViewOrder)
        {
            for (u32 after = groupOf(part) + 1; after < next.size(); ++after)
            {
                ++next[after];
            }
        }
        opaqueCount = next[kPartVariantCount];
        parts.resize(inViewOrder.size());
        for (const FramePart& part : inViewOrder)
        {
            parts[next[groupOf(part)]++] = part;
        }
    }
};

FrameGeometry::FrameGeometry(rhi::Device& device) : m_impl(std::make_unique<Impl>(device)) {}

FrameGeometry::~FrameGeometry() = default;

FrameGeometry::FrameGeometry(FrameGeometry&& other) noexcept = default;

FrameGeometry& FrameGeometry::operator=(FrameGeometry&& other) noexcept = default;

bool FrameGeometry::update(const RenderView& view, const GpuAssets& assets, const GpuLightmaps* lightmaps,
                           bool ambientLights)
{
    KAY_PROFILE_ZONE("Frame geometry");
    KAY_ASSERT_MSG(m_impl != nullptr, "FrameGeometry::update on a moved-from object");
    Impl& impl = *m_impl;
    impl.parts.clear();
    impl.opaqueCount = 0;
    impl.inViewOrder.clear();
    impl.instanceData = 0;
    impl.ambientLightData = 0;
    impl.skipped = 0;
    if (view.instances.empty())
    {
        return true;
    }
    // The ambient lights go after the instances, the one that is no light first.
    const u64 instanceBytes = view.instances.size() * sizeof(GpuInstance);
    const usize lightCount = ambientLights && !view.ambientLights.empty() ? view.ambientLights.size() + 1 : 0;
    const rhi::BufferHandle buffer =
        impl.instanceBuffer.take(instanceBytes + lightCount * sizeof(GpuAmbientLight));
    if (!buffer)
    {
        return false; // the device has logged why
    }
    const std::span<std::byte> memory = impl.device->mappedMemory(buffer);
    impl.instanceData = impl.device->bufferAddress(buffer);
    impl.ambientLightData = impl.instanceData + (lightCount > 0 ? instanceBytes : 0);
    for (usize i = 0; i < lightCount; ++i)
    {
        GpuAmbientLight light;
        if (i > 0)
        {
            // What a matte surface makes of its illuminance: the luminance of a light that is the same all
            // around it.
            math::SphericalHarmonics luminance = view.ambientLights[i - 1];
            luminance *= 1.0f / math::kPi;
            light.coefficients = luminance.coefficients;
        }
        std::memcpy(memory.data() + instanceBytes + i * sizeof(GpuAmbientLight), &light, sizeof(light));
    }

    for (usize i = 0; i < view.instances.size(); ++i)
    {
        const RenderInstance& instance = view.instances[i];
        GpuInstance data;
        data.worldFromObject = instance.world;
        data.normalFromObject = math::normalMatrix(instance.world);
        data.previousWorldFromObject = instance.previousWorld.value_or(instance.world);
        std::memcpy(memory.data() + i * sizeof(GpuInstance), &data, sizeof(GpuInstance));

        if (instance.mesh >= assets.meshCount())
        {
            ++impl.skipped;
            continue;
        }
        const GpuMesh& mesh = assets.mesh(instance.mesh);
        FramePart part;
        part.instance = static_cast<u32>(i);
        part.mesh = instance.mesh;
        part.mirrored = glm::determinant(math::Mat3(instance.world)) < 0.0f;
        part.moving = instance.previousWorld.has_value() && *instance.previousWorld != instance.world;
        part.shadowOnly = instance.shadowOnly;
        part.castsShadow = instance.castsShadow;
        part.lightmap = lightmaps != nullptr && mesh.lightmapUvs ? lightmaps->find(instance.lightmap) : 0;
        KAY_ASSERT_MSG(instance.ambientLight <= view.ambientLights.size(),
                       "RenderInstance::ambientLight: there is no light {} in the view",
                       instance.ambientLight);
        part.ambientLight = lightCount > 0 ? instance.ambientLight : 0;
        part.scale = largestScale(instance.world);
        for (usize index = 0; index < mesh.parts.size(); ++index)
        {
            const GpuMeshPart& source = mesh.parts[index];
            const GpuMaterialInfo& material = assets.materialInfo(source.material);
            PartVariant variant;
            variant.masked = material.alphaMode != assets::AlphaMode::Opaque;
            // Nobody sees the inside of an opaque solid, even when its material is double-sided. Through the
            // holes of a mask, or through a glass, one does.
            const bool bothSides = material.doubleSided && (variant.masked || !source.closed);
            variant.cullMode = bothSides       ? rhi::CullMode::None
                               : part.mirrored ? rhi::CullMode::Front
                                               : rhi::CullMode::Back;
            part.variant = variant.index();
            part.transparent = material.alphaMode == assets::AlphaMode::Blend;
            if (part.transparent)
            {
                // std::max also turns into 0 the NaN of a mesh without a box, which cannot be sorted.
                const math::Vec3 center = math::transform(instance.world, mesh.bounds).center();
                part.cameraDistance = std::max(0.0f, glm::distance(view.camera.position, center));
            }
            part.part = static_cast<u32>(index);
            part.bounds = math::transform(instance.world, source.bounds);
            impl.inViewOrder.push_back(part);
        }
    }
    impl.groupByVariant();
    if (impl.skipped > 0)
    {
        logDebug("{} instances name a mesh that is not on the GPU: skipped", impl.skipped);
    }
    return true;
}

std::span<const FramePart> FrameGeometry::parts() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->parts;
}

u64 FrameGeometry::instanceData() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->instanceData;
}

u64 FrameGeometry::ambientLightData() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->ambientLightData;
}

u32 FrameGeometry::skippedInstances() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->skipped;
}

u64 FrameGeometry::systemMemoryBytes() const
{
    KAY_ASSERT(m_impl != nullptr);
    return heapBytes(m_impl->parts) + heapBytes(m_impl->inViewOrder);
}

void FrameGeometry::partsInside(const GpuAssets& assets, const std::optional<math::Frustum>& frustum,
                                const std::optional<DetailView>& detail, VisibleParts& visible,
                                PartGroup group) const
{
    KAY_PROFILE_ZONE("Frustum culling");
    KAY_ASSERT(m_impl != nullptr);
    visible.parts.clear();
    visible.culledCount = 0;
    visible.triangleCount = 0;
    const usize first = group == PartGroup::Transparent ? m_impl->opaqueCount : 0;
    const usize end = group == PartGroup::Opaque ? m_impl->opaqueCount : m_impl->parts.size();
    for (usize i = first; i < end; ++i)
    {
        const FramePart& part = m_impl->parts[i];
        const bool outside = frustum && !part.bounds.isEmpty() && !frustum->intersects(part.bounds);
        const bool left = group == PartGroup::Shadow ? !part.castsShadow : part.shadowOnly;
        if (outside || left)
        {
            ++visible.culledCount;
            continue;
        }
        const GpuMeshPart& source = assets.mesh(part.mesh).parts[part.part];
        VisiblePart& chosen = visible.parts.emplace_back(
            VisiblePart{static_cast<u32>(i), source.firstIndex, source.indexCount});
        if (detail && source.lodCount > 0 && !part.bounds.isEmpty())
        {
            // The largest error allowed, in meters of the mesh. The errors grow with the levels.
            const f32 allowed = detail->maxError * distanceFrom(part.bounds, detail->position) /
                                std::max(detail->pixelsPerMeter * part.scale, 1e-6f);
            for (const assets::MeshLod& level : source.levelsOfDetail())
            {
                if (level.error > allowed)
                {
                    break;
                }
                chosen.firstIndex = level.firstIndex;
                chosen.indexCount = level.indexCount;
            }
        }
        visible.triangleCount += chosen.indexCount / 3;
    }
}

} // namespace kay::render

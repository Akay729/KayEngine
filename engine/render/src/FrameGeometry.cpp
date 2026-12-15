// SPDX-License-Identifier: MIT
#include "kay/render/FrameGeometry.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/math/Math.h"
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

} // namespace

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
    struct FrameBuffer
    {
        rhi::BufferHandle buffer;
        u64 size = 0;
    };

    rhi::Device* device = nullptr;
    // Each frame in flight has its buffer of instances.
    std::array<FrameBuffer, rhi::kFramesInFlight> buffers{};
    u32 nextBuffer = 0;
    // About the last update.
    std::vector<FramePart> parts;
    u64 instanceData = 0;
    u32 skipped = 0;
    std::vector<FramePart> inViewOrder; // update's working memory

    void destroy()
    {
        for (FrameBuffer& frame : buffers)
        {
            device->destroyBuffer(frame.buffer);
            frame = FrameBuffer{};
        }
    }

    // This frame's buffer, with room for `bytes`; nullptr (logged) when it cannot be created.
    [[nodiscard]] const FrameBuffer* takeBuffer(u64 bytes)
    {
        FrameBuffer& frame = buffers[nextBuffer];
        nextBuffer = (nextBuffer + 1) % rhi::kFramesInFlight;
        if (frame.size < bytes)
        {
            device->destroyBuffer(frame.buffer);
            frame = FrameBuffer{};
            rhi::BufferDesc desc;
            desc.size = std::max(kMinInstanceBufferSize, std::bit_ceil(bytes));
            desc.memory = rhi::MemoryType::Upload;
            desc.debugName = "Instances";
            frame.buffer = device->createBuffer(desc);
            if (!frame.buffer)
            {
                return nullptr; // createBuffer has logged why
            }
            frame.size = desc.size;
        }
        return &frame;
    }

    // Copies inViewOrder into parts, those of each variant next to each other.
    void groupByVariant()
    {
        std::array<u32, kPartVariantCount> next{}; // where the next part of each variant goes
        for (const FramePart& part : inViewOrder)
        {
            for (u32 after = part.variant + 1; after < kPartVariantCount; ++after)
            {
                ++next[after];
            }
        }
        parts.resize(inViewOrder.size());
        for (const FramePart& part : inViewOrder)
        {
            parts[next[part.variant]++] = part;
        }
    }
};

FrameGeometry::FrameGeometry(rhi::Device& device) : m_impl(std::make_unique<Impl>())
{
    m_impl->device = &device;
}

FrameGeometry::~FrameGeometry()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

FrameGeometry::FrameGeometry(FrameGeometry&& other) noexcept = default;

FrameGeometry& FrameGeometry::operator=(FrameGeometry&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            m_impl->destroy();
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

bool FrameGeometry::update(const RenderView& view, const GpuAssets& assets)
{
    KAY_ASSERT_MSG(m_impl != nullptr, "FrameGeometry::update on a moved-from object");
    Impl& impl = *m_impl;
    impl.parts.clear();
    impl.inViewOrder.clear();
    impl.instanceData = 0;
    impl.skipped = 0;
    if (view.instances.empty())
    {
        return true;
    }
    const Impl::FrameBuffer* const frame = impl.takeBuffer(view.instances.size() * sizeof(GpuInstance));
    if (frame == nullptr)
    {
        return false;
    }
    const std::span<std::byte> memory = impl.device->mappedMemory(frame->buffer);
    impl.instanceData = impl.device->bufferAddress(frame->buffer);

    for (usize i = 0; i < view.instances.size(); ++i)
    {
        const RenderInstance& instance = view.instances[i];
        GpuInstance data;
        data.worldFromObject = instance.world;
        data.normalFromObject = math::normalMatrix(instance.world);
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
        for (usize index = 0; index < mesh.parts.size(); ++index)
        {
            const GpuMeshPart& source = mesh.parts[index];
            const GpuMaterialInfo& material = assets.materialInfo(source.material);
            PartVariant variant;
            variant.cullMode = material.doubleSided ? rhi::CullMode::None
                               : part.mirrored      ? rhi::CullMode::Front
                                                    : rhi::CullMode::Back;
            variant.masked = material.alphaMode == assets::AlphaMode::Mask;
            part.variant = variant.index();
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

u32 FrameGeometry::skippedInstances() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->skipped;
}

void FrameGeometry::partsInside(const std::optional<math::Frustum>& frustum, std::vector<u32>& visible) const
{
    KAY_ASSERT(m_impl != nullptr);
    visible.clear();
    for (usize i = 0; i < m_impl->parts.size(); ++i)
    {
        const math::Aabb& bounds = m_impl->parts[i].bounds;
        if (!frustum || bounds.isEmpty() || frustum->intersects(bounds))
        {
            visible.push_back(static_cast<u32>(i));
        }
    }
}

} // namespace kay::render

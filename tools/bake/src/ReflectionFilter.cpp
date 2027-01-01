// SPDX-License-Identifier: MIT
#include "kay/bake/ReflectionFilter.h"

#include <algorithm>
#include <array>
#include <bit>
#include <utility>

#include "kay/assets/ReflectionProbes.h"
#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/math/Cubemap.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::bake
{
namespace
{

// Of each texel: enough that the picture of a lamp makes no spots on the widest lobe.
constexpr u32 kSamples = 1024;
constexpr u32 kGroupSize = 64; // as in the shader
// A few hundredths of a second on an integrated GPU.
constexpr u32 kTexelsPerSubmit = 32768;
constexpr f32 kMaxHalf = 65504.0f;

struct GpuFilterConstants
{
    u64 texels = 0;
    u32 picture = 0;
    u32 pictureSide = 0;
    u32 side = 0;
    f32 alpha = 0.0f;
    u32 first = 0;
    u32 count = 0;
    u32 samples = kSamples;
    u32 padding = 0;
};
static_assert(sizeof(GpuFilterConstants) == 40, "must match PushConstants in reflection_filter.slang");

// What is on the GPU for one picture.
struct Resources
{
    explicit Resources(rhi::Device& owner) : device(owner) {}
    ~Resources()
    {
        device.destroyTexture(picture); // invalid handles are ignored
        device.destroyBuffer(texels);
    }
    Resources(const Resources&) = delete;
    Resources& operator=(const Resources&) = delete;

    rhi::Device& device;
    rhi::TextureHandle picture;
    rhi::BufferHandle texels;
};

// Six faces of half the side: the mean of four pixels for each.
[[nodiscard]] std::vector<math::Vec3> halved(std::span<const math::Vec3> pixels, u32 side)
{
    const u32 half = side / 2;
    std::vector<math::Vec3> result;
    result.reserve(pixels.size() / 4);
    for (u32 y = 0; y < half * math::kCubeFaceCount; ++y) // the faces are one under the other
    {
        for (u32 x = 0; x < half; ++x)
        {
            const usize first = usize{2 * y} * side + 2 * x;
            result.push_back(
                (pixels[first] + pixels[first + 1] + pixels[first + side] + pixels[first + side + 1]) *
                0.25f);
        }
    }
    return result;
}

// Uploads `pixels` and all their mipmaps as a cubemap; false after logging why.
[[nodiscard]] bool createPicture(Resources& resources, std::span<const math::Vec3> pixels, u32 side)
{
    rhi::TextureDesc desc;
    desc.width = side;
    desc.height = side;
    desc.mipLevels = static_cast<u32>(std::bit_width(side));
    desc.format = rhi::Format::Rgba16Float;
    desc.cube = true;
    desc.debugName = "Reflection picture";
    resources.picture = resources.device.createTexture(desc);
    if (!resources.picture)
    {
        return false;
    }
    std::vector<math::Vec3> level(pixels.begin(), pixels.end());
    for (u32 i = 0; i < desc.mipLevels; ++i)
    {
        std::vector<std::array<u16, 4>> halves;
        halves.reserve(level.size());
        for (const math::Vec3& pixel : level)
        {
            const math::Vec3 color = glm::clamp(pixel, math::Vec3(0.0f), math::Vec3(kMaxHalf));
            halves.push_back({math::floatToHalf(color.x), math::floatToHalf(color.y),
                              math::floatToHalf(color.z), math::floatToHalf(1.0f)});
        }
        if (!resources.device.uploadTexture(resources.picture, i, std::as_bytes(std::span(halves))))
        {
            return false;
        }
        if (i + 1 < desc.mipLevels)
        {
            level = halved(level, side >> i);
        }
    }
    return true;
}

} // namespace

f32 meanLuminance(std::span<const math::Vec3> pixels, u32 side)
{
    KAY_ASSERT(pixels.size() == usize{side} * side * math::kCubeFaceCount);
    f64 sum = 0.0;
    f64 angle = 0.0;
    for (usize i = 0; i < pixels.size(); ++i)
    {
        const auto inFace = static_cast<u32>(i % (usize{side} * side));
        const f64 texel = math::cubeTexelSolidAngle(inFace % side, inFace / side, side);
        sum += texel * static_cast<f64>(glm::dot(pixels[i], math::Vec3(0.2126f, 0.7152f, 0.0722f)));
        angle += texel;
    }
    return static_cast<f32>(sum / angle);
}

ReflectionFilter::ReflectionFilter(rhi::Device& device, rhi::PipelineHandle pipeline)
    : m_device(&device), m_pipeline(pipeline)
{
}

ReflectionFilter::~ReflectionFilter()
{
    if (m_device != nullptr)
    {
        m_device->destroyPipeline(m_pipeline);
    }
}

ReflectionFilter::ReflectionFilter(ReflectionFilter&& other) noexcept
    : m_device(std::exchange(other.m_device, nullptr)), m_pipeline(std::exchange(other.m_pipeline, {}))
{
}

ReflectionFilter& ReflectionFilter::operator=(ReflectionFilter&& other) noexcept
{
    std::swap(m_device, other.m_device);
    std::swap(m_pipeline, other.m_pipeline);
    return *this;
}

std::optional<ReflectionFilter> ReflectionFilter::create(rhi::Device& device,
                                                         std::span<const std::byte> shader)
{
    rhi::ComputePipelineDesc desc;
    desc.shader = shader;
    desc.debugName = "ReflectionFilter";
    const rhi::PipelineHandle pipeline = device.createComputePipeline(desc);
    if (!pipeline)
    {
        return std::nullopt; // logged
    }
    return ReflectionFilter(device, pipeline);
}

std::optional<std::vector<std::vector<math::Vec3>>>
ReflectionFilter::levels(std::span<const math::Vec3> pixels, u32 side)
{
    KAY_PROFILE_ZONE("Filter reflection probe");
    KAY_ASSERT(m_device != nullptr && pixels.size() == usize{side} * side * math::kCubeFaceCount);
    const u32 levelCount = assets::reflectionLevelCount(side);
    KAY_ASSERT_MSG(levelCount > 1 && std::has_single_bit(side), "ReflectionFilter: no probe has a side of {}",
                   side);
    Resources resources(*m_device);
    rhi::BufferDesc desc;
    desc.size = pixels.size_bytes() / 4; // of the second level, the largest that it computes
    desc.debugName = "ReflectionFilter texels";
    resources.texels = m_device->createBuffer(desc);
    if (!resources.texels || !createPicture(resources, pixels, side))
    {
        return std::nullopt; // the device has logged why
    }
    GpuFilterConstants constants;
    constants.texels = m_device->bufferAddress(resources.texels);
    constants.picture = m_device->textureIndex(resources.picture);
    constants.pictureSide = side;
    std::vector<std::vector<math::Vec3>> result;
    result.emplace_back(pixels.begin(), pixels.end());
    for (u32 level = 1; level < levelCount; ++level)
    {
        constants.side = side >> level;
        const f32 roughness = static_cast<f32>(level) / static_cast<f32>(levelCount - 1);
        constants.alpha = roughness * roughness;
        const u32 texelCount = constants.side * constants.side * math::kCubeFaceCount;
        for (u32 first = 0; first < texelCount; first += kTexelsPerSubmit)
        {
            constants.first = first;
            constants.count = std::min(kTexelsPerSubmit, texelCount - first);
            if (!m_device->submitImmediate(
                    [&](rhi::CommandList& commands)
                    {
                        commands.bindPipeline(m_pipeline);
                        commands.pushConstants(constants);
                        commands.dispatch((constants.count + kGroupSize - 1) / kGroupSize);
                    }))
            {
                return std::nullopt;
            }
        }
        std::vector<math::Vec3>& texels = result.emplace_back(texelCount);
        if (!m_device->readBuffer(resources.texels, 0, std::as_writable_bytes(std::span(texels))))
        {
            return std::nullopt;
        }
    }
    return result;
}

} // namespace kay::bake

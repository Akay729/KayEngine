// SPDX-License-Identifier: MIT
#include "kay/bake/Bc6hEncoder.h"

#include <algorithm>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

namespace kay::bake
{

namespace
{

constexpr u32 kGroupSize = 16; // of csEncode
constexpr u32 kBlockBytes = 16;
// For each submit: a slow GPU must not be kept busy for long, or the system takes it away from the program.
constexpr u32 kBlocksPerSubmit = 8 * 1024;

// PushConstants of tools/bake/shaders/bc6h_encoder.slang.
struct GpuEncoderConstants
{
    u64 texels = 0;
    u64 blocks = 0;
    u64 decoded = 0;
    u32 width = 0;
    u32 firstBlock = 0;
    u32 blockCount = 0;
    u32 modes = 0;
    u32 unused[2] = {};
};
static_assert(sizeof(GpuEncoderConstants) == 48);

// The buffers of an image, destroyed with it.
class Buffers
{
public:
    explicit Buffers(rhi::Device& device) : m_device(device) {}
    ~Buffers()
    {
        for (const rhi::BufferHandle buffer : {texels, blocks, decoded})
        {
            m_device.destroyBuffer(buffer);
        }
    }
    Buffers(const Buffers&) = delete;
    Buffers& operator=(const Buffers&) = delete;

    rhi::BufferHandle texels;
    rhi::BufferHandle blocks;
    rhi::BufferHandle decoded;

private:
    rhi::Device& m_device;
};

} // namespace

std::optional<Bc6hEncoder> Bc6hEncoder::create(rhi::Device& device, std::span<const std::byte> shader)
{
    rhi::ComputePipelineDesc desc;
    desc.shader = shader;
    desc.entryPoint = "csEncode";
    desc.debugName = "Bc6hEncoder";
    const rhi::PipelineHandle pipeline = device.createComputePipeline(desc);
    if (!pipeline)
    {
        return std::nullopt; // the device has logged why
    }
    return Bc6hEncoder(device, pipeline);
}

Bc6hEncoder::Bc6hEncoder(rhi::Device& device, rhi::PipelineHandle pipeline)
    : m_device(&device), m_pipeline(pipeline)
{
}

Bc6hEncoder::~Bc6hEncoder()
{
    if (m_device != nullptr)
    {
        m_device->destroyPipeline(m_pipeline);
    }
}

Bc6hEncoder::Bc6hEncoder(Bc6hEncoder&& other) noexcept
    : m_device(std::exchange(other.m_device, nullptr)), m_pipeline(std::exchange(other.m_pipeline, {}))
{
}

Bc6hEncoder& Bc6hEncoder::operator=(Bc6hEncoder&& other) noexcept
{
    // What this one had goes with the other.
    std::swap(m_device, other.m_device);
    std::swap(m_pipeline, other.m_pipeline);
    return *this;
}

std::optional<Bc6hImage> Bc6hEncoder::encode(std::span<const math::Vec3> pixels, u32 width, u32 height,
                                             u32 modes)
{
    KAY_PROFILE_ZONE("Encode BC6H");
    KAY_ASSERT_MSG(width % 4 == 0 && height % 4 == 0, "Bc6hEncoder: the sides must be multiples of 4");
    KAY_ASSERT(pixels.size() == usize{width} * height);
    KAY_ASSERT_MSG((modes & kAllBc6hModes) != 0, "Bc6hEncoder: there must be a mode");
    Bc6hImage image;
    if (pixels.empty())
    {
        return image;
    }
    const u32 blockCount = width / 4 * (height / 4);
    image.blocks.resize(usize{blockCount} * kBlockBytes);
    image.decoded.resize(pixels.size());

    Buffers buffers(*m_device);
    rhi::BufferDesc desc;
    desc.size = pixels.size_bytes();
    desc.debugName = "Bc6hEncoder texels";
    buffers.texels = m_device->createBuffer(desc);
    desc.debugName = "Bc6hEncoder decoded";
    buffers.decoded = m_device->createBuffer(desc);
    desc.size = image.blocks.size();
    desc.debugName = "Bc6hEncoder blocks";
    buffers.blocks = m_device->createBuffer(desc);
    if (!buffers.texels || !buffers.blocks || !buffers.decoded ||
        !m_device->uploadBuffer(buffers.texels, 0, std::as_bytes(pixels)))
    {
        return std::nullopt; // the device has logged why
    }

    GpuEncoderConstants constants;
    constants.texels = m_device->bufferAddress(buffers.texels);
    constants.blocks = m_device->bufferAddress(buffers.blocks);
    constants.decoded = m_device->bufferAddress(buffers.decoded);
    constants.width = width;
    constants.modes = modes;
    for (u32 first = 0; first < blockCount; first += kBlocksPerSubmit)
    {
        constants.firstBlock = first;
        constants.blockCount = std::min(kBlocksPerSubmit, blockCount - first);
        if (!m_device->submitImmediate(
                [&](rhi::CommandList& commands)
                {
                    commands.bindPipeline(m_pipeline);
                    commands.pushConstants(constants);
                    commands.dispatch((constants.blockCount + kGroupSize - 1) / kGroupSize);
                }))
        {
            return std::nullopt;
        }
    }
    if (!m_device->readBuffer(buffers.blocks, 0, image.blocks) ||
        !m_device->readBuffer(buffers.decoded, 0, std::as_writable_bytes(std::span(image.decoded))))
    {
        return std::nullopt;
    }
    return image;
}

} // namespace kay::bake

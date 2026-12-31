// SPDX-License-Identifier: MIT
// Uploads that do not wait: what they write is what is read back, whatever the size and however many there
// are, while frames go on and while resources are destroyed. They run on the queue that the device picks; an
// entry of ctest repeats them on the graphics queue, as on a GPU with no other (KAY_TRANSFER_QUEUE=0).
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "PresentFixture.h"
#include "ScopedLogLevel.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace
{

using kay::u32;
using kay::u64;
using kay::usize;
using kay::rhi::BufferDesc;
using kay::rhi::BufferHandle;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::MemoryType;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureUsage;
using kay::rhi::UploadQueue;
using kay::rhi::UploadTicket;
using kay::tests::ExpectedErrors;
using kay::tests::PresentFixture;

using Bytes = std::vector<std::byte>;

constexpr u64 kMiB = 1024ull * 1024;

[[nodiscard]] std::optional<Device> createTestDevice()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

// Pseudo-random bytes that somebody else also holds: the tests see when the device lets them go.
[[nodiscard]] std::shared_ptr<const Bytes> makePattern(u64 size, u32 seed)
{
    auto bytes = std::make_shared<Bytes>(static_cast<usize>(size));
    u32 state = seed * 2654435761u + 1u;
    for (std::byte& value : *bytes)
    {
        state = state * 1664525u + 1013904223u;
        value = static_cast<std::byte>(state >> 24u);
    }
    return bytes;
}

struct TestBuffer
{
    BufferHandle handle;
    std::shared_ptr<const Bytes> bytes;
    UploadTicket ticket;
};

[[nodiscard]] TestBuffer uploadNewBuffer(Device& device, u64 size, u32 seed)
{
    TestBuffer buffer;
    BufferDesc desc;
    desc.size = size;
    desc.debugName = "test: upload";
    buffer.handle = device.createBuffer(desc);
    REQUIRE(buffer.handle.isValid());
    buffer.bytes = makePattern(size, seed);
    buffer.ticket = device.uploadBufferAsync(buffer.handle, 0, *buffer.bytes, buffer.bytes);
    REQUIRE(buffer.ticket.isValid());
    return buffer;
}

void checkContents(Device& device, const TestBuffer& buffer)
{
    Bytes read(buffer.bytes->size());
    REQUIRE(device.readBuffer(buffer.handle, 0, read));
    CHECK(std::ranges::equal(read, *buffer.bytes));
}

struct TestTexture
{
    TextureHandle handle;
    std::vector<std::shared_ptr<const Bytes>> levels;
    UploadTicket ticket;
};

// With all its levels, down to one pixel.
[[nodiscard]] TestTexture uploadNewTexture(Device& device, Format format, u32 width, u32 height, u32 seed)
{
    TestTexture texture;
    TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.mipLevels = static_cast<u32>(std::bit_width(std::max(width, height)));
    desc.format = format;
    desc.usage = TextureUsage::Sampled | TextureUsage::CopySource;
    desc.debugName = "test: upload";
    texture.handle = device.createTexture(desc);
    REQUIRE(texture.handle.isValid());
    std::vector<std::span<const std::byte>> spans;
    for (u32 level = 0; level < desc.mipLevels; ++level)
    {
        texture.levels.push_back(makePattern(
            kay::rhi::formatImageBytes(format, std::max(1u, width >> level), std::max(1u, height >> level)),
            seed + level));
        spans.emplace_back(*texture.levels.back());
    }
    const auto owner = std::make_shared<std::vector<std::shared_ptr<const Bytes>>>(texture.levels);
    texture.ticket = device.uploadTextureAsync(texture.handle, spans, owner);
    REQUIRE(texture.ticket.isValid());
    return texture;
}

void checkContents(Device& device, const TestTexture& texture)
{
    for (u32 level = 0; level < texture.levels.size(); ++level)
    {
        CAPTURE(level);
        const std::optional<Bytes> read = device.readTexture(texture.handle, level);
        REQUIRE(read.has_value());
        CHECK(std::ranges::equal(*read, *texture.levels[level]));
    }
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

// Buffers and textures of many sizes, some larger than the ring that the copies go through.
void checkRoundTrip(Device& device)
{
    std::vector<TestBuffer> buffers;
    buffers.push_back(uploadNewBuffer(device, 1, 1));
    buffers.push_back(uploadNewBuffer(device, 4093, 2));
    buffers.push_back(uploadNewBuffer(device, 40 * kMiB + 3, 3));
    buffers.push_back(uploadNewBuffer(device, 65536, 4));
    std::vector<TestTexture> textures;
    textures.push_back(uploadNewTexture(device, Format::Rgba8Unorm, 61, 35, 10));
    textures.push_back(uploadNewTexture(device, Format::Bc5Unorm, 1022, 510, 20));
    textures.push_back(uploadNewTexture(device, Format::Rgba8Unorm, 2048, 4095, 40)); // 32 MiB and its levels
    textures.push_back(uploadNewTexture(device, Format::Rgba8Unorm, 1, 1, 60));

    CHECK_FALSE(device.isUploadComplete(buffers.front().ticket));
    CHECK(device.uploadStats().pendingUploads == buffers.size() + textures.size());
    CHECK(device.uploadStats().pendingBytes > 80 * kMiB);
    device.waitForUploads();
    CHECK(device.uploadStats().pendingUploads == 0);
    CHECK(device.uploadStats().pendingBytes == 0);
    for (const TestBuffer& buffer : buffers)
    {
        CAPTURE(buffer.bytes->size());
        CHECK(device.isUploadComplete(buffer.ticket));
        CHECK(buffer.bytes.use_count() == 1); // the device keeps nothing
        checkContents(device, buffer);
    }
    for (const TestTexture& texture : textures)
    {
        CAPTURE(texture.levels.size());
        CHECK(device.isUploadComplete(texture.ticket));
        checkContents(device, texture);
    }
}

// Resources that go while their upload is in the queue, halfway, on the GPU or just complete.
void checkDestruction(Device& device)
{
    device.setUploadBytesPerFrame(kMiB);
    const kay::rhi::MemoryStats before = device.memoryStats();
    for (u32 step = 0; step < 8; ++step)
    {
        CAPTURE(step);
        const TestBuffer goneBuffer = uploadNewBuffer(device, 3 * kMiB, 1);
        const TestTexture goneTexture = uploadNewTexture(device, Format::Rgba8Unorm, 512, 512, 2);
        const TestBuffer keptBuffer = uploadNewBuffer(device, kMiB, 3);
        const TestTexture keptTexture = uploadNewTexture(device, Format::Bc5Unorm, 256, 256, 4);
        for (u32 i = 0; i < step; ++i)
        {
            device.updateUploads();
        }
        device.destroyBuffer(goneBuffer.handle);
        device.destroyTexture(goneTexture.handle);
        CHECK(goneBuffer.bytes.use_count() == 1);
        device.waitForUploads();
        CHECK(device.isUploadComplete(goneBuffer.ticket));
        CHECK(device.isUploadComplete(goneTexture.ticket));
        CHECK(device.uploadStats().pendingBytes == 0);
        checkContents(device, keptBuffer);
        checkContents(device, keptTexture);
        device.destroyBuffer(keptBuffer.handle);
        device.destroyTexture(keptTexture.handle);
    }
    CHECK(device.memoryStats().liveBuffers == before.liveBuffers);
    CHECK(device.memoryStats().liveTextures == before.liveTextures);
    CHECK(device.memoryStats().pendingDestructions == 0u);
}

} // namespace

TEST_CASE("rhi::Device: an upload that does not wait writes what it was given")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    MESSAGE("uploads on the ", std::string(toString(device->uploadQueue())), " queue");
    checkRoundTrip(*device);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: buffers and textures can be destroyed while their upload runs")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    checkDestruction(*device);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: with KAY_TRANSFER_QUEUE=0 the uploads run on the graphics queue" * doctest::skip())
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    CHECK((device->uploadQueue() == UploadQueue::Graphics));
    checkRoundTrip(*device);
    checkDestruction(*device);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: the uploads that do not wait copy a limited number of bytes at a time")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    device->setUploadBytesPerFrame(kMiB);
    const TestBuffer buffer = uploadNewBuffer(*device, 3 * kMiB, 1);
    const TestTexture texture =
        uploadNewTexture(*device, Format::Rgba8Unorm, 512, 512, 2); // 1 MiB and a third
    const u64 all = device->uploadStats().pendingBytes;
    // At most four batches are on the GPU at once: these three always start.
    for (u64 update = 1; update <= 3; ++update)
    {
        device->updateUploads();
        CHECK(device->uploadStats().pendingBytes == all - update * kMiB);
    }
    CHECK(buffer.bytes.use_count() == 1); // copied: no longer needed
    CHECK(texture.levels.front().use_count() > 1);

    // The smallest limit goes on anyway.
    device->setUploadBytesPerFrame(0);
    const u64 before = device->uploadStats().pendingBytes;
    device->updateUploads();
    CHECK(device->uploadStats().pendingBytes < before);
    device->waitForUploads();
    checkContents(*device, buffer);
    checkContents(*device, texture);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: hundreds of uploads complete in order")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    constexpr u32 kUploads = 400;
    std::vector<TestBuffer> buffers;
    for (u32 i = 0; i < kUploads; ++i)
    {
        buffers.push_back(uploadNewBuffer(*device, 1 + (i * 7919u) % 100000u, i));
    }
    u32 complete = 0;
    u32 updates = 0;
    while (complete < kUploads)
    {
        device->updateUploads();
        ++updates;
        // None overtakes the one before.
        while (complete < kUploads && device->isUploadComplete(buffers[complete].ticket))
        {
            ++complete;
        }
        for (u32 i = complete; i < kUploads; ++i)
        {
            REQUIRE_FALSE(device->isUploadComplete(buffers[i].ticket));
        }
    }
    CHECK(updates >= 2);
    CHECK(device->uploadStats().pendingUploads == 0);
    for (u32 i = 0; i < kUploads; i += 37)
    {
        CAPTURE(i);
        checkContents(*device, buffers[i]);
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: an upload that does not wait refuses data of the wrong size")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    BufferDesc bufferDesc;
    bufferDesc.size = 100;
    const BufferHandle buffer = device->createBuffer(bufferDesc);
    TextureDesc textureDesc;
    textureDesc.width = 8;
    textureDesc.height = 8;
    textureDesc.mipLevels = 2;
    textureDesc.format = Format::Rgba8Unorm;
    textureDesc.usage = TextureUsage::Sampled;
    const TextureHandle texture = device->createTexture(textureDesc);
    REQUIRE(buffer.isValid());
    REQUIRE(texture.isValid());

    const std::shared_ptr<const Bytes> bytes = makePattern(256, 1);
    const std::span<const std::byte> data = *bytes;
    const ExpectedErrors expected;
    CHECK_FALSE(device->uploadBufferAsync(buffer, 0, {}, nullptr).isValid());
    CHECK_FALSE(device->uploadBufferAsync(buffer, 0, data, bytes).isValid());
    CHECK_FALSE(device->uploadBufferAsync(buffer, 60, data.first(41), bytes).isValid());
    CHECK_FALSE(device->uploadBufferAsync(buffer, 101, data.first(1), bytes).isValid());
    const std::vector<std::span<const std::byte>> oneLevel{data};
    CHECK_FALSE(device->uploadTextureAsync(texture, oneLevel, bytes).isValid());
    const std::vector<std::span<const std::byte>> wrongLevel{data, data.first(63)};
    CHECK_FALSE(device->uploadTextureAsync(texture, wrongLevel, bytes).isValid());
    CHECK(bytes.use_count() == 1);
    CHECK(device->uploadStats().pendingUploads == 0);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: frames go on while uploads run and use what is complete")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(false));
    Device& device = *fixture.device;
    device.setUploadBytesPerFrame(2 * kMiB);

    const std::optional<Bytes> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "buffer_test.spv");
    REQUIRE(shader.has_value());
    kay::rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = *shader;
    pipelineDesc.entryPoint = "csStep";
    pipelineDesc.debugName = "test: use an upload";
    const kay::rhi::PipelineHandle pipeline = device.createComputePipeline(pipelineDesc);
    REQUIRE(pipeline.isValid());

    // Each buffer is read by the frame that finds it complete, the first one that may.
    constexpr u32 kUploads = 24;
    constexpr u32 kCount = 64 * 1024;
    constexpr u64 kSize = kCount * sizeof(u32);
    std::vector<TestBuffer> sources;
    std::vector<BufferHandle> results;
    for (u32 i = 0; i < kUploads; ++i)
    {
        sources.push_back(uploadNewBuffer(device, 4 * kSize, i));
        BufferDesc desc;
        desc.size = kSize;
        desc.memory = MemoryType::Readback;
        desc.debugName = "test: result";
        results.push_back(device.createBuffer(desc));
        REQUIRE(results.back().isValid());
    }
    const TestTexture texture = uploadNewTexture(device, Format::Bc5Unorm, 1024, 1024, 99);

    // Mirror of the push constants of tests/shaders/buffer_test.slang.
    struct StepConstants
    {
        u64 source = 0;
        u64 destination = 0;
        u32 count = 0;
        u32 padding = 0;
    };
    u32 used = 0;
    u32 frames = 0;
    while (used < kUploads || !device.isUploadComplete(texture.ticket))
    {
        REQUIRE(fixture.beginFrame());
        ++frames;
        CommandList commands = device.commandList();
        for (; used < kUploads && device.isUploadComplete(sources[used].ticket); ++used)
        {
            commands.bindPipeline(pipeline);
            StepConstants constants;
            constants.source = device.bufferAddress(sources[used].handle);
            constants.destination = device.bufferAddress(results[used]);
            constants.count = kCount;
            commands.pushConstants(constants);
            commands.dispatch(kCount / 64);
            commands.bufferBarriers({&results[used], 1});
        }
        device.clearBackbuffer(0.2f, 0.2f, 0.2f);
        device.endFrame();
    }
    CHECK(frames >= 12); // 24 MiB, 2 at a time
    device.waitIdle();
    for (u32 i = 0; i < kUploads; ++i)
    {
        CAPTURE(i);
        const std::span<const std::byte> memory = device.mappedMemory(results[i]);
        u32 wrong = 0;
        for (u32 element = 0; element < kCount; ++element)
        {
            u32 source = 0;
            u32 result = 0;
            std::memcpy(&source, sources[i].bytes->data() + element * sizeof(u32), sizeof(u32));
            std::memcpy(&result, memory.data() + element * sizeof(u32), sizeof(u32));
            wrong += result == 3 * source + element ? 0u : 1u;
        }
        CHECK(wrong == 0u);
    }
    checkContents(device, texture);
    checkNoMessages(device);
}

TEST_CASE("rhi::Device: uploads go on while the window is hidden")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(false));
    Device& device = *fixture.device;
    device.setUploadBytesPerFrame(kMiB);
    REQUIRE(fixture.renderFrame(0.1f));
    const TestBuffer buffer = uploadNewBuffer(device, 5 * kMiB, 1);
    const TestTexture texture = uploadNewTexture(device, Format::Bc5Unorm, 512, 512, 2);
    u32 skipped = 0;
    while (!device.isUploadComplete(texture.ticket) && skipped < 1000000)
    {
        REQUIRE_FALSE(device.beginFrame({0, 0})); // the size of a minimized window
        ++skipped;
    }
    CHECK(skipped >= 6);
    CHECK(device.isUploadComplete(buffer.ticket));
    REQUIRE(fixture.renderFrame(0.1f)); // the window is back
    checkContents(device, buffer);
    checkContents(device, texture);
    checkNoMessages(device);
}

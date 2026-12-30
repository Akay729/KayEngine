// SPDX-License-Identifier: MIT
// Buffers: creation, uploads through the staging buffer, readback, GPU addresses, barriers between the
// shaders that write them and whoever reads them, deferred destruction and the video memory budget. These
// tests need a Vulkan 1.3 driver; a software one (Mesa's llvmpipe) is enough.
//
// Handles, memory types and bytes are never compared inside CHECK: doctest would try to print them. The tests
// compare bits(), sizes and the result of std::ranges::equal instead.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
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

#ifndef KAY_TEST_SHADER_DIR
#    error "KAY_TEST_SHADER_DIR must name the compiled test shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::u32;
using kay::u64;
using kay::usize;
using kay::rhi::BufferDesc;
using kay::rhi::BufferHandle;
using kay::rhi::CommandList;
using kay::rhi::ComputePipelineDesc;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::MemoryCategory;
using kay::rhi::MemoryStats;
using kay::rhi::MemoryType;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureUsage;
using kay::tests::ExpectedErrors;
using kay::tests::PresentFixture;

constexpr u64 kMiB = 1024ull * 1024;

[[nodiscard]] std::optional<Device> createTestDevice()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

// Pseudo-random bytes: a chunk copied to the wrong place, or not at all, breaks the comparison. Different
// seeds give different sequences.
[[nodiscard]] std::vector<std::byte> makePattern(usize size, u32 seed)
{
    std::vector<std::byte> bytes(size);
    u32 state = seed * 2654435761u + 1u;
    for (std::byte& value : bytes)
    {
        state = state * 1664525u + 1013904223u;
        value = static_cast<std::byte>(state >> 24u);
    }
    return bytes;
}

[[nodiscard]] BufferHandle createBuffer(Device& device, u64 size, MemoryType memory, const char* name)
{
    BufferDesc desc;
    desc.size = size;
    desc.memory = memory;
    desc.debugName = name;
    return device.createBuffer(desc);
}

// Mirror of the push constants of tests/shaders/buffer_test.slang: 20 bytes, and 4 of padding here.
struct StepConstants
{
    u64 source = 0; // Device::bufferAddress
    u64 destination = 0;
    u32 count = 0;
    u32 padding = 0;
};

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

} // namespace

TEST_CASE("rhi::Device: a GpuOnly buffer keeps the data uploaded into it")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    const std::vector<std::byte> pattern = makePattern(kMiB, 1);
    const BufferHandle buffer = createBuffer(*device, kMiB, MemoryType::GpuOnly, "test: 1 MiB");
    REQUIRE(buffer.isValid());
    CHECK(device->isAlive(buffer));
    CHECK(device->bufferSize(buffer) == kMiB);
    CHECK(device->mappedMemory(buffer).empty());

    REQUIRE(device->uploadBuffer(buffer, 0, pattern));
    device->flushUploads();
    std::vector<std::byte> read(pattern.size());
    REQUIRE(device->readBuffer(buffer, 0, read));
    CHECK(std::ranges::equal(read, pattern));

    // Part of the buffer, at offsets and sizes that are not multiples of 4. No flushUploads: readBuffer
    // submits the pending upload itself.
    constexpr u64 kPatchOffset = 4093;
    const std::vector<std::byte> patch = makePattern(1001, 2);
    REQUIRE(device->uploadBuffer(buffer, kPatchOffset, patch));
    // What the read below expects: the patch, with one byte of the old contents on each side.
    std::vector<std::byte> expected(patch.size() + 2);
    std::ranges::copy(std::span(pattern).subspan(kPatchOffset - 1, expected.size()), expected.begin());
    std::ranges::copy(patch, expected.begin() + 1);
    std::vector<std::byte> readPatch(expected.size());
    REQUIRE(device->readBuffer(buffer, kPatchOffset - 1, readPatch));
    CHECK(std::ranges::equal(readPatch, expected));

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: an upload larger than the staging buffer is split into pieces")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    // The staging buffer holds 32 MiB. A small upload first leaves it partly full, so that the large one
    // starts mid-buffer and is split into three pieces.
    constexpr u64 kSize = 40 * kMiB;
    const std::vector<std::byte> pattern = makePattern(kSize, 3);
    const BufferHandle small = createBuffer(*device, 100, MemoryType::GpuOnly, "test: small");
    const BufferHandle large = createBuffer(*device, kSize, MemoryType::GpuOnly, "test: 40 MiB");
    REQUIRE(small.isValid());
    REQUIRE(large.isValid());
    const std::span<const std::byte> smallData = std::span(pattern).first(100);
    REQUIRE(device->uploadBuffer(small, 0, smallData));
    REQUIRE(device->uploadBuffer(large, 0, pattern));

    std::vector<std::byte> read(kSize);
    REQUIRE(device->readBuffer(large, 0, read));
    CHECK(std::ranges::equal(read, pattern));
    std::vector<std::byte> readSmall(smallData.size());
    REQUIRE(device->readBuffer(small, 0, readSmall));
    CHECK(std::ranges::equal(readSmall, smallData));

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: Upload and Readback buffers are mapped")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    constexpr u64 kSize = 64 * 1024;
    const std::vector<std::byte> pattern = makePattern(kSize, 4);
    const BufferHandle upload = createBuffer(*device, kSize, MemoryType::Upload, "test: upload");
    const BufferHandle readback = createBuffer(*device, kSize, MemoryType::Readback, "test: readback");
    REQUIRE(upload.isValid());
    REQUIRE(readback.isValid());
    const std::span<std::byte> uploadMemory = device->mappedMemory(upload);
    const std::span<std::byte> readbackMemory = device->mappedMemory(readback);
    REQUIRE(uploadMemory.size() == kSize);
    REQUIRE(readbackMemory.size() == kSize);

    // The CPU writes an Upload buffer directly.
    std::ranges::copy(pattern, uploadMemory.begin());
    std::vector<std::byte> read(kSize);
    REQUIRE(device->readBuffer(upload, 0, read));
    CHECK(std::ranges::equal(read, pattern));

    // A copy on the GPU fills the Readback buffer, which the CPU then reads directly.
    const std::vector<std::byte> other = makePattern(kSize, 5);
    REQUIRE(device->uploadBuffer(readback, 0, other));
    device->flushUploads();
    CHECK(std::ranges::equal(readbackMemory, other));

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: every buffer has its own GPU address")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    const BufferHandle first = createBuffer(*device, 256, MemoryType::GpuOnly, "test: first");
    const BufferHandle second = createBuffer(*device, 256, MemoryType::GpuOnly, "test: second");
    const BufferHandle third = createBuffer(*device, 256, MemoryType::Upload, "test: third");
    REQUIRE(first.isValid());
    REQUIRE(second.isValid());
    REQUIRE(third.isValid());
    const u64 firstAddress = device->bufferAddress(first);
    const u64 secondAddress = device->bufferAddress(second);
    const u64 thirdAddress = device->bufferAddress(third);
    CHECK(firstAddress != 0u);
    CHECK(secondAddress != 0u);
    CHECK(thirdAddress != 0u);
    CHECK(firstAddress != secondAddress);
    CHECK(firstAddress != thirdAddress);
    CHECK(secondAddress != thirdAddress);

    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: after bufferBarriers a dispatch reads what the one before wrote")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "buffer_test.spv");
    REQUIRE(shader.has_value());
    ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = *shader;
    pipelineDesc.entryPoint = "csStep";
    pipelineDesc.debugName = "test: step";
    const PipelineHandle pipeline = device->createComputePipeline(pipelineDesc);
    REQUIRE(pipeline.isValid());

    // A chain through more buffers than one Vulkan command takes: each step reads the buffer that the step
    // before has written, and the last one is in memory the CPU reads.
    constexpr u32 kCount = 4096;
    constexpr usize kBuffers = 20;
    constexpr u64 kSize = kCount * sizeof(u32);
    std::array<BufferHandle, kBuffers> buffers{};
    for (usize i = 0; i < kBuffers; ++i)
    {
        const bool last = i + 1 == kBuffers;
        buffers[i] = createBuffer(*device, kSize, last ? MemoryType::Readback : MemoryType::GpuOnly,
                                  last ? "test: chain, end" : "test: chain");
        REQUIRE(buffers[i].isValid());
    }
    REQUIRE(device->uploadBuffer(buffers[0], 0, std::vector<std::byte>(kSize)));
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.bindPipeline(pipeline);
            const auto step = [&](BufferHandle source, BufferHandle destination)
            {
                StepConstants constants;
                constants.source = device->bufferAddress(source);
                constants.destination = device->bufferAddress(destination);
                constants.count = kCount;
                commands.pushConstants(constants);
                commands.dispatch(kCount / 64);
                // Every buffer, not only the one written: the list is longer than one command takes.
                commands.bufferBarriers(buffers);
            };
            step(buffers[0], buffers[0]); // in place
            for (usize i = 0; i + 1 < kBuffers; ++i)
            {
                step(buffers[i], buffers[i + 1]);
            }
        }));

    const std::span<const std::byte> memory = device->mappedMemory(buffers.back());
    REQUIRE(memory.size() == kSize);
    u32 wrong = 0;
    for (u32 i = 0; i < kCount; ++i)
    {
        u32 expected = 0;
        for (usize step = 0; step < kBuffers; ++step)
        {
            expected = 3 * expected + i;
        }
        u32 actual = 0;
        std::memcpy(&actual, memory.data() + usize{i} * sizeof(u32), sizeof(u32));
        wrong += actual == expected ? 0u : 1u;
    }
    CHECK(wrong == 0u);

    device->destroyPipeline(pipeline);
    for (const BufferHandle buffer : buffers)
    {
        device->destroyBuffer(buffer);
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: a destroyed buffer's handle is stale at once")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    const BufferHandle buffer = createBuffer(*device, kMiB, MemoryType::GpuOnly, "test: destroyed");
    REQUIRE(buffer.isValid());
    CHECK(device->memoryStats().liveBuffers == 1u);

    device->destroyBuffer(buffer);
    CHECK_FALSE(device->isAlive(buffer));
    const MemoryStats stats = device->memoryStats();
    CHECK(stats.liveBuffers == 0u);
    // A headless device has no frames in flight: the buffer is released at once.
    CHECK(stats.pendingDestructions == 0u);

    // Destroying it again, or destroying the invalid handle, does nothing.
    device->destroyBuffer(buffer);
    device->destroyBuffer(BufferHandle{});
    CHECK_FALSE(device->isAlive(BufferHandle{}));

    // The slot is reused with a new generation: the old handle stays stale.
    const BufferHandle next = createBuffer(*device, kMiB, MemoryType::GpuOnly, "test: next");
    REQUIRE(next.isValid());
    CHECK(next.bits() != buffer.bits());
    CHECK_FALSE(device->isAlive(buffer));
    CHECK(device->isAlive(next));

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: invalid buffer requests fail without side effects")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    const BufferHandle buffer = createBuffer(*device, 16, MemoryType::GpuOnly, "test: 16 bytes");
    REQUIRE(buffer.isValid());
    const std::vector<std::byte> data = makePattern(8, 6);
    std::vector<std::byte> out(17);
    {
        const ExpectedErrors expectedErrors;
        CHECK_FALSE(createBuffer(*device, 0, MemoryType::GpuOnly, "test: empty").isValid());
        CHECK_FALSE(device->uploadBuffer(buffer, 12, data));
        // offset + size would overflow 64 bits.
        CHECK_FALSE(device->uploadBuffer(buffer, ~u64{0} - 2, data));
        CHECK_FALSE(device->readBuffer(buffer, 0, out));
        CHECK_FALSE(device->readBuffer(buffer, 17, std::span(out).first(0)));
    }
    // Empty ranges inside the buffer are fine and do nothing.
    CHECK(device->uploadBuffer(buffer, 16, std::span(data).first(0)));
    CHECK(device->readBuffer(buffer, 16, std::span(out).first(0)));
    CHECK(device->memoryStats().liveBuffers == 1u);

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: memoryStats counts the video memory of buffers")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    const MemoryStats before = device->memoryStats();
    CHECK(before.liveBuffers == 0u);
    CHECK(before.pendingDestructions == 0u);
    CHECK(before.videoMemoryBudget > 0u);
    CHECK_FALSE(before.budgetSimulated);

    const BufferHandle buffer = createBuffer(*device, 4 * kMiB, MemoryType::GpuOnly, "test: 4 MiB");
    REQUIRE(buffer.isValid());
    const MemoryStats after = device->memoryStats();
    CHECK(after.liveBuffers == 1u);
    CHECK(after.videoMemoryUsed >= before.videoMemoryUsed + 4 * kMiB);
    CHECK(after.videoMemoryReserved >= after.videoMemoryUsed);

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: the video memory by category adds up to all of it")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(true));
    Device& device = *fixture.device;

    // The bytes of each category, after checking that they add up to the total that the allocator gives.
    const auto categories = [&device]
    {
        const MemoryStats stats = device.memoryStats();
        u64 sum = 0;
        for (const u64 bytes : stats.videoMemoryByCategory)
        {
            sum += bytes;
        }
        CHECK(sum == stats.videoMemoryUsed);
        return stats.videoMemoryByCategory;
    };
    // The category whose bytes differ between two readings; nullopt when none does, and more than one fails.
    using Bytes = decltype(MemoryStats::videoMemoryByCategory);
    const auto changed = [](const Bytes& before, const Bytes& after)
    {
        std::optional<MemoryCategory> found;
        for (usize i = 0; i < before.size(); ++i)
        {
            if (before[i] != after[i])
            {
                CHECK_FALSE(found.has_value());
                found = kay::rhi::kMemoryCategories[i];
            }
        }
        return found;
    };
    const auto createTexture = [&device](TextureUsage usage)
    {
        TextureDesc desc;
        desc.width = 256;
        desc.height = 256;
        desc.format = Format::Rgba8Unorm;
        desc.usage = usage;
        desc.debugName = "test: category";
        return device.createTexture(desc);
    };

    const Bytes empty = categories();
    CHECK(empty == Bytes{});

    const TextureHandle texture = createTexture(TextureUsage::Sampled);
    REQUIRE(texture.isValid());
    const Bytes withTexture = categories();
    CHECK((changed(empty, withTexture) == MemoryCategory::Textures));

    // Whatever else a texture is for, the GPU writes it.
    Bytes before = withTexture;
    std::vector<TextureHandle> targets;
    for (const TextureUsage usage : {TextureUsage::ColorAttachment | TextureUsage::Sampled,
                                     TextureUsage::Storage | TextureUsage::Sampled})
    {
        targets.push_back(createTexture(usage));
        REQUIRE(targets.back().isValid());
        const Bytes after = categories();
        CHECK((changed(before, after) == MemoryCategory::Targets));
        before = after;
    }

    const BufferHandle buffer = createBuffer(device, kMiB, MemoryType::GpuOnly, "test: category");
    REQUIRE(buffer.isValid());
    const Bytes withBuffer = categories();
    CHECK((changed(before, withBuffer) == MemoryCategory::Buffers));

    // Memory for the CPU is in the video memory only on some GPUs: then it is staging, and so is the buffer
    // that the first upload creates.
    std::vector<BufferHandle> staging;
    before = withBuffer;
    for (const MemoryType memory : {MemoryType::Upload, MemoryType::Readback})
    {
        staging.push_back(createBuffer(device, kMiB, memory, "test: staging"));
        REQUIRE(staging.back().isValid());
        const Bytes after = categories();
        CHECK((changed(before, after).value_or(MemoryCategory::Staging) == MemoryCategory::Staging));
        before = after;
    }
    const std::vector<std::byte> pattern = makePattern(64, 9);
    REQUIRE(device.uploadBuffer(buffer, 0, pattern));
    device.flushUploads();
    const Bytes withUpload = categories();
    CHECK((changed(before, withUpload).value_or(MemoryCategory::Staging) == MemoryCategory::Staging));

    // What a frame may still use keeps its memory, and its place in the count, until the GPU has finished.
    REQUIRE(fixture.beginFrame());
    device.destroyTexture(texture);
    device.destroyBuffer(buffer);
    CHECK(categories() == withUpload);
    device.clearBackbuffer(0.2f, 0.2f, 0.2f);
    device.endFrame();
    for (const TextureHandle target : targets)
    {
        device.destroyTexture(target);
    }
    for (const BufferHandle handle : staging)
    {
        device.destroyBuffer(handle);
    }
    for (u32 frame = 0; frame < 4; ++frame)
    {
        REQUIRE(fixture.renderFrame(0.3f));
    }
    // Only the device's staging buffer is left.
    const Bytes last = categories();
    CHECK(last[static_cast<usize>(MemoryCategory::Textures)] == 0u);
    CHECK(last[static_cast<usize>(MemoryCategory::Targets)] == 0u);
    CHECK(last[static_cast<usize>(MemoryCategory::Buffers)] == 0u);
    device.waitIdle();
    checkNoMessages(device);
}

TEST_CASE("rhi::Device: buffers used by a frame are released after the GPU finishes it")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(true));
    Device& device = *fixture.device;
    REQUIRE(fixture.renderFrame(0.1f));

    const std::vector<std::byte> pattern = makePattern(256 * 1024, 7);
    const BufferHandle doomed = createBuffer(device, kMiB, MemoryType::GpuOnly, "test: destroyed in a frame");
    const BufferHandle kept = createBuffer(device, pattern.size(), MemoryType::GpuOnly, "test: kept");
    REQUIRE(doomed.isValid());
    REQUIRE(kept.isValid());

    REQUIRE(fixture.beginFrame());
    // The frame being recorded may use the buffer: it is released only when the GPU has finished the frame.
    device.destroyBuffer(doomed);
    CHECK_FALSE(device.isAlive(doomed));
    CHECK(device.memoryStats().pendingDestructions == 1u);
    // An upload recorded during the frame is submitted by endFrame, before the frame itself.
    REQUIRE(device.uploadBuffer(kept, 0, pattern));
    device.clearBackbuffer(0.2f, 0.2f, 0.2f);
    device.endFrame();

    // The frame slot comes round again within kFramesInFlight frames, and beginFrame releases the buffer.
    for (int frame = 0; frame < 4 && device.memoryStats().pendingDestructions > 0; ++frame)
    {
        CAPTURE(frame);
        REQUIRE(fixture.renderFrame(0.3f));
    }
    CHECK(device.memoryStats().pendingDestructions == 0u);

    std::vector<std::byte> read(pattern.size());
    REQUIRE(device.readBuffer(kept, 0, read));
    CHECK(std::ranges::equal(read, pattern));

    device.waitIdle();
    checkNoMessages(device);
}

// The next cases change the environment, so a normal run skips them: tests/CMakeLists.txt runs each one in
// its own ctest entry, with the variables it needs.

// Run with KAY_VRAM_BUDGET_MB=16.
TEST_CASE("rhi::Device: KAY_VRAM_BUDGET_MB counts the allocations over the budget" * doctest::skip())
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const MemoryStats stats = device->memoryStats();
    CHECK(stats.budgetSimulated);
    CHECK(stats.videoMemoryBudget == 16 * kMiB);

    // The budget is only simulated: the allocations succeed, the overrun is counted.
    const BufferHandle small = createBuffer(*device, kMiB, MemoryType::GpuOnly, "test: within budget");
    REQUIRE(small.isValid());
    CHECK(device->memoryBudgetOverruns() == 0u);
    const BufferHandle large = createBuffer(*device, 32 * kMiB, MemoryType::GpuOnly, "test: over budget");
    REQUIRE(large.isValid());
    CHECK(device->memoryBudgetOverruns() == 1u);

    CHECK(device->validationMessageCount() == 0u);
    CHECK(device->loaderMessageCount() == 0u);
}

// Run with KAY_VRAM_BUDGET_MB set to something that is not a number of MiB.
TEST_CASE("rhi::Device: an invalid KAY_VRAM_BUDGET_MB makes create fail" * doctest::skip())
{
    CHECK_FALSE(createTestDevice().has_value());
}

// Run with KAY_GPU set to a name that matches no GPU.
TEST_CASE("rhi::Device: KAY_GPU naming no GPU makes create fail" * doctest::skip())
{
    CHECK_FALSE(createTestDevice().has_value());
}

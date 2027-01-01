// SPDX-License-Identifier: MIT
// Device memory: VMA, buffers, uploads through the staging buffer, readback, deferred destruction and the
// video memory budget. See DeviceImpl.h for the state.
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <system_error>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Environment.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"

namespace kay::rhi
{
namespace
{

constexpr const char* kBudgetVariable = "KAY_VRAM_BUDGET_MB";
constexpr u64 kBytesPerMiB = 1024ull * 1024;
constexpr f64 kBytesPerMiBFloat = 1024.0 * 1024.0;

// VMA allocates video memory in blocks shared by many resources; one larger than half a block gets memory of
// its own. A new block costs the driver time that grows with its size, and it comes in the middle of a frame
// while a scene loads: 0.2 to 0.35 ms per MiB on the Radeon "Lucienne", which clears it. VMA's default for
// large heaps is 256 MiB; 8 MiB keeps every step under the time of a frame, and leaves less memory unused.
// The devices allow at least 4096 of them.
constexpr u64 kVideoMemoryBlockSize = 8 * kBytesPerMiB;

[[nodiscard]] f64 toMiB(u64 bytes)
{
    return static_cast<f64>(bytes) / kBytesPerMiBFloat;
}

// Every buffer can be read by shaders through its address and copied from and to; these usages cost nothing
// on buffers (images are different).
[[nodiscard]] VkBufferUsageFlags bufferUsage(const BufferDesc& desc)
{
    VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                               VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                               VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (desc.indexData)
    {
        usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    }
    if (desc.indirectArgs)
    {
        usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    }
    if (desc.rayGeometry)
    {
        usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    }
    return usage;
}

[[nodiscard]] VmaAllocationCreateInfo allocationInfo(MemoryType memory)
{
    VmaAllocationCreateInfo info{};
    switch (memory)
    {
        case MemoryType::GpuOnly:
            info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
            break;
        case MemoryType::Upload:
            // Write-combined memory written in order; VMA may pick memory the GPU reads faster (the PCIe BAR)
            // when it is there, never relying on it.
            info.usage = VMA_MEMORY_USAGE_AUTO;
            info.flags =
                VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
            info.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            break;
        case MemoryType::Readback:
            // Cached memory where possible: the CPU reads it in any order.
            info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
            info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
            info.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            break;
    }
    return info;
}

[[nodiscard]] std::string_view toString(MemoryType memory)
{
    switch (memory)
    {
        case MemoryType::GpuOnly:
            return "GpuOnly";
        case MemoryType::Upload:
            return "Upload";
        case MemoryType::Readback:
            return "Readback";
    }
    return "unknown";
}

[[nodiscard]] MemoryCategory bufferCategory(MemoryType memory)
{
    return memory == MemoryType::GpuOnly ? MemoryCategory::Buffers : MemoryCategory::Staging;
}

// True when [offset, offset + size) lies inside a buffer of `bufferSize` bytes, without overflow.
[[nodiscard]] bool rangeFits(u64 offset, u64 size, u64 bufferSize)
{
    return offset <= bufferSize && size <= bufferSize - offset;
}

// The pool of a category in Tracy: always the same literal, as KAY_PROFILE_ALLOCATION asks.
[[nodiscard, maybe_unused]] const char* profilePool(MemoryCategory category)
{
    switch (category)
    {
        case MemoryCategory::Textures:
            return "Video memory: textures";
        case MemoryCategory::Targets:
            return "Video memory: targets";
        case MemoryCategory::Buffers:
            return "Video memory: buffers";
        case MemoryCategory::Staging:
            return "Video memory: staging";
    }
    return "Video memory";
}

} // namespace

std::string_view toString(MemoryCategory category)
{
    switch (category)
    {
        case MemoryCategory::Textures:
            return "textures";
        case MemoryCategory::Targets:
            return "targets";
        case MemoryCategory::Buffers:
            return "buffers";
        case MemoryCategory::Staging:
            return "staging";
    }
    return "unknown";
}

u64 Device::Impl::videoMemoryBytes(const VmaAllocationInfo& allocation) const
{
    const VkPhysicalDeviceMemoryProperties* memory = nullptr;
    vmaGetMemoryProperties(allocator, &memory);
    const u32 heap = memory->memoryTypes[allocation.memoryType].heapIndex;
    const bool videoMemory = (memory->memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0;
    return videoMemory ? allocation.size : 0;
}

void Device::Impl::countAllocation(VmaAllocation allocation, MemoryCategory category)
{
    // The allocation carries its category, so that whoever frees it need not know what it was for.
    vmaSetAllocationUserData(allocator, allocation,
                             reinterpret_cast<void*>(static_cast<std::uintptr_t>(category)));
    VmaAllocationInfo info{};
    vmaGetAllocationInfo(allocator, allocation, &info);
    if (const u64 bytes = videoMemoryBytes(info); bytes > 0)
    {
        videoMemoryByCategory[static_cast<usize>(category)] += bytes;
        KAY_PROFILE_ALLOCATION(allocation, bytes, profilePool(category));
    }
}

void Device::Impl::uncountAllocation(VmaAllocation allocation)
{
    VmaAllocationInfo info{};
    vmaGetAllocationInfo(allocator, allocation, &info);
    if (const u64 bytes = videoMemoryBytes(info); bytes > 0)
    {
        const auto category = static_cast<MemoryCategory>(reinterpret_cast<std::uintptr_t>(info.pUserData));
        u64& counted = videoMemoryByCategory[static_cast<usize>(category)];
        KAY_ASSERT_MSG(counted >= bytes, "an allocation of {} bytes was never counted", bytes);
        counted -= bytes;
        KAY_PROFILE_FREE(allocation, profilePool(category));
    }
}

void Device::Impl::freeBuffer(VkBuffer buffer, VmaAllocation allocation)
{
    uncountAllocation(allocation);
    vmaDestroyBuffer(allocator, buffer, allocation);
}

void Device::Impl::freeImage(VkImage image, VmaAllocation allocation)
{
    uncountAllocation(allocation);
    vmaDestroyImage(allocator, image, allocation);
}

bool Device::Impl::readSimulatedBudget()
{
    const std::optional<std::string> text = environmentVariable(kBudgetVariable);
    if (!text.has_value())
    {
        return true;
    }
    u64 mebibytes = 0;
    const char* const first = text->data();
    const char* const last = first + text->size();
    const auto [end, error] = std::from_chars(first, last, mebibytes);
    // 2^30 MiB (1 PiB) is far beyond any GPU, and keeps the conversion to bytes from overflowing.
    constexpr u64 kMaxMebibytes = u64{1} << 30;
    if (error != std::errc{} || end != last || mebibytes == 0 || mebibytes > kMaxMebibytes)
    {
        logError("{} must be a whole number of MiB greater than zero, not '{}'", kBudgetVariable, *text);
        return false;
    }
    simulatedBudget = mebibytes * kBytesPerMiB;
    return true;
}

bool Device::Impl::createAllocator()
{
    VmaAllocatorCreateInfo info{};
    info.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    if (memoryBudgetExtension)
    {
        info.flags |= VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT;
    }
    if (deviceCoherentMemory)
    {
        info.flags |= VMA_ALLOCATOR_CREATE_AMD_DEVICE_COHERENT_MEMORY_BIT;
    }
    info.physicalDevice = device.physical_device.physical_device;
    info.device = device.device;
    info.instance = instance.instance;
    info.vulkanApiVersion = makeApiVersion(kRequiredApiMajor, kRequiredApiMinor, 0);
    info.preferredLargeHeapBlockSize = kVideoMemoryBlockSize;

    VmaVulkanFunctions functions{};
    if (!succeeded(vmaImportVulkanFunctionsFromVolk(&info, &functions), "vmaImportVulkanFunctionsFromVolk"))
    {
        return false;
    }
    info.pVulkanFunctions = &functions;
    return succeeded(vmaCreateAllocator(&info, &allocator), "vmaCreateAllocator");
}

void Device::Impl::destroyMemoryResources()
{
    for (const PendingDestruction& objects : pendingDestructions)
    {
        destroyNow(objects);
    }
    pendingDestructions.clear();
    destroyAccelerationStructures();

    u32 liveBuffers = 0;
    buffers.forEach(
        [this, &liveBuffers](BufferHandle, BufferRecord& record)
        {
            freeBuffer(record.buffer, record.allocation);
            ++liveBuffers;
        });
    buffers.clear();
    if (liveBuffers > 0)
    {
        logDebug("{} buffers were still alive and are destroyed with the device", liveBuffers);
    }
    destroyAllTextures();
    destroyUploadResources();

    if (staging.buffer != VK_NULL_HANDLE)
    {
        freeBuffer(staging.buffer, staging.allocation);
        staging = BufferRecord{};
    }
    if (markerBuffer.buffer != VK_NULL_HANDLE)
    {
        freeBuffer(markerBuffer.buffer, markerBuffer.allocation);
        markerBuffer = BufferRecord{};
    }
    vkDestroyFence(device.device, immediateFence, nullptr);
    vkDestroyCommandPool(device.device, immediatePool, nullptr);
    immediateFence = VK_NULL_HANDLE;
    immediatePool = VK_NULL_HANDLE;
    immediateCommands = VK_NULL_HANDLE;
    immediateRecording = false;

    if (allocator != VK_NULL_HANDLE)
    {
        vmaDestroyAllocator(allocator);
        allocator = VK_NULL_HANDLE;
    }
}

void Device::Impl::setDebugName(VkObjectType type, u64 handle, std::string_view name) const
{
    if (!debugUtilsEnabled || name.empty() || vkSetDebugUtilsObjectNameEXT == nullptr)
    {
        return;
    }
    const std::string terminated(name); // Vulkan reads a NUL-terminated string
    VkDebugUtilsObjectNameInfoEXT info{};
    info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
    info.objectType = type;
    info.objectHandle = handle;
    info.pObjectName = terminated.c_str();
    // A name that cannot be set only makes debugging less convenient.
    static_cast<void>(vkSetDebugUtilsObjectNameEXT(device.device, &info));
}

u64 Device::Impl::retireFrameValue() const
{
    // Frames already submitted may use the object, and so may the frame being recorded.
    return submittedFrames + (frameInProgress ? 1u : 0u);
}

u64 Device::Impl::completedFrameValue() const
{
    if (frameTimeline == VK_NULL_HANDLE)
    {
        return submittedFrames; // a headless device has no frames: nothing is ever in flight
    }
    u64 value = 0;
    if (const VkResult result = vkGetSemaphoreCounterValue(device.device, frameTimeline, &value);
        result != VK_SUCCESS)
    {
        failed("vkGetSemaphoreCounterValue", result);
    }
    return value;
}

void Device::Impl::releaseLater(PendingDestruction objects)
{
    if (insideSubmitImmediate)
    {
        immediateReleases.push_back(objects);
        return;
    }
    objects.frameValue = retireFrameValue();
    if (objects.frameValue <= completedFrameValue() &&
        (objects.uploadValue == 0 || objects.uploadValue <= completedUploadValue()))
    {
        destroyNow(objects);
        return;
    }
    pendingDestructions.push_back(objects);
}

void Device::Impl::destroyNow(const PendingDestruction& objects)
{
    if (objects.accelerationStructure != VK_NULL_HANDLE)
    {
        vkDestroyAccelerationStructureKHR(device.device, objects.accelerationStructure, nullptr);
    }
    if (objects.buffer != VK_NULL_HANDLE)
    {
        freeBuffer(objects.buffer, objects.allocation);
    }
    if (objects.image != VK_NULL_HANDLE)
    {
        vkDestroyImageView(device.device, objects.view, nullptr);
        freeImage(objects.image, objects.allocation);
    }
    if (objects.textureSlot.isValid())
    {
        // The bindless index is free again: no frame can still read its descriptor.
        textures.remove(objects.textureSlot);
    }
    vkDestroyPipeline(device.device, objects.pipeline, nullptr); // a null handle is ignored
}

void Device::Impl::collectGarbage()
{
    if (pendingDestructions.empty())
    {
        return;
    }
    const u64 completed = completedFrameValue();
    const u64 completedUploads = completedUploadValue();
    usize kept = 0;
    for (const PendingDestruction& objects : pendingDestructions)
    {
        if (objects.frameValue <= completed && objects.uploadValue <= completedUploads)
        {
            destroyNow(objects);
        }
        else
        {
            pendingDestructions[kept++] = objects;
        }
    }
    pendingDestructions.resize(kept);
}

bool Device::Impl::beginImmediateCommands()
{
    KAY_ASSERT_MSG(!insideSubmitImmediate, "uploads and readbacks cannot be recorded inside submitImmediate");
    if (immediateRecording)
    {
        return true;
    }
    if (immediatePool == VK_NULL_HANDLE)
    {
        VkCommandPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        poolInfo.queueFamilyIndex = graphicsQueueFamily;
        if (!succeeded(vkCreateCommandPool(device.device, &poolInfo, nullptr, &immediatePool),
                       "vkCreateCommandPool (immediate)"))
        {
            return false;
        }
        VkCommandBufferAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocateInfo.commandPool = immediatePool;
        allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocateInfo.commandBufferCount = 1;
        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        if (!succeeded(vkAllocateCommandBuffers(device.device, &allocateInfo, &immediateCommands),
                       "vkAllocateCommandBuffers (immediate)") ||
            !succeeded(vkCreateFence(device.device, &fenceInfo, nullptr, &immediateFence),
                       "vkCreateFence (immediate)"))
        {
            return false;
        }
    }

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (!succeeded(vkBeginCommandBuffer(immediateCommands, &beginInfo), "vkBeginCommandBuffer (immediate)"))
    {
        return false;
    }
    // Frames in flight may still read the buffers about to be written (or write the ones about to be read):
    // the copies wait for all the work submitted before them. A full stall, acceptable while uploads block
    // the CPU anyway.
    VkMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(immediateCommands, &dependency);
    immediateRecording = true;
    return true;
}

void Device::Impl::submitImmediateCommandsAndWait(VkCommandBuffer last)
{
    KAY_PROFILE_ZONE("Submit uploads and wait");
    KAY_ASSERT(immediateRecording);
    KAY_ASSERT_MSG(!insideSubmitImmediate, "uploads and readbacks cannot be recorded inside submitImmediate");

    // Everything these commands wrote becomes visible to every later command on the queue, the frames'
    // included, and to the host once the fence is signalled (readback).
    VkMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask =
        VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    const VkCommandBuffer commands = last != VK_NULL_HANDLE ? last : immediateCommands;
    vkCmdPipelineBarrier2(commands, &dependency);

    completeCommands(immediateParts, commands);
    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.commandBufferInfoCount = static_cast<u32>(immediateParts.complete.size());
    submit.pCommandBufferInfos = immediateParts.complete.data();
    // They may hold the barriers that acquire what the uploads have copied (finishUploadsNow).
    VkSemaphoreSubmitInfo uploadWait{};
    if (immediateUploadWait > 0)
    {
        uploadWait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        uploadWait.semaphore = uploadTimeline;
        uploadWait.value = immediateUploadWait;
        uploadWait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        submit.waitSemaphoreInfoCount = 1;
        submit.pWaitSemaphoreInfos = &uploadWait;
        immediateUploadWait = 0;
    }
    if (const VkResult submitted = vkQueueSubmit2(graphicsQueue, 1, &submit, immediateFence);
        submitted != VK_SUCCESS)
    {
        failed("vkQueueSubmit2 (immediate)", submitted);
    }
    if (const VkResult waited =
            vkWaitForFences(device.device, 1, &immediateFence, VK_TRUE, std::numeric_limits<u64>::max());
        waited != VK_SUCCESS)
    {
        failed("Waiting for immediate commands", waited);
    }
    if (const VkResult reset = vkResetFences(device.device, 1, &immediateFence); reset != VK_SUCCESS)
    {
        failed("vkResetFences", reset);
    }
    if (const VkResult reset = vkResetCommandPool(device.device, immediatePool, 0); reset != VK_SUCCESS)
    {
        failed("vkResetCommandPool (immediate)", reset);
    }
    immediateParts.complete.clear();
    immediateRecording = false;
    stagingOffset = 0; // the GPU has read every staged byte
}

bool Device::Impl::createMappedBuffer(u64 size, const char* name, BufferRecord& record)
{
    if (record.buffer != VK_NULL_HANDLE)
    {
        return true;
    }
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    allocation.flags =
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    allocation.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    VmaAllocationInfo allocated{};
    const VkResult result =
        vmaCreateBuffer(allocator, &bufferInfo, &allocation, &record.buffer, &record.allocation, &allocated);
    if (result != VK_SUCCESS)
    {
        logError("Cannot create the buffer '{}' of {:.0f} MiB: {}", name, toMiB(size), toString(result));
        record = BufferRecord{};
        return false;
    }
    countAllocation(record.allocation, MemoryCategory::Staging);
    record.size = size;
    record.mapped = static_cast<std::byte*>(allocated.pMappedData);
    record.memory = MemoryType::Upload;
    setDebugName(VK_OBJECT_TYPE_BUFFER, std::bit_cast<u64>(record.buffer), name);
    // Usually system memory, but on some GPUs (and on llvmpipe) every heap counts as video memory.
    checkMemoryBudget();
    return true;
}

void Device::Impl::videoMemoryTotals(u64& reserved, u64& used, u64& driverBudget) const
{
    reserved = 0;
    used = 0;
    driverBudget = 0;
    if (allocator == VK_NULL_HANDLE)
    {
        return;
    }
    const VkPhysicalDeviceMemoryProperties* memory = nullptr;
    vmaGetMemoryProperties(allocator, &memory);
    std::array<VmaBudget, VK_MAX_MEMORY_HEAPS> budgets{};
    vmaGetHeapBudgets(allocator, budgets.data());
    for (u32 heap = 0; heap < memory->memoryHeapCount; ++heap)
    {
        if ((memory->memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) == 0)
        {
            continue;
        }
        reserved += budgets[heap].statistics.blockBytes;
        used += budgets[heap].statistics.allocationBytes;
        driverBudget += budgets[heap].budget;
    }
}

void Device::Impl::checkMemoryBudget()
{
    u64 reserved = 0;
    u64 used = 0;
    u64 driverBudget = 0;
    videoMemoryTotals(reserved, used, driverBudget);

    if (simulatedBudget > 0)
    {
        if (reserved > simulatedBudget)
        {
            ++budgetOverruns;
            if (!overSimulatedBudget)
            {
                logError(
                    "Video memory over the simulated budget: {:.1f} MiB reserved, budget {:.0f} MiB ({})",
                    toMiB(reserved), toMiB(simulatedBudget), kBudgetVariable);
            }
            overSimulatedBudget = true;
        }
        else
        {
            overSimulatedBudget = false;
        }
    }
    // Over the driver's own estimate the GPU starts moving memory around, or allocations fail: worth a
    // warning even without a simulated budget.
    if (driverBudget > 0 && reserved > driverBudget)
    {
        if (!overDriverBudget)
        {
            logWarn("Video memory over the driver's budget: {:.1f} MiB reserved, budget {:.1f} MiB",
                    toMiB(reserved), toMiB(driverBudget));
        }
        overDriverBudget = true;
    }
    else
    {
        overDriverBudget = false;
    }
}

BufferHandle Device::createBuffer(const BufferDesc& desc)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    if (desc.size == 0)
    {
        logError("Cannot create buffer '{}': the size must be greater than zero", desc.debugName);
        return {};
    }
    KAY_ASSERT_MSG(!desc.rayGeometry || impl.rayQueries, "createBuffer: this device has no ray queries");

    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = desc.size;
    bufferInfo.usage = bufferUsage(desc);
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    const VmaAllocationCreateInfo allocation = allocationInfo(desc.memory);

    BufferRecord record;
    record.size = desc.size;
    record.memory = desc.memory;
    record.indexData = desc.indexData;
    record.rayGeometry = desc.rayGeometry;
    VmaAllocationInfo allocated{};
    const VkResult result = vmaCreateBuffer(impl.allocator, &bufferInfo, &allocation, &record.buffer,
                                            &record.allocation, &allocated);
    if (result != VK_SUCCESS)
    {
        logError("Cannot create buffer '{}' ({} bytes, {}): {}", desc.debugName, desc.size,
                 toString(desc.memory), toString(result));
        return {};
    }
    impl.countAllocation(record.allocation, bufferCategory(desc.memory));
    record.mapped = static_cast<std::byte*>(allocated.pMappedData);

    VkBufferDeviceAddressInfo addressInfo{};
    addressInfo.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
    addressInfo.buffer = record.buffer;
    record.address = vkGetBufferDeviceAddress(impl.device.device, &addressInfo);
    impl.setDebugName(VK_OBJECT_TYPE_BUFFER, std::bit_cast<u64>(record.buffer), desc.debugName);

    const BufferHandle handle = impl.buffers.emplace(record);
    impl.checkMemoryBudget();
    return handle;
}

void Device::destroyBuffer(BufferHandle buffer)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const BufferRecord* record = impl.buffers.get(buffer);
    if (record == nullptr)
    {
        return;
    }
    // A recorded upload may still copy into the buffer: those copies must run before it goes. Inside
    // submitImmediate there are none (it submits them first), and the buffer waits for its commands.
    if (impl.immediateRecording && !impl.insideSubmitImmediate)
    {
        impl.submitImmediateCommandsAndWait();
    }
    PendingDestruction objects;
    objects.buffer = record->buffer;
    objects.allocation = record->allocation;
    objects.uploadValue = record->uploadValue;
    impl.cancelUploads(buffer, {});
    impl.buffers.remove(buffer);
    impl.releaseLater(objects);
}

bool Device::isAlive(BufferHandle buffer) const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->buffers.contains(buffer);
}

u64 Device::bufferSize(BufferHandle buffer) const
{
    KAY_ASSERT(m_impl != nullptr);
    const BufferRecord* record = m_impl->buffers.get(buffer);
    KAY_ASSERT_MSG(record != nullptr, "bufferSize: invalid or stale buffer handle");
    return record->size;
}

u64 Device::bufferAddress(BufferHandle buffer) const
{
    KAY_ASSERT(m_impl != nullptr);
    const BufferRecord* record = m_impl->buffers.get(buffer);
    KAY_ASSERT_MSG(record != nullptr, "bufferAddress: invalid or stale buffer handle");
    return record->address;
}

std::span<std::byte> Device::mappedMemory(BufferHandle buffer)
{
    KAY_ASSERT(m_impl != nullptr);
    const BufferRecord* record = m_impl->buffers.get(buffer);
    KAY_ASSERT_MSG(record != nullptr, "mappedMemory: invalid or stale buffer handle");
    if (record->mapped == nullptr)
    {
        return {};
    }
    return {record->mapped, static_cast<usize>(record->size)};
}

bool Device::uploadBuffer(BufferHandle buffer, u64 offset, std::span<const std::byte> data)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const BufferRecord* record = impl.buffers.get(buffer);
    KAY_ASSERT_MSG(record != nullptr, "uploadBuffer: invalid or stale buffer handle");
    KAY_ASSERT_MSG(!impl.isUploading(buffer, offset, data.size()),
                   "uploadBuffer: an upload that does not wait is writing these bytes");
    if (!rangeFits(offset, data.size(), record->size))
    {
        logError("uploadBuffer: {} bytes at offset {} do not fit a buffer of {} bytes", data.size(), offset,
                 record->size);
        return false;
    }
    if (data.empty())
    {
        return true;
    }
    if (!impl.createMappedBuffer(kStagingBufferSize, "Staging buffer", impl.staging))
    {
        return false;
    }

    // Copy through the staging buffer in pieces: a full staging buffer is submitted and reused.
    const VkBuffer destination = record->buffer;
    u64 copied = 0;
    while (copied < data.size())
    {
        if (impl.stagingOffset >= kStagingBufferSize)
        {
            impl.submitImmediateCommandsAndWait();
        }
        if (!impl.beginImmediateCommands())
        {
            return false;
        }
        const u64 chunk = std::min<u64>(data.size() - copied, kStagingBufferSize - impl.stagingOffset);
        std::memcpy(impl.staging.mapped + impl.stagingOffset, data.data() + copied,
                    static_cast<usize>(chunk));
        VkBufferCopy region{};
        region.srcOffset = impl.stagingOffset;
        region.dstOffset = offset + copied;
        region.size = chunk;
        vkCmdCopyBuffer(impl.immediateCommands, impl.staging.buffer, destination, 1, &region);
        impl.stagingOffset = alignUp(impl.stagingOffset + chunk, kStagingAlignment);
        copied += chunk;
    }
    return true;
}

void Device::flushUploads()
{
    KAY_ASSERT(m_impl != nullptr);
    if (m_impl->immediateRecording)
    {
        m_impl->submitImmediateCommandsAndWait();
    }
}

bool Device::readBuffer(BufferHandle buffer, u64 offset, std::span<std::byte> out)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const BufferRecord* record = impl.buffers.get(buffer);
    KAY_ASSERT_MSG(record != nullptr, "readBuffer: invalid or stale buffer handle");
    KAY_ASSERT_MSG(!impl.isUploading(buffer, offset, out.size()),
                   "readBuffer: an upload that does not wait is writing these bytes");
    if (!rangeFits(offset, out.size(), record->size))
    {
        logError("readBuffer: {} bytes at offset {} do not fit a buffer of {} bytes", out.size(), offset,
                 record->size);
        return false;
    }
    if (out.empty())
    {
        return true;
    }

    // Pending uploads and frames in flight may still write the buffer.
    flushUploads();
    waitIdle();
    if (record->mapped != nullptr)
    {
        std::memcpy(out.data(), record->mapped + offset, out.size());
        return true;
    }

    // Video memory is copied into a temporary Readback buffer first. createBuffer may move the records, so
    // only the Vulkan handle of the source is kept.
    const VkBuffer source = record->buffer;
    BufferDesc readbackDesc;
    readbackDesc.size = out.size();
    readbackDesc.memory = MemoryType::Readback;
    readbackDesc.debugName = "readBuffer";
    const BufferHandle readback = createBuffer(readbackDesc);
    if (!readback.isValid())
    {
        return false;
    }
    const BufferRecord* target = impl.buffers.get(readback);
    if (!impl.beginImmediateCommands())
    {
        destroyBuffer(readback);
        return false;
    }
    VkBufferCopy region{};
    region.srcOffset = offset;
    region.dstOffset = 0;
    region.size = out.size();
    vkCmdCopyBuffer(impl.immediateCommands, source, target->buffer, 1, &region);
    impl.submitImmediateCommandsAndWait();
    std::memcpy(out.data(), target->mapped, out.size());
    destroyBuffer(readback);
    return true;
}

MemoryStats Device::memoryStats() const
{
    KAY_ASSERT(m_impl != nullptr);
    const Impl& impl = *m_impl;
    MemoryStats stats;
    u64 driverBudget = 0;
    impl.videoMemoryTotals(stats.videoMemoryReserved, stats.videoMemoryUsed, driverBudget);
    stats.videoMemoryByCategory = impl.videoMemoryByCategory;
    stats.budgetSimulated = impl.simulatedBudget > 0;
    stats.videoMemoryBudget = stats.budgetSimulated ? impl.simulatedBudget : driverBudget;
    stats.liveBuffers = impl.buffers.size();
    impl.textures.forEach(
        [&stats](TextureHandle, const TextureRecord& record)
        {
            if (!record.destroyed && !record.swapchainImage)
            {
                ++stats.liveTextures;
            }
        });
    stats.pendingDestructions = static_cast<u32>(impl.pendingDestructions.size());
    return stats;
}

u32 Device::memoryBudgetOverruns() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->budgetOverruns;
}

} // namespace kay::rhi

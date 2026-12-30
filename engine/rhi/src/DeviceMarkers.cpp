// SPDX-License-Identifier: MIT
// GPU markers, which tell how far the GPU got in a frame, and the report of a lost device.
//
// A marker is written by the GPU itself, when it begins and when it has finished a part of the frame, into a
// place the CPU can still read after the device is lost. Vulkan has no common way:
// - VK_AMD_buffer_marker (AMD, on Mesa too) writes numbers into a buffer: each marker of a frame slot has two
// of
//   them, and holds the number of the frame that wrote it. So nothing has to be cleared between frames, and a
//   number left by an older frame is told apart. They can be read at any time.
// - VK_NV_device_diagnostic_checkpoints (NVIDIA) keeps the last checkpoint each pipeline stage has reached,
//   and gives it only once the device is lost.
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::rhi
{
namespace
{

// The two numbers of marker `marker` of frame slot `slot` in the marker buffer: begun first, then finished.
constexpr u32 kNumbersPerMarker = 2;

[[nodiscard]] constexpr usize markerNumber(usize slot, u32 marker, bool finished)
{
    return (slot * kMaxGpuMarkers + marker) * kNumbersPerMarker + (finished ? 1 : 0);
}

// What the buffer holds once the GPU has passed a marker of `frame`. Never 0, the number of an untouched
// marker, for the first 4 billion frames.
[[nodiscard]] constexpr u32 frameMark(u64 frame)
{
    return static_cast<u32>(frame);
}

// A checkpoint as the driver keeps it, a pointer that nobody reads through. The later a checkpoint is
// recorded the greater its number: frame, then marker, then begun or finished.
[[nodiscard]] constexpr u64 checkpointNumber(u64 frame, u32 marker, bool finished)
{
    return (frame * kMaxGpuMarkers + marker) * kNumbersPerMarker + (finished ? 1 : 0);
}

[[nodiscard]] std::string_view describe(VkDeviceFaultAddressTypeEXT type)
{
    switch (type)
    {
        case VK_DEVICE_FAULT_ADDRESS_TYPE_NONE_EXT:
            return "unknown access";
        case VK_DEVICE_FAULT_ADDRESS_TYPE_READ_INVALID_EXT:
            return "invalid read";
        case VK_DEVICE_FAULT_ADDRESS_TYPE_WRITE_INVALID_EXT:
            return "invalid write";
        case VK_DEVICE_FAULT_ADDRESS_TYPE_EXECUTE_INVALID_EXT:
            return "invalid execution";
        case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_UNKNOWN_EXT:
            return "instruction pointer, unknown error";
        case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_INVALID_EXT:
            return "instruction pointer, invalid instruction";
        case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_FAULT_EXT:
            return "instruction pointer, faulting instruction";
        default:
            return "other access";
    }
}

} // namespace

std::string toString(const FrameProgress& progress)
{
    std::string text = std::format("frame {}: ", progress.frameNumber);
    const usize start = text.size();
    for (const auto& [state, label] :
         {std::pair{GpuMarkerState::Finished, "finished "}, std::pair{GpuMarkerState::Running, "running "},
          std::pair{GpuMarkerState::Waiting, "not begun "}})
    {
        bool first = true;
        for (const GpuMarkerStatus& marker : progress.markers)
        {
            if (marker.state != state)
            {
                continue;
            }
            if (first)
            {
                text += text.size() > start ? "; " : "";
                text += label;
            }
            text += first ? "" : ", ";
            text += marker.name;
            first = false;
        }
    }
    if (text.size() == start)
    {
        text += "no markers";
    }
    return text;
}

bool Device::Impl::createMarkerResources()
{
    if (markerMethod != GpuMarkerMethod::BufferMarkers)
    {
        return true;
    }
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = markerNumber(kFramesInFlight, 0, false) * sizeof(u32);
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    // Dedicated: its kind of memory is no other resource's, and a shared block would reserve MiB for 1 KiB.
    allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT |
                       VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    allocation.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (deviceCoherentMemory)
    {
        // A GPU that stops in the middle of its work never flushes its caches: what it wrote must not stay in
        // there.
        allocation.requiredFlags |= VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD;
    }
    VmaAllocationInfo allocated{};
    const VkResult result = vmaCreateBuffer(allocator, &bufferInfo, &allocation, &markerBuffer.buffer,
                                            &markerBuffer.allocation, &allocated);
    if (result != VK_SUCCESS)
    {
        logError("Cannot create the buffer of the GPU markers: {}", toString(result));
        markerBuffer = BufferRecord{};
        return false;
    }
    countAllocation(markerBuffer.allocation, MemoryCategory::Staging);
    markerBuffer.size = bufferInfo.size;
    markerBuffer.mapped = static_cast<std::byte*>(allocated.pMappedData);
    markerBuffer.memory = MemoryType::Readback;
    std::fill_n(markerBuffer.mapped, bufferInfo.size, std::byte{0});
    setDebugName(VK_OBJECT_TYPE_BUFFER, std::bit_cast<u64>(markerBuffer.buffer), "GPU markers");
    return true;
}

void Device::Impl::recordMarker(VkCommandBuffer commands, u32 marker, bool finished) const
{
    const u64 frame = submittedFrames + 1; // the one being recorded
    switch (markerMethod)
    {
        case GpuMarkerMethod::None:
            break;
        case GpuMarkerMethod::BufferMarkers:
            // Begun: as soon as the GPU reads the command. Finished: once all the work before it is done.
            vkCmdWriteBufferMarker2AMD(
                commands,
                finished ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                markerBuffer.buffer, markerNumber(frameSlot, marker, finished) * sizeof(u32),
                frameMark(frame));
            break;
        case GpuMarkerMethod::Checkpoints:
            vkCmdSetCheckpointNV(commands, reinterpret_cast<const void*>(static_cast<std::uintptr_t>(
                                               checkpointNumber(frame, marker, finished))));
            break;
    }
}

std::vector<FrameProgress> Device::Impl::gpuProgress(bool deviceLost) const
{
    // The last checkpoints begun and finished; the buffer's numbers are looked up below, one by one.
    u64 lastBegun = 0;
    u64 lastFinished = 0;
    if (markerMethod == GpuMarkerMethod::Checkpoints)
    {
        if (!deviceLost)
        {
            return {}; // Vulkan gives the checkpoints of a lost device only
        }
        u32 count = 0;
        vkGetQueueCheckpointData2NV(graphicsQueue, &count, nullptr);
        std::vector<VkCheckpointData2NV> checkpoints(count);
        for (VkCheckpointData2NV& checkpoint : checkpoints)
        {
            checkpoint = {};
            checkpoint.sType = VK_STRUCTURE_TYPE_CHECKPOINT_DATA_2_NV;
        }
        vkGetQueueCheckpointData2NV(graphicsQueue, &count, checkpoints.data());
        for (const VkCheckpointData2NV& checkpoint : checkpoints)
        {
            const u64 number = reinterpret_cast<std::uintptr_t>(checkpoint.pCheckpointMarker);
            lastBegun = std::max(lastBegun, number);
            if (checkpoint.stage == VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT)
            {
                lastFinished = std::max(lastFinished, number);
            }
        }
    }
    else if (markerMethod == GpuMarkerMethod::None)
    {
        return {};
    }

    const auto passed = [this, lastBegun, lastFinished](usize slot, u64 frame, u32 marker, bool finished)
    {
        if (markerMethod == GpuMarkerMethod::Checkpoints)
        {
            return checkpointNumber(frame, marker, finished) <= (finished ? lastFinished : lastBegun);
        }
        // volatile: the GPU writes it, whatever the compiler knows.
        const volatile u32* const numbers = reinterpret_cast<const volatile u32*>(markerBuffer.mapped);
        return numbers[markerNumber(slot, marker, finished)] == frameMark(frame);
    };

    std::vector<FrameProgress> frameProgress;
    for (usize slot = 0; slot < frames.size(); ++slot)
    {
        const FrameSlot& recorded = frames[slot];
        // The current frame counts from its submission on, though the present that follows can still fail.
        // Before, its slot has the number of an older frame and the markers of the new one.
        const bool recordingNow =
            frameInProgress && slot == frameSlot && recorded.completionValue != submittedFrames;
        if (recorded.completionValue == 0 || recordingNow)
        {
            continue; // nothing of it is on the GPU
        }
        FrameProgress& progress = frameProgress.emplace_back();
        progress.frameNumber = recorded.completionValue;
        for (u32 marker = 0; marker < recorded.markerCount; ++marker)
        {
            GpuMarkerState state = GpuMarkerState::Waiting;
            if (passed(slot, progress.frameNumber, marker, true))
            {
                state = GpuMarkerState::Finished;
            }
            else if (passed(slot, progress.frameNumber, marker, false))
            {
                state = GpuMarkerState::Running;
            }
            progress.markers.push_back({recorded.markerNames[marker], state});
        }
    }
    std::sort(frameProgress.begin(), frameProgress.end(),
              [](const FrameProgress& a, const FrameProgress& b) { return a.frameNumber < b.frameNumber; });
    return frameProgress;
}

void Device::Impl::reportDeviceLost() const
{
    logError(
        "The GPU stopped working on the engine's commands. Usually a shader that never ends, or one that "
        "reads or writes memory it should not");
    const std::vector<FrameProgress> lastFrames = gpuProgress(true);
    for (const FrameProgress& progress : lastFrames)
    {
        logError("GPU progress, {}", toString(progress));
    }
    if (lastFrames.empty())
    {
        logError("GPU progress unknown: {}", markerMethod == GpuMarkerMethod::None
                                                 ? "no GPU markers on this device"
                                                 : "no frame had been submitted");
    }
    if (!deviceFaultInfo)
    {
        return;
    }

    VkDeviceFaultCountsEXT counts{};
    counts.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT;
    if (const VkResult result = vkGetDeviceFaultInfoEXT(device.device, &counts, nullptr);
        result != VK_SUCCESS)
    {
        logError("The driver does not say what went wrong: {}", toString(result));
        return;
    }
    std::vector<VkDeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
    std::vector<VkDeviceFaultVendorInfoEXT> vendorInfos(counts.vendorInfoCount);
    counts.vendorBinarySize = 0; // a dump for the vendor's own tools: not asked for
    VkDeviceFaultInfoEXT info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT;
    info.pAddressInfos = addresses.data();
    info.pVendorInfos = vendorInfos.data();
    if (const VkResult result = vkGetDeviceFaultInfoEXT(device.device, &counts, &info);
        result != VK_SUCCESS && result != VK_INCOMPLETE)
    {
        logError("The driver does not say what went wrong: {}", toString(result));
        return;
    }
    info.description[std::size(info.description) - 1] = '\0';
    logError("The driver says: {}", info.description[0] != '\0' ? info.description : "nothing");
    for (const VkDeviceFaultAddressInfoEXT& address : std::span(addresses).first(counts.addressInfoCount))
    {
        // The driver knows the address up to a power of two.
        const u64 precision = std::max<u64>(address.addressPrecision, 1);
        const u64 first = address.reportedAddress & ~(precision - 1);
        logError("  {} between 0x{:x} and 0x{:x}", describe(address.addressType), first,
                 first + precision - 1);
    }
    for (VkDeviceFaultVendorInfoEXT& vendor : std::span(vendorInfos).first(counts.vendorInfoCount))
    {
        vendor.description[std::size(vendor.description) - 1] = '\0';
        logError("  {}: code 0x{:x}, data 0x{:x}", &vendor.description[0], vendor.vendorFaultCode,
                 vendor.vendorFaultData);
    }
}

void Device::Impl::failed(std::string_view call, VkResult result) const
{
    if (result == VK_ERROR_DEVICE_LOST)
    {
        reportDeviceLost();
    }
    panic("{} failed: {}", call, toString(result));
}

void Device::Impl::waitUntilIdle()
{
    const VkResult result = vkDeviceWaitIdle(device.device);
    if (result == VK_SUCCESS)
    {
        return;
    }
    // Once: the destructor waits again, and the device stays lost.
    if (result == VK_ERROR_DEVICE_LOST && !std::exchange(deviceLostReported, true))
    {
        reportDeviceLost();
    }
    logError("vkDeviceWaitIdle failed: {}", toString(result));
}

std::vector<FrameProgress> Device::gpuProgress() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->gpuProgress(false);
}

bool Device::gpuMarkersSupported() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->markerMethod != GpuMarkerMethod::None;
}

} // namespace kay::rhi

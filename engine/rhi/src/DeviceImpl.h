// SPDX-License-Identifier: MIT
// Private to rhi: the state behind Device, shared by the files that implement it.
//   Device.cpp        instance, GPU selection, device, swapchain, frame loop
//   DeviceMemory.cpp  VMA, buffers, uploads and readback, deferred destruction, memory budget
#pragma once

#include <array>
#include <atomic>
#include <string_view>
#include <vector>

#include "Vma.h"
#include "VulkanCommon.h"
#include "kay/core/Handle.h"
#include "kay/core/Log.h"
#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Device.h"

namespace kay::rhi
{

// Vulkan 1.3 is the minimum (ARCHITECTURE.md §2): dynamic rendering, synchronization2 and maintenance4 are
// core.
inline constexpr u32 kRequiredApiMajor = 1;
inline constexpr u32 kRequiredApiMinor = 3;

// Frames the CPU may record while the GPU still works on earlier ones (ARCHITECTURE.md §4).
inline constexpr u32 kFramesInFlight = 2;

// Size of the staging buffer that uploads go through. Bigger uploads are split; a full buffer is flushed.
inline constexpr u64 kStagingBufferSize = 32ull * 1024 * 1024;

// Logs a failed Vulkan call. Returns true when `result` is VK_SUCCESS.
[[nodiscard]] inline bool succeeded(VkResult result, std::string_view call)
{
    if (result == VK_SUCCESS)
    {
        return true;
    }
    logError("{} failed: {}", call, toString(result));
    return false;
}

// Warnings and errors received by the debug messenger callback, which may run on any thread.
struct DebugMessageCounters
{
    // From the validation layer.
    std::atomic<u32> validation{0};
    // From the Vulkan loader: usually a problem of the installed drivers or layers.
    std::atomic<u32> loader{0};
};

struct BufferRecord
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    u64 size = 0;
    u64 address = 0;             // GPU address of the first byte
    std::byte* mapped = nullptr; // CPU address for Upload and Readback memory, null for GpuOnly
    MemoryType memory = MemoryType::GpuOnly;
};

// Vulkan objects released by the engine but possibly still in use by frames in flight.
struct PendingDestruction
{
    // Destroyed once the frame timeline reaches this value.
    u64 frameValue = 0;
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
};

struct Device::Impl
{
    // Per-frame resources, reused every kFramesInFlight frames.
    struct FrameSlot
    {
        VkCommandPool commandPool = VK_NULL_HANDLE;
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        // Signalled when the acquired swapchain image is ready to be drawn; this slot's submit waits for it.
        VkSemaphore imageAcquired = VK_NULL_HANDLE;
        // Frame timeline value reached when this slot's last submission has finished; 0 = never submitted.
        u64 completionValue = 0;
    };

    Impl() = default;
    ~Impl();
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;

    // Device.cpp
    [[nodiscard]] bool createInstance(const DeviceDesc& desc);
    [[nodiscard]] bool createSurface(const platform::Window& window);
    [[nodiscard]] bool createDevice();
    [[nodiscard]] bool createFrameResources();
    // Builds the swapchain for `drawableSize`, replacing the current one. False when there is nothing to
    // present to right now (zero-sized surface) or on failure (logged); the next beginFrame tries again.
    [[nodiscard]] bool rebuildSwapchain(platform::Extent2D drawableSize);
    void destroySwapchainImages();

    // DeviceMemory.cpp
    // Reads KAY_VRAM_BUDGET_MB. False, after logging why, when the value is not a positive number of MiB.
    [[nodiscard]] bool readSimulatedBudget();
    [[nodiscard]] bool createAllocator();
    // Destroys every buffer, pending destruction and upload resource, then the allocator. The GPU must be
    // idle.
    void destroyMemoryResources();
    // Names a Vulkan object for RenderDoc and validation messages; no-op without VK_EXT_debug_utils.
    void setDebugName(VkObjectType type, u64 handle, std::string_view name) const;
    // Frame timeline value after which an object released now is no longer used by any frame.
    [[nodiscard]] u64 retireFrameValue() const;
    // Frames the GPU has finished.
    [[nodiscard]] u64 completedFrameValue() const;
    // Queues the objects for destruction, or destroys them now when no frame can still use them. Sets
    // objects.frameValue.
    void releaseLater(PendingDestruction objects);
    void destroyNow(const PendingDestruction& objects);
    // Destroys the pending objects whose frames have finished on the GPU.
    void collectGarbage();
    // Starts recording into the immediate command buffer, unless it is already recording. The commands
    // recorded wait for all the work submitted before them (frames in flight included).
    [[nodiscard]] bool beginImmediateCommands();
    // Submits the immediate command buffer and waits for it; panics if the GPU fails. Its writes are visible
    // to the work submitted after it and to the CPU.
    void submitImmediateCommandsAndWait();
    // Creates the staging buffer, on the first upload.
    [[nodiscard]] bool createStagingBuffer();
    // Sums the VMA statistics of the device-local heaps.
    void videoMemoryTotals(u64& reserved, u64& used, u64& driverBudget) const;
    // Called after each allocation: logs and counts when the engine goes over budget.
    void checkMemoryBudget();

    vkb::Instance instance;
    VkSurfaceKHR surface = VK_NULL_HANDLE; // null for a headless device
    vkb::Device device;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    u32 graphicsQueueFamily = 0;
    GpuInfo gpuInfo;
    bool validationEnabled = false;
    // VK_EXT_debug_utils is enabled: objects get debug names.
    bool debugUtilsEnabled = false;
    // Incremented by the debug messenger callback. Its address is the messenger's user data, so Impl never
    // moves (Device holds it through a pointer).
    DebugMessageCounters debugMessages;

    // Swapchain and frames (Device.cpp).
    bool vsync = true;
    vkb::Swapchain swapchain;
    std::vector<VkImage> swapchainImages;
    std::vector<VkImageView> swapchainViews;
    // One per swapchain image: signalled by the submit that draws the image, waited on by its present. Per
    // image and not per frame slot, because only re-acquiring an image proves that its previous present no
    // longer waits on the semaphore.
    std::vector<VkSemaphore> renderFinished;
    platform::Extent2D requestedExtent; // drawable size the current swapchain was built for
    bool swapchainOutdated = false;     // the window system asked for a new swapchain

    std::array<FrameSlot, kFramesInFlight> frames{};
    // Timeline semaphore that counts finished frames: it reaches n when the n-th submitted frame is done.
    VkSemaphore frameTimeline = VK_NULL_HANDLE;
    u64 submittedFrames = 0;
    u32 frameSlot = 0;  // index into frames for the current frame
    u32 imageIndex = 0; // swapchain image acquired for the current frame
    bool frameInProgress = false;

    // Memory (DeviceMemory.cpp).
    VmaAllocator allocator = VK_NULL_HANDLE;
    bool memoryBudgetExtension = false; // VK_EXT_memory_budget is enabled
    u64 simulatedBudget = 0;            // bytes, from KAY_VRAM_BUDGET_MB; 0 = no simulated budget
    bool overSimulatedBudget = false;   // the last allocation left the engine over the simulated budget
    bool overDriverBudget = false;      // the engine is over the driver's budget (warned once per crossing)
    u32 budgetOverruns = 0;
    HandlePool<BufferRecord, BufferTag> buffers;
    std::vector<PendingDestruction> pendingDestructions;

    // Command buffer for work outside the frames (uploads, readback): recorded, submitted and waited for.
    VkCommandPool immediatePool = VK_NULL_HANDLE;
    VkCommandBuffer immediateCommands = VK_NULL_HANDLE;
    VkFence immediateFence = VK_NULL_HANDLE;
    bool immediateRecording = false;
    // Host-visible buffer that uploads are copied into, created on the first upload.
    BufferRecord staging;
    u64 stagingOffset = 0; // first free byte of the staging buffer
};

} // namespace kay::rhi

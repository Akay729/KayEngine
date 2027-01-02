// SPDX-License-Identifier: MIT
// Private to rhi: the state behind Device, shared by the files that implement it.
//   Device.cpp          instance, GPU selection, device, swapchain, frame loop and frame timing
//   DeviceMarkers.cpp   GPU markers, the report of a lost device
//   DeviceMemory.cpp    VMA, buffers, uploads and readback, deferred destruction, memory budget
//   DeviceUpload.cpp    uploads that do not wait, on the transfer queue where there is one
//   DeviceTexture.cpp   textures, the bindless descriptor set, samplers, the pipeline layout
//   DevicePipeline.cpp  graphics and compute pipelines, the pipeline cache
//   CommandList.cpp     command recording, GPU timers, submitImmediate
//   GpuProfiler.cpp     the GPU timers as zones of the profiler, only in the builds with it
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "GpuProfiler.h"
#include "Vma.h"
#include "VulkanCommon.h"
#include "kay/core/Handle.h"
#include "kay/core/Log.h"
#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/rhi/Bindless.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::rhi
{

// Vulkan 1.3 is the minimum (ARCHITECTURE.md §2): dynamic rendering, synchronization2 and maintenance4 are
// core.
inline constexpr u32 kRequiredApiMajor = 1;
inline constexpr u32 kRequiredApiMinor = 3;

// Queries of a frame slot's timestamp pool: the whole frame first, then a begin and an end for each GPU
// timer.
inline constexpr u32 kFrameBeginQuery = 0;
inline constexpr u32 kFrameEndQuery = 1;
inline constexpr u32 kTimestampQueryCount = 2 + 2 * kMaxGpuTimers;

// The begin query of GPU timer `timer`; its end query is the next one.
[[nodiscard]] constexpr u32 timerBeginQuery(u32 timer)
{
    return 2 + 2 * timer;
}

// Size of the staging buffer that uploads go through. Bigger uploads are split; a full buffer is flushed.
inline constexpr u64 kStagingBufferSize = 32ull * 1024 * 1024;

// Size of the ring that the uploads that do not wait go through, and how many batches of them can be on the
// GPU at once (DeviceUpload.cpp).
inline constexpr u64 kUploadRingSize = 32ull * 1024 * 1024;
inline constexpr u32 kUploadBatches = 4;

// Uploads start at offsets aligned to this many bytes in the staging buffer: enough for any copy, including
// the texel size of every format and the 4 bytes that copies into images need.
inline constexpr u64 kStagingAlignment = 16;

[[nodiscard]] constexpr u64 alignUp(u64 value, u64 alignment)
{
    return (value + alignment - 1) / alignment * alignment;
}

// The Vulkan format of `format` (DeviceTexture.cpp).
[[nodiscard]] VkFormat toVkFormat(Format format);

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

// Reads a list with Vulkan's two calls, `query(&count, nullptr)` for the count and then
// `query(&count, data)` for the items. The list can grow between the two calls, and then the second one
// returns VK_INCOMPLETE: on Wayland the surface formats change when the compositor announces its color
// management, and once this made the device fail to start. The query then starts again, a few times at most.
template <typename T, typename Query>
[[nodiscard]] VkResult queryList(std::vector<T>& list, Query query)
{
    constexpr u32 kAttempts = 4;
    VkResult result = VK_INCOMPLETE;
    for (u32 attempt = 0; attempt < kAttempts && result == VK_INCOMPLETE; ++attempt)
    {
        u32 count = 0;
        result = query(&count, nullptr);
        if (result != VK_SUCCESS)
        {
            list.clear();
            return result;
        }
        list.resize(count);
        result = query(&count, list.data());
        list.resize(count);
    }
    return result;
}

// Warnings and errors received by the debug messenger callback, which may run on any thread.
struct DebugMessageCounters
{
    // From the validation layer.
    std::atomic<u32> validation{0};
    // From the Vulkan loader: usually a problem of the installed drivers or layers.
    std::atomic<u32> loader{0};
};

// How the GPU markers are written (DeviceMarkers.cpp).
enum class GpuMarkerMethod : u8
{
    None,          // switched off, or the driver has no extension for them
    BufferMarkers, // VK_AMD_buffer_marker
    Checkpoints,   // VK_NV_device_diagnostic_checkpoints
};

struct BufferRecord
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    u64 size = 0;
    u64 address = 0;             // GPU address of the first byte
    std::byte* mapped = nullptr; // CPU address for Upload and Readback memory, null for GpuOnly
    MemoryType memory = MemoryType::GpuOnly;
    bool indexData = false;   // can be bound as an index buffer
    bool rayGeometry = false; // can be read by the build of an acceleration structure
    // The last batch of uploads that copies into it (UploadBatch::value); 0: none.
    u64 uploadValue = 0;
};

struct AccelerationStructureRecord
{
    VkAccelerationStructureKHR structure = VK_NULL_HANDLE;
    VkBuffer buffer = VK_NULL_HANDLE; // where it is
    VmaAllocation allocation = VK_NULL_HANDLE;
    u64 address = 0;      // for shaders, and for the instances of a scene
    bool isScene = false; // of instances, and not of triangles
};

struct TextureRecord
{
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE; // every mip level
    VmaAllocation allocation = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageAspectFlags aspect = 0;
    u32 width = 0;
    u32 height = 0;
    u32 mipLevels = 1;
    u32 samples = 1;
    u32 layers = 1; // kCubeFaces for a cubemap
    FormatBlock block;
    TextureUsage usage = TextureUsage::None;
    // Layout of every mip level: rhi always moves all the levels together.
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    // destroyTexture was called: the handle is stale for every API, but the slot, and with it the bindless
    // index, stays taken until the GPU has finished with the image (see PendingDestruction::textureSlot).
    bool destroyed = false;
    // A swapchain image: the swapchain owns the image, and the view is destroyed with the swapchain. It has
    // no bindless slot and cannot be destroyed through the texture API.
    bool swapchainImage = false;
    // The last batch of uploads that copies into it (UploadBatch::value); 0: none.
    u64 uploadValue = 0;
};

// A mip level as it is uploaded: rows of pixels, or of blocks for the compressed formats, without padding.
struct LevelLayout
{
    u32 width = 0; // in pixels
    u32 height = 0;
    u32 rowCount = 0;      // of blocks, where a block is one pixel for the formats that are not compressed
    u32 layerRowCount = 0; // of each layer: the rows of a cubemap are those of its faces, one after the other
    u64 rowBytes = 0;

    [[nodiscard]] u64 bytes() const { return rowBytes * rowCount; }
};
[[nodiscard]] LevelLayout levelLayout(const TextureRecord& texture, u32 level); // DeviceTexture.cpp
// The copy of `rows` rows of a level, from `firstRow`, that lie in a buffer at `bufferOffset`.
[[nodiscard]] VkBufferImageCopy rowCopy(const TextureRecord& texture, u32 level, u32 firstRow, u32 rows,
                                        u64 bufferOffset);

// An upload that does not wait, until all its bytes are in the ring: into a buffer or into a texture.
struct UploadRequest
{
    u64 id = 0;
    BufferHandle buffer;
    TextureHandle texture;
    std::shared_ptr<const void> owner; // of the bytes below
    // For a buffer.
    u64 offset = 0;
    std::span<const std::byte> data;
    u64 copied = 0;
    // For a texture: the level and the row (LevelLayout) that come next.
    std::vector<std::span<const std::byte>> levels;
    u32 level = 0;
    u32 row = 0;
    u64 bytesLeft = 0; // not in the ring yet
};

// A command buffer of copies, submitted at once.
struct UploadBatch
{
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    u64 value = 0;            // what it signals on uploadTimeline
    u64 ringEnd = 0;          // the ring is free up to here once it has finished
    u32 finishedRequests = 0; // those whose last bytes it copies
    u64 lastRequest = 0;      // the last of them
    // The other half of the changes of owner that the batch has begun.
    std::vector<VkBufferMemoryBarrier2> bufferAcquires;
    std::vector<VkImageMemoryBarrier2> imageAcquires;
};

// What Device::reloadShaders needs to build a pipeline again: the desc it was created with, whose shader
// spans are left empty, and the hashes of the SPIR-V the pipeline runs now.
struct PipelineSource
{
    GraphicsPipelineDesc graphics; // for a graphics pipeline
    ComputePipelineDesc compute;   // for a compute pipeline
    u64 shaderHash = 0;
    u64 vertexShaderHash = 0; // of GraphicsPipelineDesc::vertexShader; 0 without
};

struct PipelineRecord
{
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineBindPoint bindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    // Target formats of a graphics pipeline, checked against the rendering at each draw.
    std::array<VkFormat, kMaxColorTargets> colorFormats{};
    u32 colorCount = 0;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    u32 samples = 1;        // of a graphics pipeline's targets
    bool depthBias = false; // its depth bias is dynamic state, set by CommandList::setDepthBias
    // Only for a pipeline created with a shader file (shaderPath); null: never reloaded.
    std::unique_ptr<PipelineSource> source;
};

// What a CommandList is recording into, and the state its checks need. The one of the frame and of
// submitImmediate is reset when they begin, the one of a part of a rendering at its beginPart.
struct CommandRecording
{
    VkCommandBuffer commands = VK_NULL_HANDLE; // null: no CommandList may record now
    bool insideRendering = false;
    // The parts of the current rendering (RenderingDesc::parts): `partCount` of them, from `firstPart` of
    // RenderingParts::parts. 0: the draws are recorded here.
    u32 firstPart = 0;
    u32 partCount = 0;
    // For a part of a rendering: begun, and then ended too (commands is null again).
    bool isPart = false;
    bool partEnded = false;
    // Size of the targets of the current rendering, which setScissor stays within.
    u32 renderWidth = 0;
    u32 renderHeight = 0;
    // Target formats and samples of the current rendering.
    std::array<VkFormat, kMaxColorTargets> colorFormats{};
    u32 colorCount = 0;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    u32 samples = 1;
    PipelineHandle pipeline; // the last one bound
    bool indexBufferBound = false;
    // setDepthBias was called, and no pipeline without depthBias has been bound since: as in Vulkan, binding
    // one makes the depth bias undefined.
    bool depthBiasSet = false;
    // The bindless set is bound once per command buffer for each bind point.
    bool graphicsSetBound = false;
    bool computeSetBound = false;
    u32 openDebugLabels = 0; // beginDebugLabel calls not yet ended
};

// A part of a rendering, recorded into a command buffer of its own. Each has its command pool too, since
// Vulkan lets one thread at a time use a pool: then any thread can record any part, and the memory the parts
// take depends on how many they are, not on which thread records which. On its own cache lines, because
// threads write into neighbouring parts at the same time.
//
// The parts are primary command buffers, submitted one after the other: each resumes the rendering that the
// one before suspended. Secondary ones, run by the list that began the rendering, would not know the images
// they draw into: on RADV that made the draws of the test room 20% slower on the GPU
// (Docs/ottimizzazioni.md).
struct alignas(64) RenderingPart
{
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    CommandRecording recording;
};

// The parts of the renderings of a frame, or of a submitImmediate, in the order of the renderings. They are
// kept and used again once the GPU has finished with them. After its parts, each rendering takes one more
// element: the command buffer where the list that began it goes on.
struct RenderingParts
{
    std::vector<std::unique_ptr<RenderingPart>>
        parts; // pointers: a CommandList keeps the address of its part
    u32 used = 0;
    // The command buffers already complete, in the order the GPU runs them. The one being recorded follows.
    std::vector<VkCommandBufferSubmitInfo> complete;
    // The targets of the rendering that is being recorded in parts, for the vkCmdBeginRendering of each. The
    // threads only read them; `rendering` points to the other two.
    std::array<VkRenderingAttachmentInfo, kMaxColorTargets> colorTargets{};
    VkRenderingAttachmentInfo depthTarget{};
    VkRenderingInfo rendering{};
};

// Vulkan objects released by the engine but possibly still in use by frames in flight.
struct PendingDestruction
{
    // Destroyed once the frame timeline reaches this value, and that of the uploads the other.
    u64 frameValue = 0;
    u64 uploadValue = 0;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE; // of the buffer or of the image
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkAccelerationStructureKHR accelerationStructure = VK_NULL_HANDLE; // in `buffer`
    // Slot of a destroyed texture, freed together with the image: only then can a new texture take its
    // bindless index, so a frame in flight never reads a descriptor that has been rewritten.
    TextureHandle textureSlot;
};

struct Device::Impl
{
    // Per-frame resources, reused every kFramesInFlight frames.
    struct FrameSlot
    {
        VkCommandPool commandPool = VK_NULL_HANDLE;
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        RenderingParts renderingParts;
        // Signalled when the acquired swapchain image is ready to be drawn; this slot's submit waits for it.
        VkSemaphore imageAcquired = VK_NULL_HANDLE;
        // Frame timeline value reached when this slot's last submission has finished; 0 = never submitted.
        u64 completionValue = 0;

        // Timing of the slot's last frame. The pool holds kTimestampQueryCount queries (see
        // kFrameBeginQuery); null when the GPU writes no timestamps (gpuTimers).
        VkQueryPool timestampPool = VK_NULL_HANDLE;
        struct Timer
        {
            std::string name; // kept between frames, so assigning a new name rarely allocates
            u32 depth = 0;
        };
        std::array<Timer, kMaxGpuTimers> timers{};
        u32 timerCount = 0;                          // timers begun in the frame
        std::array<u32, kMaxGpuTimers> openTimers{}; // indices into timers of the open ones, innermost last
        u32 openTimerCount = 0;
        // The GPU markers of the slot's last frame, in the order they were recorded. The names are kept
        // between frames, like those of the timers.
        std::array<std::string, kMaxGpuMarkers> markerNames{};
        u32 markerCount = 0;
        bool markerOpen = false; // the last one has not ended yet
        // See the members of FrameTimings with the same names.
        f64 cpuMilliseconds = 0.0;
        bool intervalAvailable = false;
        f64 intervalMilliseconds = 0.0;
        // The frame has been submitted and its times not yet copied into Impl::frameTimings.
        bool timingsPending = false;
    };

    Impl() = default;
    ~Impl();
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;

    // Device.cpp
    [[nodiscard]] bool createInstance(const DeviceDesc& desc);
    // Creates the surface of `target` and remembers the window, which beginFrame asks whether it is
    // minimized.
    [[nodiscard]] bool createSurface(const platform::Window& target);
    [[nodiscard]] bool createDevice();
    // Picks the family of queues for the uploads that do not wait: uploadQueueFamily and what goes with it.
    void chooseUploadFamily(const std::vector<VkQueueFamilyProperties>& families, u32 graphicsFamily);
    [[nodiscard]] bool createFrameResources();
    // Picks the swapchain format, B8G8R8A8_SRGB or else R8G8B8A8_SRGB, so that pipelines can be created
    // before the first frame. False (logged) when the surface offers neither.
    [[nodiscard]] bool chooseSurfaceFormat();
    // Builds the swapchain for `drawableSize`, replacing the current one. False when there is nothing to
    // present to right now (zero-sized surface) or on failure (logged); the next beginFrame tries again.
    [[nodiscard]] bool rebuildSwapchain(platform::Extent2D drawableSize);
    void destroySwapchainImages();
    // Copies the times of the slot's last frame into frameTimings, unless they were copied already. The GPU
    // must have finished the frame.
    void readFrameTimings(FrameSlot& slot);

    // Waits until the GPU has finished the last frame of `slot`, whose resources are then free.
    void waitForSlot(const FrameSlot& slot) const;
    // The wait of the frame-rate limit (Device::setFrameRateLimit).
    void waitForFrameRateLimit();
    // DevicePresent.cpp. Enables what tells when a frame is on the screen, where the driver has it.
    [[nodiscard]] static bool enablePresentWait(vkb::PhysicalDevice& gpu);
    // Waits until the frame presented with `id` is on the screen, for at most `timeoutNs`. True when it is.
    [[nodiscard]] bool waitForPresent(u64 id, u64 timeoutNs);
    // A frame presented with lastPresentId is on its way to the screen.
    void addPresent();
    // Takes the oldest `count` out of pendingPresents.
    void removePresents(usize count);
    // Takes out of pendingPresents the frames that are on the screen by now, without waiting.
    void lookForPresents();
    // The wait of the low latency, before the input is read.
    void waitForScreen();
    // Sets queuedFrames from the times of the last finished frame and the milliseconds between two refreshes
    // of the display, 0 when they are not known.
    void chooseQueuedFrames(f64 period);

    // DeviceMarkers.cpp
    // Creates the buffer the GPU writes its markers into, when markerMethod needs one.
    [[nodiscard]] bool createMarkerResources();
    // Records the beginning or the end of marker `marker` of the current frame.
    void recordMarker(VkCommandBuffer commands, u32 marker, bool finished) const;
    // See Device::gpuProgress; some drivers tell only when `deviceLost`.
    [[nodiscard]] std::vector<FrameProgress> gpuProgress(bool deviceLost) const;
    // Logs what is known of a device that has just been lost: the markers and the driver's own account.
    void reportDeviceLost() const;
    // A Vulkan call that the engine cannot do without has failed: panics, after the report when the device is
    // lost. `call` is the subject of the message, "<call> failed: <result>".
    [[noreturn]] void failed(std::string_view call, VkResult result) const;
    // Waits for the GPU to finish everything. A failure is logged only: the destructor goes through here.
    void waitUntilIdle();

    // DeviceMemory.cpp
    // Every VMA allocation is counted in its category (MemoryStats::videoMemoryByCategory) right after it is
    // made, and freed with freeBuffer or freeImage, which take it out of the count.
    void countAllocation(VmaAllocation allocation, MemoryCategory category);
    void uncountAllocation(VmaAllocation allocation);
    void freeBuffer(VkBuffer buffer, VmaAllocation allocation);
    void freeImage(VkImage image, VmaAllocation allocation);
    // The bytes `allocation` takes of the video memory: 0 when it is in system memory.
    [[nodiscard]] u64 videoMemoryBytes(const VmaAllocationInfo& allocation) const;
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
    // objects.frameValue. Inside submitImmediate the objects wait in immediateReleases until its commands
    // have run.
    void releaseLater(PendingDestruction objects);
    void destroyNow(const PendingDestruction& objects);
    // Destroys the pending objects whose frames have finished on the GPU.
    void collectGarbage();
    // Starts recording into the immediate command buffer, unless it is already recording. The commands
    // recorded wait for all the work submitted before them (frames in flight included).
    [[nodiscard]] bool beginImmediateCommands();
    // Submits the immediate command buffer and waits for it; panics if the GPU fails. Its writes are visible
    // to the work submitted after it and to the CPU.
    // `last` is the command buffer they end in, when renderings recorded in parts have moved them out of
    // immediateCommands.
    void submitImmediateCommandsAndWait(VkCommandBuffer last = VK_NULL_HANDLE);

    // Builds a structure and waits for it. An invalid handle, after logging why, when it cannot.
    [[nodiscard]] AccelerationStructureHandle buildAccelerationStructure(
        VkAccelerationStructureTypeKHR type, std::span<const VkAccelerationStructureGeometryKHR> geometries,
        std::span<const VkAccelerationStructureBuildRangeInfoKHR> ranges, std::string_view debugName);
    // Those that are left, when the device goes.
    void destroyAccelerationStructures();
    // Creates a buffer that the CPU writes and the GPU copies from, such as the staging buffer.
    [[nodiscard]] bool createMappedBuffer(u64 size, const char* name, BufferRecord& record);
    // Sums the VMA statistics of the device-local heaps.
    void videoMemoryTotals(u64& reserved, u64& used, u64& driverBudget) const;
    // Called after each allocation: logs and counts when the engine goes over budget.
    void checkMemoryBudget();

    // DeviceUpload.cpp
    // The ring, the batches and the timeline, on the first upload that does not wait. False (logged) on
    // failure.
    [[nodiscard]] bool createUploadResources();
    void destroyUploadResources();
    [[nodiscard]] UploadTicket queueUpload(UploadRequest request);
    // True while commands cannot use the bytes from `offset` to `offset + size` of a buffer, or a texture,
    // because an upload that does not wait writes them.
    [[nodiscard]] bool isUploading(BufferHandle buffer, u64 offset, u64 size) const;
    [[nodiscard]] bool isUploading(TextureHandle texture) const;
    // Forgets the uploads of a buffer or of a texture that is about to be destroyed.
    void cancelUploads(BufferHandle buffer, TextureHandle texture);
    // Copies up to `budget` bytes of the queue into the ring, and submits their copies.
    void startUploads(u64 budget);
    // Counts `bytes` of a request as copied into the ring, at uploadHead.
    void advanceUpload(UploadRequest& request, u64 bytes, u64& budget);
    // Copy a request into the ring as long as there is room and budget, which they lower. True when it is all
    // there.
    [[nodiscard]] bool stageBuffer(UploadRequest& request, UploadBatch& batch, u64& budget);
    [[nodiscard]] bool stageTexture(UploadRequest& request, UploadBatch& batch, u64& budget);
    // The free bytes of the ring that follow one another from uploadHead, which it may move to the start of
    // the ring; 0 when they are less than `minimum`.
    [[nodiscard]] u64 uploadSpace(u64 minimum);
    // Takes back the batches that the GPU has finished, those up to `completed`, and records in `commands`
    // the barriers that give their resources to the graphics queue: from then on they can be used. Returns
    // the value of uploadTimeline that the submission of `commands` must wait for; 0 for none.
    [[nodiscard]] u64 finishUploads(VkCommandBuffer commands, u64 completed);
    // The same, outside a frame.
    void finishUploadsNow();
    // Takes back what is finished and starts what comes next, outside a frame.
    void continueUploads();
    // Batches that the GPU has finished.
    [[nodiscard]] u64 completedUploadValue() const;
    // The copies run on another family of queues than the frames.
    [[nodiscard]] bool uploadChangesOwner() const { return uploadQueueFamily != graphicsQueueFamily; }

    // DeviceTexture.cpp
    // Descriptor set layout, pool and set, fixed samplers and the pipeline layout, created with the device.
    [[nodiscard]] bool createBindlessResources();
    void destroyBindlessResources();
    // Creates fixed sampler `index` (kSampler* of Bindless.h); `anisotropy` is used only by the anisotropic
    // one. Logs and returns VK_NULL_HANDLE on failure.
    [[nodiscard]] VkSampler createSampler(u32 index, u32 anisotropy) const;
    // Creates fixed comparison sampler `index` (kComparisonSampler* of Bindless.h). Logs and returns
    // VK_NULL_HANDLE on failure.
    [[nodiscard]] VkSampler createComparisonSampler(u32 index) const;
    // Writes `sampler` into element `index` of `binding`, one of the two sampler bindings. No frame in flight
    // may use it.
    void writeSamplerDescriptor(u32 binding, u32 index, VkSampler sampler) const;
    // Writes a view of a Sampled texture of one sample into element `index` of its binding. No frame in
    // flight may use it.
    void writeSampledDescriptor(u32 index, VkImageView view) const;
    // Destroys every texture still alive; called by destroyMemoryResources before the allocator goes.
    void destroyAllTextures();
    // The record of a texture that has not been destroyed, or nullptr.
    [[nodiscard]] TextureRecord* liveTexture(TextureHandle texture);
    [[nodiscard]] const TextureRecord* liveTexture(TextureHandle texture) const;
    // Records a layout transition of every mip level. The source scope waits for all earlier work (and makes
    // its writes available); the destination scope is given.
    void transitionTexture(VkCommandBuffer commands, TextureRecord& texture, VkImageLayout layout,
                           VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess);

    // DevicePipeline.cpp
    // Creates the pipeline cache, with the contents of `path` when the same GPU and driver wrote it.
    [[nodiscard]] bool createPipelineCache(const std::filesystem::path& path);
    // Destroys the pipelines still alive, then writes the pipeline cache to its file and destroys it. The GPU
    // must be idle.
    void destroyPipelineResources();
    // Builds the Vulkan pipeline of `desc` from the SPIR-V `shader` (desc.shader is not read), with the
    // engine's pipeline layout and through the pipeline cache. VK_NULL_HANDLE (logged) on failure.
    [[nodiscard]] VkPipeline buildPipeline(const GraphicsPipelineDesc& desc,
                                           std::span<const std::byte> shader,
                                           std::span<const std::byte> vertexShader);
    [[nodiscard]] VkPipeline buildPipeline(const ComputePipelineDesc& desc,
                                           std::span<const std::byte> shader);

    // CommandList.cpp
    // Asserts that a draw can be recorded: inside a rendering, with a graphics pipeline made for its targets.
    void checkDraw(const CommandRecording& list) const;
    // The parts of the renderings recorded now: the frame's, or those of submitImmediate.
    [[nodiscard]] RenderingParts& currentRenderingParts();
    // Takes the next `count` parts for a rendering, creating those that are missing; returns the first one's
    // number. Main thread only.
    [[nodiscard]] u32 takeRenderingParts(u32 count);
    void destroyRenderingParts(RenderingParts& parts);
    // Resets the pool of `part` and begins its command buffer. Any thread.
    void beginRenderingPart(RenderingPart& part) const;
    // Ends `commands` and adds it to the complete ones of `parts`.
    void completeCommands(RenderingParts& parts, VkCommandBuffer commands);

    vkb::Instance instance;
    VkSurfaceKHR surface = VK_NULL_HANDLE;    // null for a headless device
    const platform::Window* window = nullptr; // the window presented to; null for a headless device
    vkb::Device device;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    u32 graphicsQueueFamily = 0;
    // For the uploads that do not wait: the same queue, on a GPU without a better one.
    VkQueue uploadQueue = VK_NULL_HANDLE;
    u32 uploadQueueFamily = 0;
    UploadQueue uploadQueueKind = UploadQueue::Graphics;
    u32 uploadRowGranularity = 1; // rows (LevelLayout) that it can copy at a time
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
    VkSurfaceFormatKHR surfaceFormat{}; // chosen by chooseSurfaceFormat
    Format backbufferFormat = Format::Undefined;
    // The swapchain images as textures, one per image: rebuilt with the swapchain.
    std::vector<TextureHandle> swapchainTextures;

    std::array<FrameSlot, kFramesInFlight> frames{};
    // Timeline semaphore that counts finished frames: it reaches n when the n-th submitted frame is done.
    VkSemaphore frameTimeline = VK_NULL_HANDLE;
    u64 submittedFrames = 0;
    u32 frameSlot = 0;  // index into frames for the current frame
    u32 imageIndex = 0; // swapchain image acquired for the current frame
    bool frameInProgress = false;

    // Frame timing (Device.cpp; the timers in CommandList.cpp).
    bool gpuTimers = false;       // the graphics queue writes timestamps: the slots have timestamp pools
    f64 timestampPeriodNs = 0.0;  // nanoseconds per timestamp tick
    u64 timestampMask = 0;        // the valid bits of a timestamp
    GpuProfiler gpuProfiler;      // the same timers in the profiler, in the builds with it
    FrameTimings frameTimings;    // the most recent finished frame's, see Device::frameTimings
    bool cpuFrameStarted = false; // cpuFrameStart holds when the CPU work of the next frame began
    u64 cpuFrameStart = 0;        // monotonicNanoseconds
    // cpuFrameStart is the end of the previous frame, with no skipped frame since: the interval between the
    // two frames can be measured from it.
    bool cpuFrameFollowsFrame = false;
    u64 cpuFrameWaitNs = 0; // time the current frame's beginFrame spent waiting

    // GPU markers and lost devices (DeviceMarkers.cpp).
    bool gpuMarkersWanted = true; // DeviceDesc::gpuMarkers
    GpuMarkerMethod markerMethod = GpuMarkerMethod::None;
    BufferRecord markerBuffer;         // only with BufferMarkers
    bool deviceCoherentMemory = false; // VK_AMD_device_coherent_memory is enabled
    bool deviceFaultInfo = false;      // VK_EXT_device_fault is enabled
    bool deviceLostReported = false;

    // Frame-rate limit (Device.cpp).
    f64 frameRateLimit = 0.0;       // frames per second; 0 = no limit
    u64 frameIntervalNs = 0;        // the time between two frame starts; 0 = no limit
    u64 limitedFrameStartNs = 0;    // monotonicNanoseconds at which the latest limited frame began
    bool frameRateWaitDone = false; // waitForNextFrame already ran for the coming frame
    u64 frameRateWaitNs = 0;        // how long it waited, taken out of the frame's CPU time

    // Presentation: when the frames get to the screen (DevicePresent.cpp).
    struct PendingPresent
    {
        u64 id = 0;      // VkPresentIdKHR
        u64 inputNs = 0; // monotonicNanoseconds when the input of the frame could be read
    };
    bool presentWait = false; // VK_KHR_present_id and VK_KHR_present_wait are enabled
    bool lowLatency = false;
    // Presented on the current swapchain and not yet seen on the screen, from the oldest. No more than this,
    // for when nothing tells that they arrive: the oldest leave their place.
    static constexpr usize kMaxPendingPresents = 8;
    std::array<PendingPresent, kMaxPendingPresents> pendingPresents{};
    usize pendingPresentCount = 0;
    u64 lastPresentId = 0;
    u64 inputNs = 0;            // PendingPresent::inputNs of the coming frame
    u32 queuedFrames = 2;       // how many may be on their way to the screen when the next begins: 0, 1, or 2
                                // for any number
    f64 workMilliseconds = 0.0; // of the CPU and the GPU for a frame, on average over the latest
    i32 steadyFrames = 0;       // how many in a row would do with one less
    bool inStepWithScreen = false; // the last wait ended because a frame got to the screen
    bool latencyAvailable = false; // FrameTimings::latencyAvailable and latencyMilliseconds
    f64 latencyMilliseconds = 0.0;

    // Memory (DeviceMemory.cpp).
    VmaAllocator allocator = VK_NULL_HANDLE;
    std::array<u64, kMemoryCategories.size()> videoMemoryByCategory{}; // see MemoryStats
    bool memoryBudgetExtension = false;                                // VK_EXT_memory_budget is enabled
    u64 simulatedBudget = 0;          // bytes, from KAY_VRAM_BUDGET_MB; 0 = no simulated budget
    bool overSimulatedBudget = false; // the last allocation left the engine over the simulated budget
    bool overDriverBudget = false;    // the engine is over the driver's budget (warned once per crossing)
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

    // Uploads that do not wait (DeviceUpload.cpp).
    u64 uploadBytesPerFrame = 0; // DeviceDesc::uploadBytesPerFrame
    std::deque<UploadRequest> uploadRequests;
    u64 pendingUploadBytes = 0;
    u64 nextUploadRequest = 1;
    u64 stagedRequest = 0; // the last one whose bytes are all in the ring
    u64 usableRequest = 0; // the last one that is complete
    BufferRecord uploadRing;
    // Counted from the beginning, without going back to zero: the place in the ring is the remainder.
    u64 uploadHead = 0; // where the next bytes go
    u64 uploadTail = 0; // the GPU may still read from here to uploadHead
    std::array<UploadBatch, kUploadBatches> uploadBatches;
    u32 firstUploadBatch = 0; // the oldest of the uploadBatchCount on the GPU
    u32 uploadBatchCount = 0;
    // Timeline semaphore that counts the finished batches.
    VkSemaphore uploadTimeline = VK_NULL_HANDLE;
    u64 submittedUploads = 0;
    // What the next submission of the frame, and of the immediate commands, waits for on uploadTimeline.
    u64 frameUploadWait = 0;
    u64 immediateUploadWait = 0;

    // Textures and the bindless descriptor set (DeviceTexture.cpp).
    HandlePool<TextureRecord, TextureTag> textures;
    VkDescriptorSetLayout bindlessLayout = VK_NULL_HANDLE;
    VkDescriptorPool bindlessPool = VK_NULL_HANDLE;
    VkDescriptorSet bindlessSet = VK_NULL_HANDLE;
    // The engine's only pipeline layout: set 0 is the bindless set, plus kPushConstantSize bytes of push
    // constants visible to every stage.
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    std::array<VkSampler, kSamplerCount> samplers{};
    std::array<VkSampler, kComparisonSamplerCount> comparisonSamplers{};
    u32 anisotropy = 1;    // of kSamplerLinearRepeat, between 1 and maxAnisotropy
    u32 maxAnisotropy = 1; // the GPU's limit
    // Lengths of the bindless arrays: kMaxBindless*, lowered to the device's limits.
    u32 textureCapacity = 0;
    u32 storageTextureCapacity = 0;

    // Acceleration structures (DeviceRayTracing.cpp).
    bool rayQueriesWanted = false; // DeviceDesc::rayQueries
    bool rayQueries = false;       // wanted, and there
    u64 scratchAlignment = 1;      // of the memory that the GPU works in while it builds
    HandlePool<AccelerationStructureRecord, AccelerationStructureTag> accelerationStructures;

    // Pipelines (DevicePipeline.cpp).
    HandlePool<PipelineRecord, PipelineTag> pipelines;
    VkPipelineCache pipelineCache = VK_NULL_HANDLE;
    std::filesystem::path pipelineCachePath; // empty: the cache is not saved

    // Command recording (CommandList.cpp): the frame's list, or that of submitImmediate.
    CommandRecording recording;
    RenderingParts immediateParts; // of submitImmediate
    // submitImmediate is running its function: the immediate command buffer holds the caller's commands.
    bool insideSubmitImmediate = false;
    // Objects released while submitImmediate records: its commands may use them, so they go to releaseLater
    // once the commands have run.
    std::vector<PendingDestruction> immediateReleases;
};

} // namespace kay::rhi

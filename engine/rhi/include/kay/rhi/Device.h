// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/rhi/AccelerationStructure.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::rhi
{

class CommandList; // kay/rhi/CommandList.h, which also includes this header

enum class GpuType : u8
{
    Other,
    Integrated,
    Discrete,
    Virtual,
    Cpu, // a software implementation such as llvmpipe
};

// Lower-case name for logs, e.g. "discrete".
[[nodiscard]] std::string_view toString(GpuType type);

// How the swapchain shows finished frames (Device::presentMode).
enum class PresentMode : u8
{
    Fifo,        // in step with the display (vsync): no tearing; the frame loop waits for the display
    FifoRelaxed, // like Fifo, but a frame that misses the display's refresh is shown at once and may tear
    Mailbox,     // the newest finished frame replaces the one waiting for the display: no tearing, no wait
    Immediate,   // shown at once: no wait, may tear
};

// Lower-case name for logs and the debug UI, e.g. "mailbox".
[[nodiscard]] std::string_view toString(PresentMode mode);

// What a part of the video memory is for (MemoryStats::videoMemoryByCategory). It follows from how the
// texture or the buffer was created.
enum class MemoryCategory : u8
{
    Textures, // textures that shaders only read, such as those of the materials
    Targets,  // textures that the GPU writes: with ColorAttachment, DepthAttachment or Storage
    Buffers,  // GpuOnly buffers, such as those of the meshes
    Staging,  // memory the CPU reaches: Upload and Readback buffers, and the device's own staging buffer
};
inline constexpr std::array kMemoryCategories = {MemoryCategory::Textures, MemoryCategory::Targets,
                                                 MemoryCategory::Buffers, MemoryCategory::Staging};

// Lower-case name for logs and the debug UI, e.g. "textures".
[[nodiscard]] std::string_view toString(MemoryCategory category);

// Memory used by the engine, for logs and the debug UI. "Video memory" is the device-local heaps: dedicated
// memory on a discrete GPU, the memory reserved for the GPU on an integrated one.
struct MemoryStats
{
    // Bytes the engine has reserved from the driver, in blocks shared by many resources. This is the
    // footprint that counts against the budget.
    u64 videoMemoryReserved = 0;
    // Bytes of those blocks actually taken by live resources.
    u64 videoMemoryUsed = 0;
    // videoMemoryUsed divided by category, in the order of kMemoryCategories: the sum is the same. What waits
    // in pendingDestructions still counts. A discrete GPU keeps most of the staging memory out of its video
    // memory, and out of here.
    std::array<u64, kMemoryCategories.size()> videoMemoryByCategory{};
    // Bytes the engine may use: the driver's estimate (VK_EXT_memory_budget, or the heap size without it),
    // or the budget simulated with KAY_VRAM_BUDGET_MB.
    u64 videoMemoryBudget = 0;
    bool budgetSimulated = false;
    u32 liveBuffers = 0;
    u32 liveTextures = 0;
    // Objects destroyed by the engine that wait for the GPU to finish with them.
    u32 pendingDestructions = 0;
};

// What Device::reloadShaders did.
struct ShaderReloadResult
{
    // Pipelines with a shader file (shaderPath in their desc), all read again.
    u32 checked = 0;
    // Pipelines rebuilt from a changed file.
    u32 reloaded = 0;
    // Pipelines whose file could not be read, or whose new SPIR-V could not make a pipeline: they keep the
    // shader they had, and the log says why.
    u32 failed = 0;
};

// Frames the CPU may record while the GPU still works on earlier ones (ARCHITECTURE.md §4). Data the CPU
// rewrites every frame, in Upload memory, needs this many copies: when a frame begins, beginFrame has waited
// for the GPU to finish the frame recorded kFramesInFlight frames earlier, and only that frame's copy is
// free.
inline constexpr u32 kFramesInFlight = 2;

// GPU timers a frame can hold, at most (CommandList::beginTimer).
inline constexpr u32 kMaxGpuTimers = 64;

// GPU markers a frame can hold, at most (CommandList::beginMarker).
inline constexpr u32 kMaxGpuMarkers = 64;

// The queue of the GPU that copies the data of the uploads that do not wait (Device::uploadQueue).
enum class UploadQueue : u8
{
    Transfer, // one that only copies: the copies run beside the frames
    Compute,  // one for compute shaders, on the GPUs without the other: beside the frames too
    Graphics, // the one of the frames: the copies run before the frame, and take GPU time from it
};

// Lower-case name for logs, e.g. "transfer".
[[nodiscard]] std::string_view toString(UploadQueue queue);

// Names an upload that does not wait, for Device::isUploadComplete.
struct UploadTicket
{
    u64 id = 0; // 0: the upload was refused, and the log says why

    [[nodiscard]] bool isValid() const { return id != 0; }
};

struct UploadStats
{
    u32 pendingUploads = 0; // those that are not complete
    u64 pendingBytes = 0;   // still to be copied out of the memory of the program
    u64 bytesPerFrame = 0;  // DeviceDesc::uploadBytesPerFrame
};

// How far the GPU has got with the work between beginMarker and endMarker.
enum class GpuMarkerState : u8
{
    Waiting,  // not begun
    Running,  // begun and not finished; more than one marker can be, since the GPU overlaps its work
    Finished, // done, with everything before it
};

struct GpuMarkerStatus
{
    std::string name;
    GpuMarkerState state = GpuMarkerState::Waiting;
};

// How far the GPU has got in a submitted frame (Device::gpuProgress).
struct FrameProgress
{
    u64 frameNumber = 0;                  // as FrameTimings::frameNumber
    std::vector<GpuMarkerStatus> markers; // in the order they were recorded
};

// For logs: "frame 12: finished Shadow, GBuffer; running Lighting; not begun TAA, ImGui".
[[nodiscard]] std::string toString(const FrameProgress& progress);

// A GPU timer of a finished frame (CommandList::beginTimer).
struct GpuTimerResult
{
    std::string name;
    f64 milliseconds = 0.0;
    // Timers that were open around this one: 0 for an outermost timer.
    u32 depth = 0;
};

// What a finished frame cost the CPU and the GPU (Device::frameTimings).
struct FrameTimings
{
    // The frame these times belong to, counting submitted frames from 1. 0 until a frame has finished.
    u64 frameNumber = 0;
    // CPU time of the frame: from the end of the previous endFrame to the submission of this frame, minus
    // the time beginFrame waited for a free frame slot and for the swapchain image, and minus the wait of the
    // frame-rate limit (Device::waitForNextFrame). It covers what the
    // application does between two frames (events, updates) as well as recording, but not the present, where
    // some drivers wait for the display. After a skipped frame (beginFrame returned false) it starts at
    // beginFrame, so the pause before the next attempt does not count. A pause in which the application does
    // not call beginFrame at all does count: call it at every iteration.
    f64 cpuMilliseconds = 0.0;
    // Time between the end of the previous endFrame and the end of this frame's: the pace of the frame loop,
    // with its work and all its waits, where a stutter shows. False, and zero, when there is no previous
    // frame to measure from: for the first frame, and after a skipped one, whose pause is not a slow frame.
    bool intervalAvailable = false;
    f64 intervalMilliseconds = 0.0;
    // From when the program could read its input (the end of Device::waitForNextFrame) to when the frame
    // drawn from it was on the screen, for the newest frame that got there, which is not this one: the
    // display comes later. False when no other frame has got there since the last timings, or the driver does
    // not tell (Device::presentWaitSupported). When nobody waited for that frame it is a little too long: the
    // time at which the device looked.
    bool latencyAvailable = false;
    f64 latencyMilliseconds = 0.0;
    // False when the GPU cannot time its work (Device::gpuTimersSupported): the GPU time is zero and there
    // are no timers.
    bool gpuTimesAvailable = false;
    // GPU time of the frame, from its first command to its last.
    f64 gpuMilliseconds = 0.0;
    // The frame's timers, in the order they began.
    std::vector<GpuTimerResult> timers;
};

// The selected GPU, for logs and the debug UI.
struct GpuInfo
{
    std::string name;
    std::string driver; // driver name and version, e.g. "radv Mesa 26.2.8"
    GpuType type = GpuType::Other;
    // Who made it and which model it is, as its PCI identifiers: the same under every system, unlike the
    // name.
    u32 vendorId = 0;
    u32 deviceId = 0;
    // Highest Vulkan version the driver supports (the engine requires 1.3).
    u32 apiVersionMajor = 0;
    u32 apiVersionMinor = 0;
    u32 apiVersionPatch = 0;
    u64 deviceLocalMemory = 0; // bytes in the largest device-local heap
};

struct DeviceDesc
{
    std::string applicationName = "KayEngine";
    // Window to present to; it must outlive the device. nullptr creates a headless device, without a frame
    // loop (tests, tools).
    platform::Window* window = nullptr;
    // On: present in step with the display (FIFO). Off: the lowest-latency mode the window system offers.
    // Changed later with Device::setVsync.
    bool vsync = true;
    // Frames per second at most: frames begin no more often (Device::waitForNextFrame). 0 means no
    // limit. Changed later with Device::setFrameRateLimit.
    f64 frameRateLimit = 0.0;
    // Device::waitForNextFrame also waits for the GPU and, with vsync, for the frames that are still on their
    // way to the screen: less time passes between the input and the image. Changed later with
    // Device::setLowLatency.
    bool lowLatency = false;
    // Anisotropy of the sampler kSamplerLinearRepeat (Bindless.h), the one for surfaces: 1 turns it off;
    // higher values keep textures seen at a grazing angle sharp, at a cost in texture reads. Lowered to the
    // GPU's limit (Device::maxAnisotropy). Changed later with Device::setAnisotropy.
    u32 anisotropy = 8;
    // Khronos validation layer, with synchronization validation. Every warning and error it reports is logged
    // and counted (see validationMessageCount), and so are the Vulkan loader's (loaderMessageCount). On by
    // default in Debug builds. When the layer is not installed, create fails: otherwise every check would
    // pass without checking anything. Setting the environment variable KAY_ALLOW_NO_VALIDATION=1 lets the
    // device start without validation instead, after a warning.
#if defined(NDEBUG)
    bool enableValidation = false;
#else
    bool enableValidation = true;
#endif
    // GPU markers (CommandList::beginMarker), where the driver has them: after a lost device the log says
    // which part of the frame the GPU was in. Cheap enough to stay on in a shipped game.
    bool gpuMarkers = true;
    // Ray queries for the shaders (AccelerationStructure.h), where the GPU has them: for the tools that
    // compute the light ahead. A game never asks. Without them the device is created all the same: see
    // Device::rayQueriesSupported.
    bool rayQueries = false;
    // The most bytes that the uploads that do not wait copy at each frame (Device::uploadBufferAsync). More
    // makes the loading shorter and its frames longer: the CPU copies them into memory that the GPU reads.
    // Changed later with Device::setUploadBytesPerFrame.
    u64 uploadBytesPerFrame = 8ull * 1024 * 1024;
    // File that keeps the compiled pipelines between runs (a Vulkan pipeline cache), so that later starts
    // create them faster. Read by create when the same GPU and driver wrote it, otherwise ignored with a
    // message; written by the destructor. Empty: the cache lives only as long as the device.
    std::filesystem::path pipelineCachePath;
};

// The Vulkan instance, the selected GPU, its graphics queue and, with a window, the swapchain and the frames
// in flight. It also owns the GPU resources (buffers, textures, pipelines), their memory, the bindless
// descriptor set and the pipeline cache. Commands are recorded with a CommandList (CommandList.h).
//
// One Device at a time per process: volk keeps the Vulkan function pointers in process-wide variables, loaded
// for the most recently created device. Main thread only for now.
//
// Environment variables read by create():
//   KAY_GPU=<text>            use the first suitable GPU whose name contains <text> (any case), e.g. llvmpipe
//   KAY_VRAM_BUDGET_MB=<n>    simulate a video memory budget of <n> MiB (see memoryBudgetOverruns)
//   KAY_ALLOW_NO_VALIDATION=1 start without validation when it is requested but not installed
//   KAY_TRANSFER_QUEUE=0      copy the uploads that do not wait on the queue of the frames (UploadQueue), as
//   on
//                             a GPU that has no other
class Device
{
public:
    // Picks the most capable GPU that supports Vulkan 1.3 and every feature in ARCHITECTURE.md §4. Logs the
    // reason and returns nullopt when there is none, or when the Vulkan loader is missing.
    [[nodiscard]] static std::optional<Device> create(const DeviceDesc& desc);
    // Waits for the GPU to finish, then destroys every Vulkan object the device owns.
    ~Device();
    Device(Device&& other) noexcept;
    Device& operator=(Device&& other) noexcept;
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    [[nodiscard]] const GpuInfo& gpuInfo() const;
    // True when the validation layer is active for this device.
    [[nodiscard]] bool isValidationEnabled() const;
    // Warnings and errors reported so far by the validation layer. A milestone is done only when this stays
    // at zero.
    [[nodiscard]] u32 validationMessageCount() const;
    // Warnings and errors reported so far by the Vulkan loader, counted only while validation is on. They
    // usually mean a problem of the machine (for example duplicate layer manifests left by an old driver
    // installer, see ARCHITECTURE.md §9) rather than of the engine, but they fail tests and the sandbox too.
    [[nodiscard]] u32 loaderMessageCount() const;
    // Blocks until the GPU has finished all submitted work.
    void waitIdle();

    // Buffers (see Buffer.h). Using an invalid or stale handle is a programming error (assert), except in
    // destroyBuffer and isAlive.
    //
    // Creates a buffer; on failure logs why and returns an invalid handle.
    [[nodiscard]] BufferHandle createBuffer(const BufferDesc& desc);
    // The handle becomes stale at once; the memory is released when the GPU has finished the frames that may
    // use the buffer. Invalid and stale handles are ignored.
    void destroyBuffer(BufferHandle buffer);
    // True while the handle refers to a buffer of this device.
    [[nodiscard]] bool isAlive(BufferHandle buffer) const;
    [[nodiscard]] u64 bufferSize(BufferHandle buffer) const;
    // GPU address of the buffer's first byte, for shaders: pass it in push constants or store it in another
    // buffer.
    [[nodiscard]] u64 bufferAddress(BufferHandle buffer) const;
    // CPU view of an Upload or Readback buffer (empty for GpuOnly). The memory is coherent: CPU writes need
    // no flush, but the CPU must not touch data a frame in flight still reads or writes.
    [[nodiscard]] std::span<std::byte> mappedMemory(BufferHandle buffer);

    // Uploads, for loading data. uploadBuffer copies `data` into a staging buffer and records the copy into
    // the buffer at `offset`; `data` can be freed as soon as it returns. The copies reach the GPU at the next
    // flushUploads, beginFrame or endFrame, so a frame always sees the data uploaded before its endFrame.
    // Returns false (logged) when the range does not fit the buffer or the staging buffer cannot be created.
    [[nodiscard]] bool uploadBuffer(BufferHandle buffer, u64 offset, std::span<const std::byte> data);
    // Submits the recorded uploads and waits for them; the copies first wait for the frames in flight. Blocks
    // the CPU: meant for loading, not for every frame (data rewritten every frame belongs in an Upload
    // buffer).
    void flushUploads();

    // Uploads that do not wait, for loading while frames go on. Each beginFrame copies a part of what is
    // queued, in order, at most DeviceDesc::uploadBytesPerFrame; nothing blocks. A buffer or a texture must
    // not be used by any command until its upload is complete. `data` stays where it is until it is copied:
    // `owner` keeps it alive, and is released as soon as it is no longer needed.
    //
    // uploadBufferAsync writes `data` into a part of the buffer that no frame uses, now or in flight. An
    // invalid ticket (logged) when the range does not fit, or there is no memory for the copies.
    [[nodiscard]] UploadTicket uploadBufferAsync(BufferHandle buffer, u64 offset,
                                                 std::span<const std::byte> data,
                                                 std::shared_ptr<const void> owner);
    // Writes every mip level of a Sampled texture that has never been written: `levels` from the largest,
    // each as uploadTexture takes it.
    [[nodiscard]] UploadTicket uploadTextureAsync(TextureHandle texture,
                                                  std::span<const std::span<const std::byte>> levels,
                                                  std::shared_ptr<const void> owner);
    // True once the commands recorded from now on can use what was uploaded. It changes in beginFrame,
    // updateUploads and waitForUploads. An upload whose buffer or texture was destroyed becomes complete too.
    [[nodiscard]] bool isUploadComplete(UploadTicket ticket) const;
    // What beginFrame does for the uploads, for a program without frames. Not between beginFrame and
    // endFrame.
    void updateUploads();
    // Returns when every upload is complete: for tests, tools and captures. Not between beginFrame and
    // endFrame.
    void waitForUploads();
    [[nodiscard]] UploadStats uploadStats() const;
    [[nodiscard]] UploadQueue uploadQueue() const;
    // DeviceDesc::uploadBytesPerFrame, from the next frame on; at least 1.
    void setUploadBytesPerFrame(u64 bytes);

    // Copies `out.size()` bytes of the buffer, from `offset`, into `out`. Waits for the GPU to finish all
    // submitted work first: slow, for tests and tools. Returns false (logged) when the range does not fit.
    [[nodiscard]] bool readBuffer(BufferHandle buffer, u64 offset, std::span<std::byte> out);

    // Textures (see Texture.h). Using an invalid or stale handle is a programming error (assert), except in
    // destroyTexture and isAlive.
    //
    // Creates a texture, in the undefined layout until something writes it; on failure logs why and returns
    // an invalid handle. A Sampled or Storage texture gets its slot in the bindless arrays at once.
    [[nodiscard]] TextureHandle createTexture(const TextureDesc& desc);
    // Like destroyBuffer. The texture's bindless index is reused only after the GPU has finished with it.
    void destroyTexture(TextureHandle texture);
    // For development: `texture` gets the image of `replacement`, whose size and format may be others, and
    // keeps its handle and its bindless index, so the code and the materials that use it notice nothing.
    // `replacement` is destroyed, with the old image. Both are Sampled textures that nothing draws into, and
    // `replacement` holds what was uploaded into it. Waits for the GPU to finish all submitted work, which
    // may read the old image: for a file that has changed on the disk, not for every frame. Between
    // beginFrame and endFrame, the draws already recorded show the new image too. False (logged) when the
    // GPU cannot be waited for: then both stay as they are. Not inside submitImmediate.
    [[nodiscard]] bool replaceTexture(TextureHandle texture, TextureHandle replacement);
    [[nodiscard]] bool isAlive(TextureHandle texture) const;
    // Uploads one mip level of a Sampled texture: `pixels` holds the formatImageBytes of that level, rows
    // from the top (of blocks, for the compressed formats), without padding. Like uploadBuffer, the copy
    // reaches the GPU at the next flushUploads, beginFrame or endFrame; afterwards shaders can sample the
    // texture. Returns false (logged) when the level does not exist or the size is wrong.
    [[nodiscard]] bool uploadTexture(TextureHandle texture, u32 level, std::span<const std::byte> pixels);
    // Reads one mip level of a CopySource texture back, in the same layout uploadTexture takes. Waits for the
    // GPU to finish all submitted work first: slow, for tests and tools. nullopt (logged) when the level does
    // not exist.
    [[nodiscard]] std::optional<std::vector<std::byte>> readTexture(TextureHandle texture, u32 level);
    // Index of a Sampled or Storage texture in the bindless arrays of the shaders
    // (shaders/common/bindless.slang): in gTextures, or in gTexturesMultisampled for a texture of more than
    // one sample.
    [[nodiscard]] u32 textureIndex(TextureHandle texture) const;
    // Whether a texture of `format` can be drawn into, as a color or depth attachment, and read by shaders
    // afterwards. True for the formats of the G-buffer, which Vulkan guarantees; false for the compressed
    // ones.
    [[nodiscard]] bool canDrawInto(Format format) const;
    // The samples per pixel a texture of `format` can have when it is both drawn into, as a color or depth
    // attachment, and read by shaders: a mask in which each supported count is its own bit (1, 2, 4, 8), so
    // `(supportedSampleCounts(format) & 4) != 0` tells whether 4 samples work. It always includes 1, and 4
    // for the formats of the G-buffer, which Vulkan guarantees.
    [[nodiscard]] u32 supportedSampleCounts(Format format) const;

    // Ray queries (see AccelerationStructure.h). True when they were asked for (DeviceDesc::rayQueries) and
    // the GPU has them: what follows is only for a device like that (assert).
    [[nodiscard]] bool rayQueriesSupported() const;
    // Builds on the GPU what the rays need to find the triangles of a mesh, or the meshes of a scene, and
    // waits for it; the uploads recorded before run first. For loading and tools: not while commands are
    // recorded (between beginFrame and endFrame, inside submitImmediate). On failure logs why and returns an
    // invalid handle. A scene without instances is one where rays hit nothing.
    [[nodiscard]] AccelerationStructureHandle createRayMesh(std::span<const RayGeometry> geometries,
                                                            std::string_view debugName);
    [[nodiscard]] AccelerationStructureHandle createRayScene(std::span<const RayInstance> instances,
                                                             std::string_view debugName);
    // Like destroyBuffer. Destroy a scene before its meshes.
    void destroyAccelerationStructure(AccelerationStructureHandle structure);
    [[nodiscard]] bool isAlive(AccelerationStructureHandle structure) const;
    // For shaders, of a scene: RaytracingAccelerationStructure(address) in Slang.
    [[nodiscard]] u64 accelerationStructureAddress(AccelerationStructureHandle structure) const;

    // Pipelines (see Pipeline.h), created from the SPIR-V the build writes. On failure, for example when an
    // entry point is missing from the module, they log why and return an invalid handle.
    [[nodiscard]] PipelineHandle createGraphicsPipeline(const GraphicsPipelineDesc& desc);
    [[nodiscard]] PipelineHandle createComputePipeline(const ComputePipelineDesc& desc);
    // Like destroyBuffer: the handle becomes stale at once, the pipeline goes when the frames that may use it
    // have finished. Invalid and stale handles are ignored.
    void destroyPipeline(PipelineHandle pipeline);
    [[nodiscard]] bool isAlive(PipelineHandle pipeline) const;
    // For development: reads again the shader file of every pipeline created with one (shaderPath in its
    // desc). A pipeline whose SPIR-V has changed is rebuilt with the same state and stays under the same
    // handle, so the code that uses it notices nothing; the old Vulkan pipeline goes when the frames that may
    // use it have finished. When the new SPIR-V cannot make a pipeline (unreadable file, missing entry point,
    // driver error) the old one stays, and the log says why. Not while commands are recorded (between
    // beginFrame and endFrame, inside submitImmediate). It reads files and may compile pipelines: call it on
    // request, for example after F5 has rebuilt the shaders, not every frame.
    ShaderReloadResult reloadShaders();

    // Records commands with `record`, submits them and waits for the GPU to finish them. The uploads recorded
    // before run first. For tests, tools and one-off work while loading: not between beginFrame and endFrame,
    // and `record` must not upload or read back. What `record` destroys goes once the commands have run (and
    // the frames in flight are done with it). False (logged) when the commands cannot be recorded.
    [[nodiscard]] bool submitImmediate(const std::function<void(CommandList&)>& record);

    // Video memory used by the engine, and its budget.
    [[nodiscard]] MemoryStats memoryStats() const;
    // Allocations that left the engine over the budget simulated with KAY_VRAM_BUDGET_MB. Like validation
    // messages, a non-zero count fails tests and the sandbox.
    [[nodiscard]] u32 memoryBudgetOverruns() const;

    // Frame loop, for a device created with a window.
    //
    // beginFrame waits until a frame slot is free and acquires the next swapchain image. It rebuilds the
    // swapchain first when `drawableSize` (Window::pixelSize) has changed or the window system asked for it.
    // It returns false when there is nothing to draw into this time, for example while the window is
    // minimized or has zero size: skip the frame and call beginFrame again on the next iteration. After true,
    // record the frame and call endFrame.
    [[nodiscard]] bool beginFrame(platform::Extent2D drawableSize);
    // The commands of the current frame, between beginFrame and endFrame (needs kay/rhi/CommandList.h).
    [[nodiscard]] CommandList commandList();
    // The swapchain image of the current frame, a texture in the ColorAttachment state. Valid only until
    // endFrame, which presents it: ask for it every frame.
    [[nodiscard]] TextureHandle backbuffer() const;
    // Format of the swapchain images, fixed when the device is created: pipelines that draw into the
    // backbuffer use it. Undefined for a headless device.
    [[nodiscard]] Format backbufferFormat() const;
    // Shortcut for a rendering that only clears the backbuffer to a color in linear space.
    void clearBackbuffer(f32 red, f32 green, f32 blue);
    // Submits the frame and presents it. Every rendering must have ended.
    void endFrame();
    // Size of the swapchain images; zero before the first frame. It can differ from the drawable size when
    // the window system imposes its own.
    [[nodiscard]] platform::Extent2D backbufferSize() const;

    // Settings that can change while the device runs, for example from the debug panel of render.
    //
    // Turns vsync on or off (DeviceDesc::vsync). The next beginFrame rebuilds the swapchain with the new
    // present mode, waiting for the GPU as after a resize. Nothing happens when the value does not change.
    void setVsync(bool enabled);
    // What DeviceDesc::vsync or the latest setVsync asked for.
    [[nodiscard]] bool isVsyncEnabled() const;
    // Present mode of the current swapchain. With vsync it is Fifo; without, the window system decides:
    // Mailbox where it exists, otherwise Immediate, otherwise Fifo. nullopt while there is no swapchain:
    // before the first beginFrame, and for a headless device.
    [[nodiscard]] std::optional<PresentMode> presentMode() const;
    // Changes the anisotropy of the sampler kSamplerLinearRepeat (DeviceDesc::anisotropy), clamped between 1
    // and maxAnisotropy. The sampler is replaced after waiting for the GPU to finish its work: fine for a
    // settings change, too slow for every frame. Not while commands are recorded (between beginFrame and
    // endFrame, inside submitImmediate). Nothing happens when the clamped value does not change; when the new
    // sampler cannot be created, the old one stays (logged).
    void setAnisotropy(u32 anisotropy);
    // The anisotropy in use, between 1 and maxAnisotropy.
    [[nodiscard]] u32 anisotropy() const;
    // The GPU's limit (16 on every GPU KayEngine targets).
    [[nodiscard]] u32 maxAnisotropy() const;
    // Limits the frames per second (DeviceDesc::frameRateLimit): frames begin at most this often, so that
    // without vsync the GPU does not draw frames the display never shows. Values below 1 count as 1; 0, a
    // negative value or NaN removes the limit. It applies from the next wait. With vsync, a limit above the
    // display's refresh rate changes nothing, and one below it gives uneven frames (60 on a 144 Hz display).
    void setFrameRateLimit(f64 framesPerSecond);
    // The limit in use, in frames per second; 0 without one.
    [[nodiscard]] f64 frameRateLimit() const;
    // True when the driver tells when a frame is on the screen (VK_KHR_present_wait and VK_KHR_present_id):
    // without it the low latency does not wait for the screen, and there is no
    // FrameTimings::latencyMilliseconds.
    [[nodiscard]] bool presentWaitSupported() const;
    // Turns the low latency on or off (DeviceDesc::lowLatency), from the next wait. Without it the program
    // reads the input, and then beginFrame waits for the GPU to be free; and with vsync the frames that are
    // ready early queue up for the display. The input gets old in both places.
    //
    // With it, waitForNextFrame does those waits before. It leaves no more frames on their way to the screen
    // than it takes to lose none: none when the CPU and the GPU make a frame in half the time between two
    // refreshes of the display, one when they stay within the whole of it. When they take longer, without
    // vsync, or without presentWaitSupported, it only waits for the GPU.
    void setLowLatency(bool enabled);
    [[nodiscard]] bool lowLatency() const;
    // Waits until the next frame should begin: for the screen, with the low latency, then for the frame-rate
    // limit. Returns at once without either, or when the frame is already late. Call it at the start of an
    // iteration, before reading input, so that the
    // wait does not make the input older; otherwise beginFrame waits by itself. It waits once per frame:
    // until the next beginFrame, further calls return at once. Not between beginFrame and endFrame. The wait
    // is not CPU time (FrameTimings::cpuMilliseconds).
    void waitForNextFrame();

    // The times of the most recent frame the GPU has finished (see FrameTimings). beginFrame reads them when
    // the frame's slot comes round again, usually two frames after the frame was submitted: reading them then
    // never waits for the GPU. The reference stays valid, and its contents change at each beginFrame.
    [[nodiscard]] const FrameTimings& frameTimings() const;
    // True when the GPU can time its work, for CommandList timers and FrameTimings: the graphics queue writes
    // timestamps. A few GPUs cannot; then timers record nothing.
    [[nodiscard]] bool gpuTimersSupported() const;

    // How far the GPU has got in the latest frames submitted, at most kFramesInFlight, the oldest first. It
    // does not wait: the GPU moves on meanwhile. Empty without markers (gpuMarkersSupported), and on NVIDIA,
    // whose driver tells only once the device is lost. For tests and for looking at a GPU that seems stuck:
    // when the device is lost the engine writes the same in the log by itself, then panics.
    [[nodiscard]] std::vector<FrameProgress> gpuProgress() const;
    // True when frames record GPU markers: DeviceDesc::gpuMarkers is on and the driver has an extension for
    // them, as Mesa's for AMD and NVIDIA's do.
    [[nodiscard]] bool gpuMarkersSupported() const;

private:
    friend class CommandList;
    struct Impl;
    explicit Device(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::rhi

// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/rhi/Buffer.h"

namespace kay::rhi
{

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

// The selected GPU, for logs and the debug UI.
struct GpuInfo
{
    std::string name;
    std::string driver; // driver name and version, e.g. "radv Mesa 26.2.8"
    GpuType type = GpuType::Other;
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
    bool vsync = true;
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
};

// The Vulkan instance, the selected GPU, its graphics queue and, with a window, the swapchain and the frames
// in flight. It also owns the GPU resources (buffers) and their memory.
//
// One Device at a time per process: volk keeps the Vulkan function pointers in process-wide variables, loaded
// for the most recently created device. Main thread only for now.
//
// Environment variables read by create():
//   KAY_GPU=<text>            use the first suitable GPU whose name contains <text> (any case), e.g. llvmpipe
//   KAY_VRAM_BUDGET_MB=<n>    simulate a video memory budget of <n> MiB (see memoryBudgetOverruns)
//   KAY_ALLOW_NO_VALIDATION=1 start without validation when it is requested but not installed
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
    // Copies `out.size()` bytes of the buffer, from `offset`, into `out`. Waits for the GPU to finish all
    // submitted work first: slow, for tests and tools. Returns false (logged) when the range does not fit.
    [[nodiscard]] bool readBuffer(BufferHandle buffer, u64 offset, std::span<std::byte> out);

    // Video memory used by the engine, and its budget.
    [[nodiscard]] MemoryStats memoryStats() const;
    // Allocations that left the engine over the budget simulated with KAY_VRAM_BUDGET_MB. Like validation
    // messages, a non-zero count fails tests and the sandbox.
    [[nodiscard]] u32 memoryBudgetOverruns() const;

    // Frame loop, for a device created with a window.
    //
    // beginFrame waits until a frame slot is free and acquires the next swapchain image. It rebuilds the
    // swapchain first when `drawableSize` (Window::pixelSize) has changed or the window system asked for it.
    // It returns false when there is nothing to draw into this time, for example while the window has zero
    // size: skip the frame and call beginFrame again on the next iteration. After true, record the frame and
    // call endFrame.
    [[nodiscard]] bool beginFrame(platform::Extent2D drawableSize);
    // M1 stand-in for the render graph: clears the swapchain image to a color in linear space.
    void clearBackbuffer(f32 red, f32 green, f32 blue);
    // Submits the frame and presents it.
    void endFrame();
    // Size of the swapchain images; zero before the first frame. It can differ from the drawable size when
    // the window system imposes its own.
    [[nodiscard]] platform::Extent2D backbufferSize() const;

private:
    struct Impl;
    explicit Device(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::rhi

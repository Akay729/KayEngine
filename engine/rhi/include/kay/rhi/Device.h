// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"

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
// in flight.
//
// One Device at a time per process: volk keeps the Vulkan function pointers in process-wide variables, loaded
// for the most recently created device. Main thread only for now.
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

// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "kay/core/Types.h"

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
    // Khronos validation layer, with synchronization validation. Every warning and error it reports is logged
    // and counted (see validationMessageCount). On by default in Debug builds; when the layer is not
    // installed the device is created without it, after a warning.
#if defined(NDEBUG)
    bool enableValidation = false;
#else
    bool enableValidation = true;
#endif
};

// The Vulkan instance, the selected GPU and its graphics queue.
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
    // Validation-layer and loader warnings and errors reported so far. A milestone is done only when this
    // stays at zero.
    [[nodiscard]] u32 validationMessageCount() const;
    // Blocks until the GPU has finished all submitted work.
    void waitIdle();

private:
    struct Impl;
    explicit Device(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::rhi

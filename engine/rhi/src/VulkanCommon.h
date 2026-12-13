// SPDX-License-Identifier: MIT
// Private to rhi: the only header that includes Vulkan. CMake defines VK_NO_PROTOTYPES for this module,
// because volk declares every Vulkan function as a pointer variable and the Khronos prototypes would clash
// with it.
#pragma once

#include <string_view>

#include <VkBootstrap.h>
#include <volk.h>

#include "kay/core/Types.h"

namespace kay::rhi
{

// Names for logs, e.g. "VK_ERROR_DEVICE_LOST", "B8G8R8A8_SRGB", "fifo".
[[nodiscard]] std::string_view toString(VkResult result);
[[nodiscard]] std::string_view toString(VkFormat format);
[[nodiscard]] std::string_view toString(VkPresentModeKHR mode);

// VK_MAKE_API_VERSION(0, major, minor, patch) and the parts of a version it packs. The Khronos macros use C
// casts, which the warning flags reject.
[[nodiscard]] constexpr u32 makeApiVersion(u32 major, u32 minor, u32 patch)
{
    return (major << 22u) | (minor << 12u) | patch;
}
[[nodiscard]] constexpr u32 apiVersionMajor(u32 version)
{
    return (version >> 22u) & 0x7Fu;
}
[[nodiscard]] constexpr u32 apiVersionMinor(u32 version)
{
    return (version >> 12u) & 0x3FFu;
}
[[nodiscard]] constexpr u32 apiVersionPatch(u32 version)
{
    return version & 0xFFFu;
}

} // namespace kay::rhi

// SPDX-License-Identifier: MIT
// Private to rhi: Vulkan Memory Allocator with KayEngine's configuration. Include this header, never
// vk_mem_alloc.h directly: the macros below must be the same in every file, VmaUsage.cpp included.
#pragma once

// volk first: vk_mem_alloc.h declares vmaImportVulkanFunctionsFromVolk only when volk.h is already included.
#include "VulkanCommon.h"
#include "kay/core/Assert.h"

// VMA gets every Vulkan function from volk (vmaImportVulkanFunctionsFromVolk), never from the prototypes,
// which VK_NO_PROTOTYPES hides, and never by querying the loader on its own.
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
// VMA's internal checks follow the engine's assert policy (on in Debug and profile builds).
#define VMA_ASSERT(expression) KAY_ASSERT(expression)

#include <vk_mem_alloc.h>

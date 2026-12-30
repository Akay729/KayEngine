// SPDX-License-Identifier: MIT
// Private to rhi: the GPU timers as zones of the profiler, in the builds with KAY_TRACY (kay/core/Profile.h).
// Without it the class is empty and its functions do nothing.
//
// The zones use Tracy's own Vulkan context, which writes its timestamps beside those of FrameTimings:
// - The context is created when a profiler is connected, at the start of a frame, not with the device: Tracy
//   allows 256 of them in a process, and the tests create more devices than that. Without a profiler there is
//   no context and no timestamp more.
// - With VK_EXT_calibrated_timestamps the zones of the GPU stay aligned with those of the CPU; without it
// they
//   are aligned once, and the two clocks may drift apart.
// - Not thread-safe, like the CommandList: one thread records the frame. Command buffers recorded on several
//   threads (M7.7) need a context each.
#pragma once

#include <memory>
#include <string_view>

#include "VulkanCommon.h"
#include "kay/core/Profile.h"
#include "kay/core/Types.h"

namespace kay::rhi
{

#if KAY_TRACY_ENABLED

class GpuProfiler
{
public:
    GpuProfiler();
    ~GpuProfiler();
    GpuProfiler(const GpuProfiler&) = delete;
    GpuProfiler& operator=(const GpuProfiler&) = delete;
    GpuProfiler(GpuProfiler&&) = delete;
    GpuProfiler& operator=(GpuProfiler&&) = delete;

    struct Desc
    {
        VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
        VkDevice device = VK_NULL_HANDLE; // with the feature hostQueryReset
        VkQueue queue = VK_NULL_HANDLE;   // writes timestamps
        u32 queueFamily = 0;
        bool calibratedTimestamps = false; // VK_EXT_calibrated_timestamps is enabled
    };
    // Only remembers the device; without it the other functions do nothing.
    void setUp(const Desc& desc);
    // Sends the last zones and destroys the context: when the GPU is idle, before the device is destroyed.
    void shutDown();

    // At the start of a frame's command buffer, outside renderings: sends the zones that the GPU has
    // finished.
    void beginFrame(VkCommandBuffer commands);
    // Zones nest, and must all end in the frame that began them.
    void beginZone(VkCommandBuffer commands, std::string_view name);
    void endZone();

private:
    struct State;
    std::unique_ptr<State> m_state;
};

#else

class GpuProfiler
{
public:
    void shutDown() {}
    void beginFrame(VkCommandBuffer /*commands*/) {}
    void beginZone(VkCommandBuffer /*commands*/, std::string_view /*name*/) {}
    void endZone() {}
};

#endif

} // namespace kay::rhi

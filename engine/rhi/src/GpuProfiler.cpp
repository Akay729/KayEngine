// SPDX-License-Identifier: MIT
// The GPU zones of the profiler, on Tracy's Vulkan context. Compiled only with KAY_TRACY.
#include "GpuProfiler.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <vector>

// After volk (VulkanCommon.h): the functions that this header calls are volk's pointers.
#include <tracy/TracyVulkan.hpp>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/rhi/Device.h"

namespace kay::rhi
{
namespace
{

// The clock of the CPU that Tracy asks the driver to read together with the GPU's.
#if defined(_WIN32)
constexpr VkTimeDomainEXT kCpuTimeDomain = VK_TIME_DOMAIN_QUERY_PERFORMANCE_COUNTER_EXT;
#else
constexpr VkTimeDomainEXT kCpuTimeDomain = VK_TIME_DOMAIN_CLOCK_MONOTONIC_RAW_EXT;
#endif

constexpr std::string_view kContextName = "Graphics queue";

[[nodiscard]] bool canCalibrate(VkPhysicalDevice physicalDevice)
{
    if (vkGetPhysicalDeviceCalibrateableTimeDomainsEXT == nullptr || vkGetCalibratedTimestampsEXT == nullptr)
    {
        return false;
    }
    std::vector<VkTimeDomainEXT> domains;
    if (!succeeded(
            queryList(
                domains, [physicalDevice](u32* count, VkTimeDomainEXT* data)
                { return vkGetPhysicalDeviceCalibrateableTimeDomainsEXT(physicalDevice, count, data); }),
            "vkGetPhysicalDeviceCalibrateableTimeDomainsEXT"))
    {
        return false;
    }
    return std::find(domains.begin(), domains.end(), kCpuTimeDomain) != domains.end();
}

} // namespace

struct GpuProfiler::State
{
    Desc desc;
    tracy::VkCtx* context = nullptr;
    bool failed = false; // no context can be created: it is not tried again at every frame
    // The open zones, innermost last. Destroying one ends it on the GPU.
    std::array<std::optional<tracy::VkCtxScope>, kMaxGpuTimers> zones;
    u32 zoneCount = 0;

    void createContext();
    [[nodiscard]] tracy::VkCtx* createUncalibratedContext() const;
};

void GpuProfiler::State::createContext()
{
    if (desc.calibratedTimestamps && canCalibrate(desc.physicalDevice))
    {
        context = TracyVkContextHostCalibrated(desc.physicalDevice, desc.device, vkResetQueryPool,
                                               vkGetPhysicalDeviceCalibrateableTimeDomainsEXT,
                                               vkGetCalibratedTimestampsEXT);
        logDebug("Profiler: GPU zones with calibrated timestamps");
    }
    else
    {
        context = createUncalibratedContext();
        if (context == nullptr)
        {
            failed = true;
            logWarn("Profiler: no GPU zones, their context could not be created");
            return;
        }
        logInfo("Profiler: the driver has no calibrated timestamps, so the GPU zones may drift away from "
                "those of the CPU");
    }
    TracyVkContextName(context, kContextName.data(), static_cast<uint16_t>(kContextName.size()));
}

// Tracy submits a few commands of its own to read the clock of the GPU, and waits for them: once, when the
// profiler connects. It records the same command buffer several times, hence the flag of the pool.
tracy::VkCtx* GpuProfiler::State::createUncalibratedContext() const
{
    VkCommandPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = desc.queueFamily;
    VkCommandPool pool = VK_NULL_HANDLE;
    if (!succeeded(vkCreateCommandPool(desc.device, &poolInfo, nullptr, &pool),
                   "vkCreateCommandPool (profiler)"))
    {
        return nullptr;
    }
    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandPool = pool;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = 1;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    tracy::VkCtx* created = nullptr;
    if (succeeded(vkAllocateCommandBuffers(desc.device, &allocateInfo, &commands),
                  "vkAllocateCommandBuffers (profiler)"))
    {
        created = TracyVkContext(desc.physicalDevice, desc.device, desc.queue, commands);
    }
    vkDestroyCommandPool(desc.device, pool, nullptr);
    return created;
}

GpuProfiler::GpuProfiler() = default;

GpuProfiler::~GpuProfiler()
{
    KAY_ASSERT_MSG(m_state == nullptr, "GpuProfiler destroyed without shutDown");
}

void GpuProfiler::setUp(const Desc& desc)
{
    m_state = std::make_unique<State>();
    m_state->desc = desc;
}

void GpuProfiler::shutDown()
{
    if (m_state != nullptr && m_state->context != nullptr)
    {
        // Zones are still open only when the program gives up in the middle of a frame.
        for (std::optional<tracy::VkCtxScope>& zone : m_state->zones)
        {
            zone.reset();
        }
        // The frames that finished after the last beginFrame. Twice: one call stops at the end of the pool.
        TracyVkCollectHost(m_state->context);
        TracyVkCollectHost(m_state->context);
        TracyVkDestroy(m_state->context);
    }
    m_state.reset();
}

void GpuProfiler::beginFrame(VkCommandBuffer commands)
{
    if (m_state == nullptr || m_state->failed)
    {
        return;
    }
    if (m_state->context == nullptr)
    {
        if (!KAY_PROFILE_CONNECTED())
        {
            return;
        }
        m_state->createContext();
        if (m_state->context == nullptr)
        {
            return;
        }
    }
    TracyVkCollect(m_state->context, commands);
}

void GpuProfiler::beginZone(VkCommandBuffer commands, std::string_view name)
{
    if (m_state == nullptr || m_state->context == nullptr)
    {
        return; // the context appears only in beginFrame, so the zones of a frame are all there or none is
    }
    KAY_ASSERT(m_state->zoneCount < m_state->zones.size());
    m_state->zones[m_state->zoneCount].emplace(m_state->context, static_cast<uint32_t>(__LINE__), __FILE__,
                                               std::strlen(__FILE__), __func__, std::strlen(__func__),
                                               name.data(), name.size(), commands, true);
    ++m_state->zoneCount;
}

void GpuProfiler::endZone()
{
    if (m_state == nullptr || m_state->context == nullptr)
    {
        return;
    }
    KAY_ASSERT(m_state->zoneCount > 0);
    --m_state->zoneCount;
    m_state->zones[m_state->zoneCount].reset();
}

} // namespace kay::rhi

// SPDX-License-Identifier: MIT
// When the frames get to the screen: the wait that keeps the input fresh with vsync, and the latency of
// FrameTimings. All on the thread of the frames: Vulkan lets one thread at a time use a swapchain.
#include <algorithm>
#include <array>
#include <cstddef>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/rhi/Device.h"

namespace kay::rhi
{
namespace
{

// How many frames may still be on their way to the screen when the next one begins (Impl::queuedFrames):
// - none, when the CPU and the GPU make a frame, one after the other, in half the time between two refreshes:
//   the compositor of the desktop wants it well before the refresh;
// - one, when they stay within the whole of it, as with the dynamic resolution (render), which aims at 90%;
// - any number otherwise: there is no wait. The GPU sets the pace then, and the screen does not make the
//   frames queue up.
// Frames that take longer than the end of a level go to the next; kSteadyFrames of them in a row below where
// the one before begins go back to it. The space between the two keeps the rhythm steady.
constexpr u32 kAnyNumber = 2;
constexpr std::array<f64, kAnyNumber> kLevelBegins = {0.50, 0.96};
constexpr std::array<f64, kAnyNumber> kLevelEnds = {0.65, 1.02};
constexpr i32 kSteadyFrames = 30;
// The weight of the latest frame in the average that is compared with them: a single slow frame is over when
// its time is known, and says nothing of the next.
constexpr f64 kNewFrameWeight = 0.125;
// A frame that came to the screen late, with none on its way behind it: a longer wait before trying again.
constexpr i32 kFramesAfterMiss = 1200;
// The longest time from a frame to the next because of the wait, in times between two refreshes. A long queue
// shortens a little at each frame, instead of stopping the game once until it is over; and where the frames
// come to the screen late or never, as with a hidden window or a screen that is off, the wait costs next to
// nothing.
constexpr f64 kLongestFrame = 1.2;

} // namespace

bool Device::Impl::enablePresentWait(vkb::PhysicalDevice& gpu)
{
    VkPhysicalDevicePresentIdFeaturesKHR id{};
    id.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR;
    id.presentId = VK_TRUE;
    VkPhysicalDevicePresentWaitFeaturesKHR wait{};
    wait.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR;
    wait.presentWait = VK_TRUE;
    return gpu.enable_extension_if_present(VK_KHR_PRESENT_ID_EXTENSION_NAME) &&
           gpu.enable_extension_features_if_present(id) &&
           gpu.enable_extension_if_present(VK_KHR_PRESENT_WAIT_EXTENSION_NAME) &&
           gpu.enable_extension_features_if_present(wait);
}

bool Device::Impl::waitForPresent(u64 id, u64 timeoutNs)
{
    const VkResult waited = vkWaitForPresentKHR(device.device, swapchain.swapchain, id, timeoutNs);
    switch (waited)
    {
        case VK_SUCCESS:
        case VK_SUBOPTIMAL_KHR:
            return true;
        case VK_TIMEOUT:
            return false;
        case VK_ERROR_OUT_OF_DATE_KHR:
            // beginFrame makes the new swapchain, and forgets the frames of this one.
            swapchainOutdated = true;
            return false;
        default:
            failed("vkWaitForPresentKHR", waited);
    }
}

void Device::Impl::addPresent()
{
    if (pendingPresentCount == kMaxPendingPresents)
    {
        removePresents(1);
    }
    pendingPresents[pendingPresentCount] = {lastPresentId, inputNs};
    ++pendingPresentCount;
}

void Device::Impl::removePresents(usize count)
{
    std::shift_left(pendingPresents.begin(), pendingPresents.end(), static_cast<std::ptrdiff_t>(count));
    pendingPresentCount -= count;
}

void Device::Impl::lookForPresents()
{
    if (!presentWait || swapchain.swapchain == VK_NULL_HANDLE)
    {
        return;
    }
    usize shown = 0;
    while (shown < pendingPresentCount && waitForPresent(pendingPresents[shown].id, 0))
    {
        ++shown;
    }
    if (shown == 0)
    {
        return;
    }
    latencyMilliseconds = static_cast<f64>(monotonicNanoseconds() - pendingPresents[shown - 1].inputNs) / 1e6;
    latencyAvailable = true;
    removePresents(shown);
}

void Device::Impl::waitForScreen()
{
    lookForPresents();
    if (!presentWait || !lowLatency || !vsync || swapchainOutdated)
    {
        queuedFrames = kAnyNumber;
        steadyFrames = 0;
        inStepWithScreen = false;
        return;
    }
    const f64 refreshRate = static_cast<f64>(window->displayRefreshRate());
    const f64 period = refreshRate > 0.0 ? 1000.0 / refreshRate : 0.0;
    chooseQueuedFrames(period);
    if (queuedFrames == kAnyNumber || pendingPresentCount <= queuedFrames)
    {
        return;
    }
    KAY_PROFILE_ZONE("Wait for the screen");
    const PendingPresent target = pendingPresents[pendingPresentCount - 1 - queuedFrames];
    const u64 now = monotonicNanoseconds();
    const u64 latest = inputNs + static_cast<u64>(period * kLongestFrame * 1e6);
    if (!waitForPresent(target.id, latest > now ? latest - now : 0))
    {
        if (queuedFrames == 0 && inStepWithScreen)
        {
            queuedFrames = 1;
            steadyFrames = -kFramesAfterMiss;
        }
        inStepWithScreen = false;
        return;
    }
    inStepWithScreen = true;
    lookForPresents();
}

void Device::Impl::chooseQueuedFrames(f64 period)
{
    if (period <= 0.0 || !frameTimings.gpuTimesAvailable)
    {
        queuedFrames = kAnyNumber;
        return;
    }
    const f64 latestWork = frameTimings.cpuMilliseconds + frameTimings.gpuMilliseconds;
    workMilliseconds += (latestWork - workMilliseconds) * kNewFrameWeight;
    const f64 part = workMilliseconds / period;
    while (queuedFrames < kAnyNumber && part > kLevelEnds[queuedFrames])
    {
        ++queuedFrames;
    }
    if (queuedFrames == 0 || part > kLevelBegins[queuedFrames - 1])
    {
        steadyFrames = std::min(steadyFrames, 0);
        return;
    }
    if (++steadyFrames >= kSteadyFrames)
    {
        --queuedFrames;
        steadyFrames = 0;
        inStepWithScreen = false;
    }
}

bool Device::presentWaitSupported() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->presentWait;
}

void Device::setLowLatency(bool enabled)
{
    KAY_ASSERT(m_impl != nullptr);
    m_impl->lowLatency = enabled;
}

bool Device::lowLatency() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->lowLatency;
}

} // namespace kay::rhi

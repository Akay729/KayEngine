// SPDX-License-Identifier: MIT
#include "kay/rhi/Device.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "DeviceImpl.h"
#include "VulkanCommon.h"
#include "kay/core/Assert.h"
#include "kay/core/Environment.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/rhi/CommandList.h"

namespace kay::rhi
{
namespace
{

// Swapchain images to ask for: one on screen, one waiting for its turn, one being drawn.
constexpr u32 kDesiredSwapchainImages = 3;
// Longest wait for a swapchain image. A compositor that stops handing images back (for a hidden window, say)
// must not freeze the main loop: after this long the frame is skipped and events keep flowing.
constexpr u64 kAcquireTimeoutNs = 100'000'000;

constexpr const char* kValidationLayerName = "VK_LAYER_KHRONOS_validation";
// pMessageIdName of the messages the Vulkan loader itself sends to debug messengers.
constexpr std::string_view kLoaderMessageIdName = "Loader Message";
// Start and end of the loader's warning for a driver whose vkCreateInstance returned -9,
// VK_ERROR_INCOMPATIBLE_DRIVER: the driver is for other hardware or another system (Mesa's Dozen, for
// Direct3D 12 under WSL, installed by Fedora's mesa-vulkan-drivers) and the loader simply skips it.
constexpr std::string_view kIncompatibleDriverStart =
    "terminator_CreateInstance: Received return code -9 from call to vkCreateInstance in ICD ";
constexpr std::string_view kIncompatibleDriverEnd = ". Skipping this driver.";
// Set to 1 to let a device that asks for validation start without it when the layer is not installed.
constexpr const char* kAllowNoValidationVariable = "KAY_ALLOW_NO_VALIDATION";
// Picks the GPU whose name contains this text, among those that meet the requirements.
constexpr const char* kGpuVariable = "KAY_GPU";
// Set to 0 to copy the uploads that do not wait on the graphics queue.
constexpr const char* kTransferQueueVariable = "KAY_TRANSFER_QUEUE";
// The most rows that a queue may ask to copy together: with more, a piece of a large texture would take too
// much of the ring.
constexpr u32 kMaxUploadRowGranularity = 64;

// Value of the boolean layer settings below. vk-bootstrap copies the setting but not the value it points to,
// so the value must outlive the builder: a constant does.
constexpr VkBool32 kLayerSettingTrue = VK_TRUE;

[[nodiscard]] bool meetsRequiredVersion(u32 version)
{
    const u32 major = apiVersionMajor(version);
    return major > kRequiredApiMajor ||
           (major == kRequiredApiMajor && apiVersionMinor(version) >= kRequiredApiMinor);
}

// Copies a fixed-size, NUL-terminated string from a Vulkan structure, stopping at the end of the array if the
// terminator is missing.
template <usize N>
[[nodiscard]] std::string fixedString(const char (&text)[N])
{
    return std::string(text, std::find(text, text + N, '\0'));
}

// True when `text` contains `part`, comparing ASCII letters without case.
[[nodiscard]] bool containsIgnoringCase(std::string_view text, std::string_view part)
{
    const auto lower = [](char c)
    {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    };
    const auto found = std::search(text.begin(), text.end(), part.begin(), part.end(),
                                   [&lower](char a, char b) { return lower(a) == lower(b); });
    return found != text.end() || part.empty();
}

// True when the loader or a driver offers the instance extension. Layer extensions are left out on purpose:
// they exist only while their layer is enabled.
[[nodiscard]] bool hasLoaderInstanceExtension(std::string_view name)
{
    std::vector<VkExtensionProperties> extensions;
    const VkResult result =
        queryList(extensions, [](u32* count, VkExtensionProperties* data)
                  { return vkEnumerateInstanceExtensionProperties(nullptr, count, data); });
    if (result != VK_SUCCESS)
    {
        return false;
    }
    return std::any_of(extensions.begin(), extensions.end(), [name](const VkExtensionProperties& extension)
                       { return fixedString(extension.extensionName) == name; });
}

// A frame-rate limit as the device keeps it: 0 for none (also for negative values and NaN, which fail the
// comparison), at least 1 frame per second otherwise.
[[nodiscard]] f64 validFrameRateLimit(f64 framesPerSecond)
{
    return framesPerSecond > 0.0 ? std::max(framesPerSecond, 1.0) : 0.0;
}

// Nanoseconds between two frame starts under the limit; 0 for no limit.
[[nodiscard]] u64 frameIntervalNanoseconds(f64 limit)
{
    return limit > 0.0 ? static_cast<u64>(std::llround(1e9 / limit)) : 0;
}

[[nodiscard]] GpuType toGpuType(VkPhysicalDeviceType type)
{
    switch (type)
    {
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
            return GpuType::Integrated;
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
            return GpuType::Discrete;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
            return GpuType::Virtual;
        case VK_PHYSICAL_DEVICE_TYPE_CPU:
            return GpuType::Cpu;
        default:
            return GpuType::Other;
    }
}

// Preference when several GPUs qualify: discrete first, a software implementation only as a last resort.
[[nodiscard]] u32 preferenceRank(GpuType type)
{
    switch (type)
    {
        case GpuType::Discrete:
            return 4;
        case GpuType::Integrated:
            return 3;
        case GpuType::Virtual:
            return 2;
        case GpuType::Cpu:
            return 1;
        case GpuType::Other:
            return 0;
    }
    return 0;
}

[[nodiscard]] u64 largestDeviceLocalHeap(const VkPhysicalDeviceMemoryProperties& memory)
{
    u64 largest = 0;
    for (u32 i = 0; i < memory.memoryHeapCount; ++i)
    {
        const VkMemoryHeap& heap = memory.memoryHeaps[i];
        if ((heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0)
        {
            largest = std::max<u64>(largest, heap.size);
        }
    }
    return largest;
}

// Among GPUs that meet every requirement: the preferred type first, then the larger video memory.
[[nodiscard]] bool isPreferredGpu(const vkb::PhysicalDevice& candidate, const vkb::PhysicalDevice& current)
{
    const u32 candidateRank = preferenceRank(toGpuType(candidate.properties.deviceType));
    const u32 currentRank = preferenceRank(toGpuType(current.properties.deviceType));
    if (candidateRank != currentRank)
    {
        return candidateRank > currentRank;
    }
    return largestDeviceLocalHeap(candidate.memory_properties) >
           largestDeviceLocalHeap(current.memory_properties);
}

// The engine records and submits everything on one queue (ARCHITECTURE.md §4): the first family that supports
// graphics and compute and, when there is a surface, can present to it.
[[nodiscard]] std::optional<u32> findQueueFamily(const vkb::PhysicalDevice& gpu, VkSurfaceKHR surface)
{
    const std::vector<VkQueueFamilyProperties> families = gpu.get_queue_families();
    for (usize index = 0; index < families.size(); ++index)
    {
        constexpr VkQueueFlags kRequired = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        if ((families[index].queueFlags & kRequired) != kRequired || families[index].queueCount == 0)
        {
            continue;
        }
        const auto family = static_cast<u32>(index);
        if (surface != VK_NULL_HANDLE)
        {
            VkBool32 canPresent = VK_FALSE;
            const VkResult result =
                vkGetPhysicalDeviceSurfaceSupportKHR(gpu.physical_device, family, surface, &canPresent);
            if (result != VK_SUCCESS || canPresent == VK_FALSE)
            {
                continue;
            }
        }
        return family;
    }
    return std::nullopt;
}

// True when the fragment shaders can compare a value among the pixels that the GPU computes together, and
// read that of the first of them (shaders/lighting.slang): properties, not features that vk-bootstrap can
// require.
[[nodiscard]] bool hasFragmentSubgroups(const vkb::PhysicalDevice& gpu)
{
    VkPhysicalDeviceVulkan11Properties properties11{};
    properties11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES;
    VkPhysicalDeviceProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &properties11;
    vkGetPhysicalDeviceProperties2(gpu.physical_device, &properties);
    constexpr VkSubgroupFeatureFlags kOperations =
        VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_VOTE_BIT | VK_SUBGROUP_FEATURE_BALLOT_BIT;
    return (properties11.subgroupSupportedStages & VK_SHADER_STAGE_FRAGMENT_BIT) != 0 &&
           (properties11.subgroupSupportedOperations & kOperations) == kOperations;
}

// Turns the ray queries on, if the GPU has all that they need. `scratchAlignment` as in Device::Impl.
[[nodiscard]] bool enableRayQueries(vkb::PhysicalDevice& gpu, u64& scratchAlignment)
{
    const std::vector<const char*> extensions = {VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
                                                 VK_KHR_RAY_QUERY_EXTENSION_NAME,
                                                 VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME};
    for (const char* const extension : extensions)
    {
        if (!gpu.is_extension_present(extension))
        {
            return false;
        }
    }
    VkPhysicalDeviceRayQueryFeaturesKHR query{};
    query.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    VkPhysicalDeviceAccelerationStructureFeaturesKHR structure{};
    structure.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    structure.pNext = &query;
    VkPhysicalDeviceFeatures2 features{};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features.pNext = &structure;
    vkGetPhysicalDeviceFeatures2(gpu.physical_device, &features);
    if (query.rayQuery == VK_FALSE || structure.accelerationStructure == VK_FALSE)
    {
        return false;
    }
    // These two alone, and not all that the GPU can do.
    query = {};
    query.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    query.rayQuery = VK_TRUE;
    structure = {};
    structure.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    structure.accelerationStructure = VK_TRUE;
    VkPhysicalDeviceAccelerationStructurePropertiesKHR limits{};
    limits.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
    VkPhysicalDeviceProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &limits;
    vkGetPhysicalDeviceProperties2(gpu.physical_device, &properties);
    scratchAlignment = std::max<u64>(limits.minAccelerationStructureScratchOffsetAlignment, 1);
    return gpu.enable_extensions_if_present(extensions) &&
           gpu.enable_extension_features_if_present(structure) &&
           gpu.enable_extension_features_if_present(query);
}

[[nodiscard]] GpuInfo describeGpu(const vkb::PhysicalDevice& gpu)
{
    VkPhysicalDeviceVulkan12Properties properties12{};
    properties12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES;
    VkPhysicalDeviceProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &properties12;
    vkGetPhysicalDeviceProperties2(gpu.physical_device, &properties);

    GpuInfo info;
    info.name = fixedString(properties.properties.deviceName);
    info.type = toGpuType(properties.properties.deviceType);
    info.vendorId = properties.properties.vendorID;
    info.deviceId = properties.properties.deviceID;
    info.apiVersionMajor = apiVersionMajor(properties.properties.apiVersion);
    info.apiVersionMinor = apiVersionMinor(properties.properties.apiVersion);
    info.apiVersionPatch = apiVersionPatch(properties.properties.apiVersion);
    info.driver = fixedString(properties12.driverName);
    const std::string driverInfo = fixedString(properties12.driverInfo);
    if (!driverInfo.empty())
    {
        info.driver += ' ';
        info.driver += driverInfo;
    }
    info.deviceLocalMemory = largestDeviceLocalHeap(gpu.memory_properties);
    return info;
}

// Layout transition of a whole single-mip color image, with explicit stages and accesses (synchronization2).
void transitionColorImage(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout oldLayout,
                          VkImageLayout newLayout, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                          VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess)
{
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = srcStage;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;

    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commandBuffer, &dependency);
}

// True for the loader's warning about a driver that does not run on this machine: harmless, because the
// loader skips the driver and the others still work, so it must not count as a problem of the machine.
[[nodiscard]] bool isIncompatibleDriverSkipped(std::string_view message)
{
    return message.starts_with(kIncompatibleDriverStart) && message.ends_with(kIncompatibleDriverEnd) &&
           message.size() > kIncompatibleDriverStart.size() + kIncompatibleDriverEnd.size();
}

// Receives the validation layer's and the loader's messages, on whatever thread made the Vulkan call.
// Warnings and errors are counted, apart for each source, because a milestone is done only when there are
// none. Loader messages are labelled as such: they point at the machine (duplicate or broken layer and driver
// manifests), not at the engine. The one exception is the warning for a driver that does not run on this
// machine, logged as information and not counted.
VKAPI_ATTR VkBool32 VKAPI_CALL onDebugMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                              VkDebugUtilsMessageTypeFlagsEXT /*types*/,
                                              const VkDebugUtilsMessengerCallbackDataEXT* data,
                                              void* userData)
{
    const std::string_view message = (data != nullptr && data->pMessage != nullptr)
                                         ? std::string_view(data->pMessage)
                                         : std::string_view();
    const bool fromLoader = data != nullptr && data->pMessageIdName != nullptr &&
                            std::string_view(data->pMessageIdName) == kLoaderMessageIdName;
    const std::string_view source = fromLoader ? "Vulkan loader" : "Vulkan validation";
    auto* const counters = static_cast<DebugMessageCounters*>(userData);
    std::atomic<u32>& counter = fromLoader ? counters->loader : counters->validation;

    if (fromLoader && isIncompatibleDriverSkipped(message))
    {
        logInfo("{}: {} (a driver for other hardware: harmless)", source, message);
    }
    else if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
    {
        logError("{}: {}", source, message);
        counter.fetch_add(1, std::memory_order_relaxed);
    }
    else if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
    {
        logWarn("{}: {}", source, message);
        counter.fetch_add(1, std::memory_order_relaxed);
    }
    else
    {
        logDebug("{}: {}", source, message);
    }
    // VK_TRUE would make the call that triggered the message fail: it is meant for testing the layers
    // themselves.
    return VK_FALSE;
}

} // namespace

std::string_view toString(GpuType type)
{
    switch (type)
    {
        case GpuType::Other:
            return "other";
        case GpuType::Integrated:
            return "integrated";
        case GpuType::Discrete:
            return "discrete";
        case GpuType::Virtual:
            return "virtual";
        case GpuType::Cpu:
            return "cpu";
    }
    return "unknown";
}

std::string_view toString(PresentMode mode)
{
    switch (mode)
    {
        case PresentMode::Fifo:
            return "fifo";
        case PresentMode::FifoRelaxed:
            return "fifo relaxed";
        case PresentMode::Mailbox:
            return "mailbox";
        case PresentMode::Immediate:
            return "immediate";
    }
    return "unknown";
}

Device::Impl::~Impl()
{
    if (device.device != VK_NULL_HANDLE)
    {
        // Nothing may still be running on the GPU when the objects it uses are destroyed.
        waitUntilIdle();
        gpuProfiler.shutDown();
        // The swapchain textures first: destroyMemoryResources destroys only the textures rhi owns.
        destroySwapchainImages();
        if (swapchain.swapchain != VK_NULL_HANDLE)
        {
            vkb::destroy_swapchain(swapchain);
        }
        destroyMemoryResources();
        destroyPipelineResources();
        destroyBindlessResources();
        // Destroying a null handle is a no-op, so partly created slots need no special case.
        for (FrameSlot& slot : frames)
        {
            vkDestroyQueryPool(device.device, slot.timestampPool, nullptr);
            vkDestroySemaphore(device.device, slot.imageAcquired, nullptr);
            vkDestroyCommandPool(device.device, slot.commandPool, nullptr);
            destroyRenderingParts(slot.renderingParts);
        }
        destroyRenderingParts(immediateParts);
        vkDestroySemaphore(device.device, frameTimeline, nullptr);
        vkb::destroy_device(device);
    }
    if (surface != VK_NULL_HANDLE)
    {
        vkDestroySurfaceKHR(instance.instance, surface, nullptr);
    }
    if (instance.instance != VK_NULL_HANDLE)
    {
        vkb::destroy_instance(instance);
    }
}

bool Device::Impl::createInstance(const DeviceDesc& desc)
{
    vkb::Result<vkb::SystemInfo> system = vkb::SystemInfo::get_system_info(vkGetInstanceProcAddr);
    if (!system)
    {
        logError("Cannot query the Vulkan layers and extensions: {}", system.error().message());
        return false;
    }

    vkb::InstanceBuilder builder(vkGetInstanceProcAddr);
    builder.set_app_name(desc.applicationName)
        .set_engine_name("KayEngine")
        .require_api_version(kRequiredApiMajor, kRequiredApiMinor, 0)
        // Headless as far as vk-bootstrap knows: otherwise it enables its own guess of the window-system
        // extensions. The window provides the exact list instead.
        .set_headless(true);

    if (desc.window != nullptr)
    {
        const std::span<const char* const> extensions = desc.window->vulkanInstanceExtensions();
        if (extensions.empty())
        {
            return false; // the window has logged why
        }
        builder.enable_extensions(extensions.size(), extensions.data());
    }

    // vk-bootstrap loads the surface and debug-messenger entry points from the first instance of the process
    // and reuses them for every later instance. Had the first instance left these extensions off, the
    // pointers would stay null and a later device with a window or with validation would call them. So every
    // instance enables both when the loader offers them: the first one then provides valid pointers, and the
    // loader's entry points work with any instance.
    if (desc.window == nullptr && hasLoaderInstanceExtension(VK_KHR_SURFACE_EXTENSION_NAME))
    {
        builder.enable_extension(VK_KHR_SURFACE_EXTENSION_NAME); // a window's list already contains it
    }
    const bool loaderHasDebugUtils = hasLoaderInstanceExtension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

    if (desc.enableValidation)
    {
        if (system->validation_layers_available && system->debug_utils_available)
        {
            validationEnabled = true;
            builder.enable_validation_layers(true)
                .set_debug_callback(&onDebugMessage)
                .set_debug_callback_user_data_pointer(&debugMessages)
                .set_debug_messenger_severity(static_cast<VkDebugUtilsMessageSeverityFlagsEXT>(
                    VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                    VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT))
                .set_debug_messenger_type(static_cast<VkDebugUtilsMessageTypeFlagsEXT>(
                    VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                    VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                    VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT))
                // Synchronization validation catches missing barriers, which core validation does not see.
                .add_layer_setting(VkLayerSettingEXT{kValidationLayerName, "validate_sync",
                                                     VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1,
                                                     &kLayerSettingTrue});
        }
        else if (environmentFlag(kAllowNoValidationVariable))
        {
            logWarn(
                "The Vulkan validation layer is not installed: running without validation, as {}=1 allows",
                kAllowNoValidationVariable);
        }
        else
        {
            // Without the layer every check would pass without checking anything: refuse instead.
            logError("Validation was requested but the Vulkan validation layer is not installed (on Fedora: "
                     "sudo dnf install vulkan-validation-layers). To run without it anyway, set {}=1",
                     kAllowNoValidationVariable);
            return false;
        }
    }
    if (!validationEnabled && loaderHasDebugUtils)
    {
        builder.enable_extension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME); // with validation, vk-bootstrap adds it
    }
    debugUtilsEnabled = validationEnabled || loaderHasDebugUtils;

    vkb::Result<vkb::Instance> built = builder.build();
    if (!built)
    {
        logError("Cannot create the Vulkan instance: {} ({})", built.error().message(),
                 toString(built.vk_result()));
        return false;
    }
    instance = built.value();
    // Instance-level functions only: device functions are loaded straight from the device in createDevice,
    // which skips the loader's dispatch.
    volkLoadInstanceOnly(instance.instance);
    return true;
}

bool Device::Impl::createSurface(const platform::Window& target)
{
    // The bridge takes the VkInstance as void* and returns the VkSurfaceKHR as u64 (see Window.h).
    const std::optional<u64> handle = target.createVulkanSurface(instance.instance);
    if (!handle)
    {
        return false; // the window has logged why
    }
    surface = std::bit_cast<VkSurfaceKHR>(*handle);
    window = &target;
    return true;
}

bool Device::Impl::createDevice()
{
    // Every feature the engine relies on (ARCHITECTURE.md §4) is required up front: a GPU without one of them
    // is rejected here, not halfway through a frame.
    VkPhysicalDeviceFeatures features10{};
    features10.multiDrawIndirect = VK_TRUE;
    features10.samplerAnisotropy = VK_TRUE;
    features10.textureCompressionBC = VK_TRUE;
    features10.shaderInt64 = VK_TRUE;
    // The color targets of a pipeline with different write masks (GraphicsPipelineDesc::keptColorTargets).
    features10.independentBlend = VK_TRUE;
    // Storage textures of one and two channels (R8, R16 and RG16, Float and Unorm), for the passes of FSR.
    // Every desktop GPU has it.
    features10.shaderStorageImageExtendedFormats = VK_TRUE;

    VkPhysicalDeviceVulkan11Features features11{};
    features11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    features11.shaderDrawParameters = VK_TRUE;

    VkPhysicalDeviceVulkan12Features features12{};
    features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    features12.drawIndirectCount = VK_TRUE;
    features12.descriptorIndexing = VK_TRUE;
    features12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
    features12.shaderStorageImageArrayNonUniformIndexing = VK_TRUE;
    features12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    features12.descriptorBindingStorageImageUpdateAfterBind = VK_TRUE;
    features12.descriptorBindingPartiallyBound = VK_TRUE;
    features12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    features12.runtimeDescriptorArray = VK_TRUE;
    features12.scalarBlockLayout = VK_TRUE;
    features12.timelineSemaphore = VK_TRUE;
    features12.bufferDeviceAddress = VK_TRUE;
#if KAY_TRACY_ENABLED
    // The profiler's GPU zones reset their queries from the CPU. Every Vulkan 1.2 device has it.
    features12.hostQueryReset = VK_TRUE;
#endif

    VkPhysicalDeviceVulkan13Features features13{};
    features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    features13.synchronization2 = VK_TRUE;
    features13.dynamicRendering = VK_TRUE;
    features13.maintenance4 = VK_TRUE;
    // discard in Slang shaders, which SPIR-V 1.6 expresses as OpDemoteToHelperInvocation (alpha masks of the
    // G-buffer). Every Vulkan 1.3 device has it.
    features13.shaderDemoteToHelperInvocation = VK_TRUE;

    vkb::PhysicalDeviceSelector selector(instance);
    selector.set_minimum_version(kRequiredApiMajor, kRequiredApiMinor)
        .set_required_features(features10)
        .set_required_features_11(features11)
        .set_required_features_12(features12)
        .set_required_features_13(features13);
    if (surface != VK_NULL_HANDLE)
    {
        // The instance is headless for vk-bootstrap (see createInstance), so presenting must be asked for.
        // This also makes the device enable VK_KHR_swapchain.
        selector.set_surface(surface).require_present(true);
    }

    vkb::Result<std::vector<vkb::PhysicalDevice>> candidates = selector.select_devices();
    if (!candidates)
    {
        logError("No GPU meets the requirements (Vulkan {}.{} and the features in ARCHITECTURE.md §4): {}",
                 kRequiredApiMajor, kRequiredApiMinor, candidates.error().message());
        for (const std::string& reason : candidates.detailed_failure_reasons())
        {
            logError("  {}", reason);
        }
        return false;
    }

    // KAY_GPU overrides the preference order: a way to run on a given GPU, llvmpipe included, on a machine
    // that has several.
    const std::optional<std::string> gpuFilter = environmentVariable(kGpuVariable);
    const vkb::PhysicalDevice* chosen = nullptr;
    u32 chosenFamily = 0;
    std::string usableGpus;
    for (const vkb::PhysicalDevice& candidate : candidates.value())
    {
        const std::optional<u32> family = findQueueFamily(candidate, surface);
        if (!family)
        {
            logDebug("GPU {} skipped: no queue family with graphics, compute and presentation",
                     candidate.name);
            continue;
        }
        const VkPhysicalDeviceLimits& limits = candidate.properties.limits;
        if (limits.maxColorAttachments < kMaxColorTargets ||
            limits.maxFragmentOutputAttachments < kMaxColorTargets)
        {
            logDebug("GPU {} skipped: {} color targets, KayEngine needs {}", candidate.name,
                     std::min(limits.maxColorAttachments, limits.maxFragmentOutputAttachments),
                     kMaxColorTargets);
            continue;
        }
        if (!hasFragmentSubgroups(candidate))
        {
            logDebug("GPU {} skipped: no subgroup vote and ballot in the fragment shaders", candidate.name);
            continue;
        }
        logDebug("GPU candidate: {} ({})", candidate.name,
                 toString(toGpuType(candidate.properties.deviceType)));
        usableGpus += usableGpus.empty() ? "" : ", ";
        usableGpus += candidate.name;
        if (gpuFilter.has_value())
        {
            if (chosen == nullptr && containsIgnoringCase(candidate.name, *gpuFilter))
            {
                chosen = &candidate;
                chosenFamily = *family;
            }
        }
        else if (chosen == nullptr || isPreferredGpu(candidate, *chosen))
        {
            chosen = &candidate;
            chosenFamily = *family;
        }
    }
    if (chosen == nullptr)
    {
        if (gpuFilter.has_value())
        {
            logError("{}={} matches none of the GPUs that meet the requirements: {}", kGpuVariable,
                     *gpuFilter, usableGpus.empty() ? std::string("none") : usableGpus);
        }
        else
        {
            logError("No GPU has a queue family with graphics, compute and presentation, {} color targets, "
                     "and subgroup vote and ballot in the fragment shaders",
                     kMaxColorTargets);
        }
        return false;
    }
    if (gpuFilter.has_value())
    {
        logInfo("GPU chosen by {}={}", kGpuVariable, *gpuFilter);
    }

    // Optional: the driver's estimate of the video memory available to the process, for memoryStats.
    vkb::PhysicalDevice selected = *chosen;
    memoryBudgetExtension = selected.enable_extension_if_present(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    // Optional: GPU markers, one way or the other, and the driver's account of a lost device. The markers are
    // for the frames, which a headless device does not have.
    if (gpuMarkersWanted && surface != VK_NULL_HANDLE)
    {
        if (selected.enable_extension_if_present(VK_AMD_BUFFER_MARKER_EXTENSION_NAME))
        {
            markerMethod = GpuMarkerMethod::BufferMarkers;
            VkPhysicalDeviceCoherentMemoryFeaturesAMD coherentMemory{};
            coherentMemory.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COHERENT_MEMORY_FEATURES_AMD;
            coherentMemory.deviceCoherentMemory = VK_TRUE;
            deviceCoherentMemory =
                selected.enable_extension_if_present(VK_AMD_DEVICE_COHERENT_MEMORY_EXTENSION_NAME) &&
                selected.enable_extension_features_if_present(coherentMemory);
        }
        else if (selected.enable_extension_if_present(VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME))
        {
            markerMethod = GpuMarkerMethod::Checkpoints;
        }
    }
    VkPhysicalDeviceFaultFeaturesEXT fault{};
    fault.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT;
    fault.deviceFault = VK_TRUE;
    deviceFaultInfo = selected.enable_extension_if_present(VK_EXT_DEVICE_FAULT_EXTENSION_NAME) &&
                      selected.enable_extension_features_if_present(fault);
    if (surface != VK_NULL_HANDLE)
    {
        presentWait = enablePresentWait(selected);
    }
    if (rayQueriesWanted)
    {
        rayQueries = enableRayQueries(selected, scratchAlignment);
        logInfo("Ray queries: {}", rayQueries ? "on" : "asked for, but this GPU does not have them");
    }
#if KAY_TRACY_ENABLED
    // Optional: the clocks of the CPU and of the GPU read together, to align their zones in the profiler.
    const bool calibratedTimestamps =
        selected.enable_extension_if_present(VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME);
#endif

    // One queue from the chosen family, and one for the uploads where it has a family of its own.
    // vk-bootstrap would otherwise create a queue in every family.
    chooseUploadFamily(selected.get_queue_families(), chosenFamily);
    std::vector<vkb::CustomQueueDescription> queues;
    queues.emplace_back(chosenFamily, std::vector<float>{1.0f});
    if (uploadQueueFamily != chosenFamily)
    {
        queues.emplace_back(uploadQueueFamily, std::vector<float>{1.0f});
    }
    vkb::DeviceBuilder builder(selected);
    builder.custom_queue_setup(queues);
    vkb::Result<vkb::Device> built = builder.build();
    if (!built)
    {
        logError("Cannot create the Vulkan device on {}: {} ({})", chosen->name, built.error().message(),
                 toString(built.vk_result()));
        return false;
    }
    device = built.value();
    // Device functions point straight into the driver: no loader trampoline on every call.
    volkLoadDevice(device.device);

    graphicsQueueFamily = chosenFamily;
    vkGetDeviceQueue(device.device, graphicsQueueFamily, 0, &graphicsQueue);
    vkGetDeviceQueue(device.device, uploadQueueFamily, 0, &uploadQueue);
    gpuInfo = describeGpu(selected);

    // GPU timers need timestamps on the graphics queue. Checked on the family rather than through
    // timestampComputeAndGraphics, which speaks for every graphics and compute queue at once.
    const u32 timestampBits = selected.get_queue_families()[graphicsQueueFamily].timestampValidBits;
    timestampPeriodNs = static_cast<f64>(selected.properties.limits.timestampPeriod);
    gpuTimers = timestampBits > 0 && timestampPeriodNs > 0.0;
    timestampMask = timestampBits >= 64 ? std::numeric_limits<u64>::max() : (u64{1} << timestampBits) - 1;
#if KAY_TRACY_ENABLED
    if (gpuTimers)
    {
        GpuProfiler::Desc profilerDesc;
        profilerDesc.physicalDevice = selected.physical_device;
        profilerDesc.device = device.device;
        profilerDesc.queue = graphicsQueue;
        profilerDesc.queueFamily = graphicsQueueFamily;
        profilerDesc.calibratedTimestamps = calibratedTimestamps;
        gpuProfiler.setUp(profilerDesc);
    }
#endif
    return true;
}

void Device::Impl::chooseUploadFamily(const std::vector<VkQueueFamilyProperties>& families,
                                      u32 graphicsFamily)
{
    uploadQueueFamily = graphicsFamily;
    uploadQueueKind = UploadQueue::Graphics;
    if (environmentVariable(kTransferQueueVariable) == "0")
    {
        logInfo("Uploads on the graphics queue, as {}=0 asks", kTransferQueueVariable);
        return;
    }
    for (const UploadQueue wanted : {UploadQueue::Transfer, UploadQueue::Compute})
    {
        for (u32 index = 0; index < families.size(); ++index)
        {
            const VkQueueFamilyProperties& family = families[index];
            // Vulkan lets a family leave TRANSFER out when it has COMPUTE, which includes it.
            const VkQueueFlags kind =
                family.queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT);
            const bool matches =
                wanted == UploadQueue::Transfer
                    ? kind == VK_QUEUE_TRANSFER_BIT
                    : (kind & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == VK_QUEUE_COMPUTE_BIT;
            // Rows that the queue can copy at a time; 0 when it copies only whole levels, which may not fit
            // the ring.
            const u32 rows = family.minImageTransferGranularity.height;
            if (matches && family.queueCount > 0 && rows > 0 && rows <= kMaxUploadRowGranularity)
            {
                uploadQueueFamily = index;
                uploadQueueKind = wanted;
                uploadRowGranularity = rows;
                return;
            }
        }
    }
}

bool Device::Impl::createFrameResources()
{
    VkSemaphoreTypeCreateInfo timelineType{};
    timelineType.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    timelineType.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    timelineType.initialValue = 0;
    VkSemaphoreCreateInfo timelineInfo{};
    timelineInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    timelineInfo.pNext = &timelineType;
    if (!succeeded(vkCreateSemaphore(device.device, &timelineInfo, nullptr, &frameTimeline),
                   "vkCreateSemaphore (frame timeline)"))
    {
        return false;
    }

    for (FrameSlot& slot : frames)
    {
        VkCommandPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        // Reset as a whole every time the slot comes round again.
        poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        poolInfo.queueFamilyIndex = graphicsQueueFamily;
        if (!succeeded(vkCreateCommandPool(device.device, &poolInfo, nullptr, &slot.commandPool),
                       "vkCreateCommandPool"))
        {
            return false;
        }

        VkCommandBufferAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocateInfo.commandPool = slot.commandPool;
        allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocateInfo.commandBufferCount = 1;
        if (!succeeded(vkAllocateCommandBuffers(device.device, &allocateInfo, &slot.commandBuffer),
                       "vkAllocateCommandBuffers"))
        {
            return false;
        }

        VkSemaphoreCreateInfo binaryInfo{};
        binaryInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        if (!succeeded(vkCreateSemaphore(device.device, &binaryInfo, nullptr, &slot.imageAcquired),
                       "vkCreateSemaphore (image acquired)"))
        {
            return false;
        }

        if (gpuTimers)
        {
            VkQueryPoolCreateInfo queryInfo{};
            queryInfo.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
            queryInfo.queryType = VK_QUERY_TYPE_TIMESTAMP;
            queryInfo.queryCount = kTimestampQueryCount;
            if (!succeeded(vkCreateQueryPool(device.device, &queryInfo, nullptr, &slot.timestampPool),
                           "vkCreateQueryPool"))
            {
                return false;
            }
            setDebugName(VK_OBJECT_TYPE_QUERY_POOL, std::bit_cast<u64>(slot.timestampPool),
                         "Frame timestamps");
        }
    }
    if (!gpuTimers)
    {
        logInfo("GPU times are not available: the graphics queue of {} writes no timestamps", gpuInfo.name);
    }
    return true;
}

bool Device::Impl::chooseSurfaceFormat()
{
    const VkPhysicalDevice gpu = device.physical_device.physical_device;
    std::vector<VkSurfaceFormatKHR> formats;
    if (!succeeded(queryList(formats, [gpu, this](u32* count, VkSurfaceFormatKHR* data)
                             { return vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, count, data); }),
                   "vkGetPhysicalDeviceSurfaceFormatsKHR"))
    {
        return false;
    }

    // Shaders write linear color; an sRGB format encodes it on store (ARCHITECTURE.md §4). BGRA is the order
    // most window systems prefer.
    constexpr std::array<std::pair<VkFormat, Format>, 2> kWanted = {{
        {VK_FORMAT_B8G8R8A8_SRGB, Format::Bgra8Srgb},
        {VK_FORMAT_R8G8B8A8_SRGB, Format::Rgba8Srgb},
    }};
    for (const auto& [vkFormat, format] : kWanted)
    {
        const auto found = std::find_if(formats.begin(), formats.end(),
                                        [vkFormat](const VkSurfaceFormatKHR& candidate)
                                        {
                                            return candidate.format == vkFormat &&
                                                   candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
                                        });
        if (found != formats.end())
        {
            surfaceFormat = *found;
            backbufferFormat = format;
            return true;
        }
    }
    logError("The window offers no sRGB swapchain format (B8G8R8A8_SRGB or R8G8B8A8_SRGB)");
    return false;
}

bool Device::Impl::rebuildSwapchain(platform::Extent2D drawableSize)
{
    KAY_PROFILE_ZONE("Rebuild swapchain");
    // Until a new swapchain exists, every beginFrame tries again.
    swapchainOutdated = true;

    VkSurfaceCapabilitiesKHR capabilities{};
    if (!succeeded(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device.physical_device.physical_device, surface,
                                                             &capabilities),
                   "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
    {
        return false;
    }
    // Some window systems report a zero extent while the window is minimized, and a swapchain cannot be
    // empty.
    if (capabilities.currentExtent.width == 0 || capabilities.currentExtent.height == 0)
    {
        return false;
    }

    // Rare (the window was resized), so waiting for the GPU is simpler than tracking which frames still use
    // the old images.
    if (const VkResult idle = vkDeviceWaitIdle(device.device); idle != VK_SUCCESS)
    {
        failed("vkDeviceWaitIdle", idle); // trying again at every frame would never end
    }

    vkb::SwapchainBuilder builder(device.physical_device.physical_device, device.device, surface,
                                  graphicsQueueFamily, graphicsQueueFamily);
    builder.set_old_swapchain(swapchain)
        .set_desired_extent(drawableSize.width, drawableSize.height)
        // Chosen once by chooseSurfaceFormat: pipelines are created for it.
        .set_desired_format(surfaceFormat)
        .set_image_usage_flags(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)
        .set_desired_min_image_count(kDesiredSwapchainImages);
    if (vsync)
    {
        builder.set_desired_present_mode(VK_PRESENT_MODE_FIFO_KHR);
    }
    else
    {
        // Mailbox does not tear; immediate may. FIFO is the only mode every implementation has.
        builder.set_desired_present_mode(VK_PRESENT_MODE_MAILBOX_KHR)
            .add_fallback_present_mode(VK_PRESENT_MODE_IMMEDIATE_KHR)
            .add_fallback_present_mode(VK_PRESENT_MODE_FIFO_KHR);
    }
    vkb::Result<vkb::Swapchain> built = builder.build();

    // Creating a swapchain retires the old one even when creation fails, so the old one goes either way.
    destroySwapchainImages();
    if (swapchain.swapchain != VK_NULL_HANDLE)
    {
        vkb::destroy_swapchain(swapchain);
        swapchain = vkb::Swapchain{};
    }
    if (!built)
    {
        logError("Cannot create the swapchain: {} ({})", built.error().message(),
                 toString(built.vk_result()));
        return false;
    }
    swapchain = built.value();
    pendingPresentCount = 0; // they were of the old one

    vkb::Result<std::vector<VkImage>> images = swapchain.get_images();
    vkb::Result<std::vector<VkImageView>> views = swapchain.get_image_views();
    if (!images || !views)
    {
        logError("Cannot get the swapchain images: {}", (!images ? images.error() : views.error()).message());
        if (views)
        {
            swapchainViews = views.value(); // so that destroySwapchainImages releases them
        }
        return false;
    }
    swapchainImages = images.value();
    swapchainViews = views.value();
    if (swapchain.image_format != surfaceFormat.format)
    {
        logError("The swapchain has format {} instead of {}", toString(swapchain.image_format),
                 toString(surfaceFormat.format));
        return false;
    }

    // Each image is also a texture, so that CommandList draws into it like into any other target.
    for (usize i = 0; i < swapchainImages.size(); ++i)
    {
        TextureRecord record;
        record.image = swapchainImages[i];
        record.view = swapchainViews[i];
        record.format = surfaceFormat.format;
        record.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
        record.width = swapchain.extent.width;
        record.height = swapchain.extent.height;
        record.block = formatBlock(backbufferFormat);
        record.usage = TextureUsage::ColorAttachment;
        record.swapchainImage = true;
        swapchainTextures.push_back(textures.emplace(record));
        setDebugName(VK_OBJECT_TYPE_IMAGE, std::bit_cast<u64>(swapchainImages[i]),
                     std::format("Swapchain image {}", i));
    }

    renderFinished.reserve(swapchainImages.size());
    for (usize i = 0; i < swapchainImages.size(); ++i)
    {
        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VkSemaphore semaphore = VK_NULL_HANDLE;
        if (!succeeded(vkCreateSemaphore(device.device, &semaphoreInfo, nullptr, &semaphore),
                       "vkCreateSemaphore (render finished)"))
        {
            return false;
        }
        renderFinished.push_back(semaphore);
    }

    requestedExtent = drawableSize;
    swapchainOutdated = false;
    logDebug("Swapchain: {}x{}, {} images, {}, present mode {}", swapchain.extent.width,
             swapchain.extent.height, swapchainImages.size(), toString(swapchain.image_format),
             toString(swapchain.present_mode));
    return true;
}

void Device::Impl::destroySwapchainImages()
{
    // No frame uses them any more: the swapchain is rebuilt, or the device destroyed, after the GPU is idle.
    for (const TextureHandle texture : swapchainTextures)
    {
        textures.remove(texture);
    }
    swapchainTextures.clear();
    // The images belong to the swapchain; the views and the semaphores belong to the device.
    for (VkImageView view : swapchainViews)
    {
        vkDestroyImageView(device.device, view, nullptr);
    }
    for (VkSemaphore semaphore : renderFinished)
    {
        vkDestroySemaphore(device.device, semaphore, nullptr);
    }
    swapchainImages.clear();
    swapchainViews.clear();
    renderFinished.clear();
}

std::optional<Device> Device::create(const DeviceDesc& desc)
{
    KAY_PROFILE_ZONE("Create device");
    // The loader stays loaded until the process exits. vk-bootstrap keeps the first vkGetInstanceProcAddr it
    // is given for the rest of the process, so unloading the library (volkFinalize) would leave it a dangling
    // pointer.
    if (volkGetInstanceVersion() == 0)
    {
        const VkResult loaded = volkInitialize();
        if (loaded != VK_SUCCESS)
        {
            logError("Cannot load the Vulkan loader ({}): is a Vulkan driver installed?", toString(loaded));
            return std::nullopt;
        }
    }
    const u32 loaderVersion = volkGetInstanceVersion();
    if (!meetsRequiredVersion(loaderVersion))
    {
        logError("The Vulkan loader supports Vulkan {}.{}; KayEngine needs {}.{}",
                 apiVersionMajor(loaderVersion), apiVersionMinor(loaderVersion), kRequiredApiMajor,
                 kRequiredApiMinor);
        return std::nullopt;
    }

    auto impl = std::make_unique<Impl>();
    impl->vsync = desc.vsync;
    impl->lowLatency = desc.lowLatency;
    impl->anisotropy = desc.anisotropy; // clamped by createBindlessResources
    impl->gpuMarkersWanted = desc.gpuMarkers;
    impl->rayQueriesWanted = desc.rayQueries;
    impl->uploadBytesPerFrame = std::max<u64>(desc.uploadBytesPerFrame, 1);
    impl->frameRateLimit = validFrameRateLimit(desc.frameRateLimit);
    impl->frameIntervalNs = frameIntervalNanoseconds(impl->frameRateLimit);
    // Each step logs why it failed; ~Impl releases whatever the earlier steps created.
    if (!impl->readSimulatedBudget() || !impl->createInstance(desc))
    {
        return std::nullopt;
    }
    if (desc.window != nullptr && !impl->createSurface(*desc.window))
    {
        return std::nullopt;
    }
    if (!impl->createDevice())
    {
        return std::nullopt;
    }
    if (impl->surface != VK_NULL_HANDLE && !impl->chooseSurfaceFormat())
    {
        return std::nullopt;
    }
    if (!impl->createAllocator() || !impl->createBindlessResources() ||
        !impl->createPipelineCache(desc.pipelineCachePath))
    {
        return std::nullopt;
    }
    if (impl->surface != VK_NULL_HANDLE && (!impl->createFrameResources() || !impl->createMarkerResources()))
    {
        return std::nullopt;
    }

    logDebug("GPU markers: {}",
             impl->markerMethod == GpuMarkerMethod::BufferMarkers
                 ? "written into a buffer"
                 : (impl->markerMethod == GpuMarkerMethod::Checkpoints ? "kept by the driver as checkpoints"
                                                                       : "off"));
    const GpuInfo& gpu = impl->gpuInfo;
    constexpr f64 kBytesPerMiB = 1024.0 * 1024.0;
    logInfo("GPU: {} ({}, Vulkan {}.{}.{}, {}, {:.0f} MiB of video memory)", gpu.name, toString(gpu.type),
            gpu.apiVersionMajor, gpu.apiVersionMinor, gpu.apiVersionPatch, gpu.driver,
            static_cast<f64>(gpu.deviceLocalMemory) / kBytesPerMiB);
    logDebug("Uploads beside the frames: on the {} queue", toString(impl->uploadQueueKind));
    logInfo("Vulkan validation: {}", impl->validationEnabled ? "on, with synchronization validation" : "off");
    if (impl->simulatedBudget > 0)
    {
        logInfo("Video memory budget simulated with KAY_VRAM_BUDGET_MB: {:.0f} MiB",
                static_cast<f64>(impl->simulatedBudget) / kBytesPerMiB);
    }
    return Device(std::move(impl));
}

Device::Device(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

Device::~Device() = default;
Device::Device(Device&& other) noexcept = default;
Device& Device::operator=(Device&& other) noexcept = default;

const GpuInfo& Device::gpuInfo() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->gpuInfo;
}

bool Device::isValidationEnabled() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->validationEnabled;
}

u32 Device::validationMessageCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->debugMessages.validation.load(std::memory_order_relaxed);
}

u32 Device::loaderMessageCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->debugMessages.loader.load(std::memory_order_relaxed);
}

void Device::waitIdle()
{
    KAY_PROFILE_ZONE("Wait for idle GPU");
    KAY_ASSERT(m_impl != nullptr);
    m_impl->waitUntilIdle();
}

bool Device::beginFrame(platform::Extent2D drawableSize)
{
    KAY_PROFILE_ZONE("Begin frame");
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(impl.surface != VK_NULL_HANDLE, "beginFrame needs a device created with a window");
    KAY_ASSERT_MSG(!impl.frameInProgress, "beginFrame called again before endFrame");

    // The frame-rate limit, unless the application has waited for it already.
    waitForNextFrame();
    // The frame's CPU time runs from the end of the previous endFrame, or from here after a skipped frame
    // (FrameTimings::cpuMilliseconds); the waits are taken out of it. After a skipped frame the limit's wait
    // came before the start, so it is not taken out.
    if (!impl.cpuFrameStarted)
    {
        impl.cpuFrameStart = monotonicNanoseconds();
        impl.cpuFrameStarted = true;
        impl.cpuFrameFollowsFrame = false;
        impl.frameRateWaitNs = 0;
    }
    impl.cpuFrameWaitNs = std::exchange(impl.frameRateWaitNs, 0);
    // Whatever happens below, the next frame waits for the limit again.
    impl.frameRateWaitDone = false;
    // A skipped frame: the application usually pauses before trying again, and the pause is not work.
    const auto skipFrame = [&impl]
    {
        impl.cpuFrameStarted = false;
        // Loading goes on while the window is hidden.
        impl.continueUploads();
        return false;
    };

    // Nothing would be seen. The size is zero while the window is minimized on some systems, or before it is
    // first shown; elsewhere a minimized window keeps its size (X11). Wayland reports neither
    // (ARCHITECTURE.md §9): there, the timeout of the acquire below keeps the loop going.
    if (drawableSize.width == 0 || drawableSize.height == 0 || impl.window->isMinimized())
    {
        return skipFrame();
    }
    if (impl.swapchain.swapchain == VK_NULL_HANDLE || impl.swapchainOutdated ||
        drawableSize != impl.requestedExtent)
    {
        if (!impl.rebuildSwapchain(drawableSize))
        {
            return skipFrame();
        }
    }

    // The slot's command pool and semaphore are free again once its previous frame has finished on the GPU.
    Impl::FrameSlot& slot = impl.frames[impl.frameSlot];
    const u64 slotStart = monotonicNanoseconds();
    impl.waitForSlot(slot);
    impl.cpuFrameWaitNs += monotonicNanoseconds() - slotStart;
    // The GPU has finished the slot's previous frame: its timestamps are ready.
    impl.readFrameTimings(slot);
    // Objects released during earlier frames that the GPU has now finished with.
    impl.collectGarbage();
    // Data uploaded since the last frame must be on the GPU before this frame's commands run.
    flushUploads();

    const u64 acquireStart = monotonicNanoseconds();
    VkResult acquired = VK_SUCCESS;
    {
        KAY_PROFILE_ZONE("Acquire image");
        acquired = vkAcquireNextImageKHR(impl.device.device, impl.swapchain.swapchain, kAcquireTimeoutNs,
                                         slot.imageAcquired, VK_NULL_HANDLE, &impl.imageIndex);
    }
    impl.cpuFrameWaitNs += monotonicNanoseconds() - acquireStart;
    // With vsync the image comes free when the display changes frame: a good moment to see which one it
    // shows.
    impl.lookForPresents();
    switch (acquired)
    {
        case VK_SUCCESS:
            break;
        case VK_SUBOPTIMAL_KHR:
            // The image is acquired and can still be presented; the swapchain is rebuilt for the next frame.
            impl.swapchainOutdated = true;
            break;
        case VK_ERROR_OUT_OF_DATE_KHR:
            // No image was acquired, so the semaphore stays unsignalled and nothing needs undoing.
            impl.swapchainOutdated = true;
            return skipFrame();
        case VK_TIMEOUT:
        case VK_NOT_READY:
            // The window system is holding every image, typically because the window is hidden.
            logTrace("No swapchain image available yet ({})", toString(acquired));
            return skipFrame();
        default:
            impl.failed("vkAcquireNextImageKHR", acquired);
    }

    if (const VkResult reset = vkResetCommandPool(impl.device.device, slot.commandPool, 0);
        reset != VK_SUCCESS)
    {
        impl.failed("vkResetCommandPool", reset);
    }
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (const VkResult begun = vkBeginCommandBuffer(slot.commandBuffer, &beginInfo); begun != VK_SUCCESS)
    {
        impl.failed("vkBeginCommandBuffer", begun);
    }
    slot.renderingParts.used = 0;
    slot.renderingParts.complete.clear();
    slot.timerCount = 0;
    slot.openTimerCount = 0;
    slot.markerCount = 0;
    slot.markerOpen = false;
    // What the uploads have finished copying belongs to this frame, and the next copies start beside it.
    impl.frameUploadWait = impl.finishUploads(slot.commandBuffer, impl.completedUploadValue());
    impl.startUploads(impl.uploadBytesPerFrame);
    impl.gpuProfiler.beginFrame(slot.commandBuffer);
    if (impl.gpuTimers)
    {
        // Queries must be reset before they are written again. The reset is ordered before the timestamps
        // of the same queries recorded after it, with no barrier.
        vkCmdResetQueryPool(slot.commandBuffer, slot.timestampPool, 0, kTimestampQueryCount);
        vkCmdWriteTimestamp2(slot.commandBuffer, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.timestampPool,
                             kFrameBeginQuery);
    }

    // The previous contents of the image are not needed, hence UNDEFINED. The submit waits for imageAcquired
    // at every stage (see endFrame), so this source stage chains the transition after the acquire.
    transitionColorImage(slot.commandBuffer, impl.swapchainImages[impl.imageIndex], VK_IMAGE_LAYOUT_UNDEFINED,
                         VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                         VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_NONE,
                         VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    impl.textures.get(impl.swapchainTextures[impl.imageIndex])->layout =
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    impl.recording = CommandRecording{};
    impl.recording.commands = slot.commandBuffer;
    impl.frameInProgress = true;
    return true;
}

TextureHandle Device::backbuffer() const
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(m_impl->frameInProgress, "backbuffer is available between beginFrame and endFrame");
    return m_impl->swapchainTextures[m_impl->imageIndex];
}

Format Device::backbufferFormat() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->backbufferFormat;
}

void Device::clearBackbuffer(f32 red, f32 green, f32 blue)
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(m_impl->frameInProgress, "clearBackbuffer must be called between beginFrame and endFrame");
    // An empty rendering: the load operation alone does the clear.
    RenderingDesc rendering;
    rendering.colorTargets[0] = ColorTarget{backbuffer(), LoadOp::Clear, {red, green, blue, 1.0f}, {}};
    CommandList commands = commandList();
    commands.beginRendering(rendering);
    commands.endRendering();
}

void Device::endFrame()
{
    KAY_PROFILE_ZONE("End frame");
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(impl.frameInProgress, "endFrame called without a successful beginFrame");
    KAY_ASSERT_MSG(!impl.recording.insideRendering, "endFrame called inside a rendering: call endRendering");
    Impl::FrameSlot& slot = impl.frames[impl.frameSlot];
    KAY_ASSERT_MSG(slot.openTimerCount == 0, "endFrame with a GPU timer still open: call endTimer");
    KAY_ASSERT_MSG(!slot.markerOpen, "endFrame with a GPU marker still open: call endMarker");
    KAY_ASSERT_MSG(impl.recording.openDebugLabels == 0,
                   "endFrame with a debug label still open: call endDebugLabel");
    TextureRecord& backbufferRecord = *impl.textures.get(impl.swapchainTextures[impl.imageIndex]);
    // The backbuffer's only usage is ColorAttachment, so no barrier can have moved it anywhere else.
    KAY_ASSERT(backbufferRecord.layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    // Data uploaded while recording the frame must be on the GPU before the frame's commands run: the upload
    // is submitted first.
    flushUploads();

    // The last of the frame's command buffers: slot.commandBuffer, or the one after the last rendering that
    // was recorded in parts.
    const VkCommandBuffer commands = impl.recording.commands;
    // Hand the image to the presentation engine. No later command uses it: the submit's semaphore signal,
    // which covers all commands, orders the transition before the present.
    transitionColorImage(commands, impl.swapchainImages[impl.imageIndex],
                         VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                         VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE);
    backbufferRecord.layout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    if (impl.gpuTimers)
    {
        vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.timestampPool,
                             kFrameEndQuery);
    }
    impl.recording = CommandRecording{};
    impl.completeCommands(slot.renderingParts, commands);

    const u64 frameValue = impl.submittedFrames + 1;
    std::array<VkSemaphoreSubmitInfo, 2> waitInfos{};
    waitInfos[0].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    waitInfos[0].semaphore = slot.imageAcquired;
    // Every command of the frame waits for the image, not only the color output that writes it: the frame's
    // first timestamp then comes after the wait, which never counts as GPU time (ARCHITECTURE.md §8).
    waitInfos[0].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    // The uploads that the frame has acquired. The GPU finished them before beginFrame looked, so nothing
    // waits: the semaphore is what makes the change of owner right for Vulkan.
    const u64 uploadWait = std::exchange(impl.frameUploadWait, 0);
    waitInfos[1].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    waitInfos[1].semaphore = impl.uploadTimeline;
    waitInfos[1].value = uploadWait;
    waitInfos[1].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    std::array<VkSemaphoreSubmitInfo, 2> signalInfos{};
    signalInfos[0].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signalInfos[0].semaphore = impl.renderFinished[impl.imageIndex];
    signalInfos[0].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    signalInfos[1].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signalInfos[1].semaphore = impl.frameTimeline;
    signalInfos[1].value = frameValue;
    signalInfos[1].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.waitSemaphoreInfoCount = uploadWait > 0 ? 2 : 1;
    submit.pWaitSemaphoreInfos = waitInfos.data();
    // In one submission, as Vulkan asks of a rendering that goes on from a command buffer to the next.
    submit.commandBufferInfoCount = static_cast<u32>(slot.renderingParts.complete.size());
    submit.pCommandBufferInfos = slot.renderingParts.complete.data();
    submit.signalSemaphoreInfoCount = static_cast<u32>(signalInfos.size());
    submit.pSignalSemaphoreInfos = signalInfos.data();
    {
        KAY_PROFILE_ZONE("Submit");
        if (const VkResult submitted = vkQueueSubmit2(impl.graphicsQueue, 1, &submit, VK_NULL_HANDLE);
            submitted != VK_SUCCESS)
        {
            impl.failed("vkQueueSubmit2", submitted);
        }
    }
    impl.submittedFrames = frameValue;
    slot.completionValue = frameValue;
    // The submission ends the frame's CPU time; the present below is left out.
    const u64 cpuElapsed = monotonicNanoseconds() - impl.cpuFrameStart;
    slot.cpuMilliseconds = static_cast<f64>(cpuElapsed - std::min(cpuElapsed, impl.cpuFrameWaitNs)) / 1e6;
    slot.timingsPending = true;

    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &impl.renderFinished[impl.imageIndex];
    present.swapchainCount = 1;
    present.pSwapchains = &impl.swapchain.swapchain;
    present.pImageIndices = &impl.imageIndex;
    VkPresentIdKHR presentId{};
    if (impl.presentWait)
    {
        ++impl.lastPresentId;
        presentId.sType = VK_STRUCTURE_TYPE_PRESENT_ID_KHR;
        presentId.swapchainCount = 1;
        presentId.pPresentIds = &impl.lastPresentId;
        present.pNext = &presentId;
    }
    VkResult presented = VK_SUCCESS;
    {
        KAY_PROFILE_ZONE("Present");
        presented = vkQueuePresentKHR(impl.graphicsQueue, &present);
    }
    if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR)
    {
        // The present still waits on its semaphore, so the frame is complete; the next one gets a new
        // swapchain.
        impl.swapchainOutdated = true;
    }
    else if (presented != VK_SUCCESS)
    {
        impl.failed("vkQueuePresentKHR", presented);
    }
    // After VK_ERROR_OUT_OF_DATE_KHR nothing was queued for the display: there is nothing to wait for.
    if (impl.presentWait && presented != VK_ERROR_OUT_OF_DATE_KHR)
    {
        impl.addPresent();
    }

    impl.frameSlot = (impl.frameSlot + 1) % kFramesInFlight;
    impl.frameInProgress = false;
    // The frame ends here, and the next one's CPU time starts.
    const u64 frameEnd = monotonicNanoseconds();
    slot.intervalAvailable = impl.cpuFrameFollowsFrame;
    slot.intervalMilliseconds =
        slot.intervalAvailable ? static_cast<f64>(frameEnd - impl.cpuFrameStart) / 1e6 : 0.0;
    impl.cpuFrameStart = frameEnd;
    impl.cpuFrameStarted = true;
    impl.cpuFrameFollowsFrame = true;
}

platform::Extent2D Device::backbufferSize() const
{
    KAY_ASSERT(m_impl != nullptr);
    return platform::Extent2D{m_impl->swapchain.extent.width, m_impl->swapchain.extent.height};
}

void Device::Impl::readFrameTimings(FrameSlot& slot)
{
    if (!slot.timingsPending)
    {
        return;
    }
    slot.timingsPending = false;
    frameTimings.frameNumber = slot.completionValue;
    frameTimings.cpuMilliseconds = slot.cpuMilliseconds;
    frameTimings.intervalAvailable = slot.intervalAvailable;
    frameTimings.intervalMilliseconds = slot.intervalMilliseconds;
    frameTimings.latencyAvailable = std::exchange(latencyAvailable, false);
    frameTimings.latencyMilliseconds = latencyMilliseconds;
    frameTimings.gpuTimesAvailable = false;
    frameTimings.gpuMilliseconds = 0.0;
    if (!gpuTimers)
    {
        frameTimings.timers.clear();
        return;
    }

    // Only the queries the frame wrote: the others were reset and never written, hence not available.
    const u32 queryCount = timerBeginQuery(slot.timerCount);
    std::array<u64, kTimestampQueryCount> ticks{};
    const VkResult read =
        vkGetQueryPoolResults(device.device, slot.timestampPool, 0, queryCount, queryCount * sizeof(u64),
                              ticks.data(), sizeof(u64), VK_QUERY_RESULT_64_BIT);
    if (read != VK_SUCCESS)
    {
        // The GPU has finished the frame, so every query it wrote is available: this is not expected.
        logWarn("Cannot read the GPU times of frame {}: {}", frameTimings.frameNumber, toString(read));
        frameTimings.timers.clear();
        return;
    }
    // Ticks wrap around past the valid bits; the masked difference is right across one wrap.
    const auto milliseconds = [this, &ticks](u32 beginQuery)
    {
        const u64 elapsed = (ticks[beginQuery + 1] - ticks[beginQuery]) & timestampMask;
        return static_cast<f64>(elapsed) * timestampPeriodNs / 1e6;
    };
    frameTimings.gpuTimesAvailable = true;
    frameTimings.gpuMilliseconds = milliseconds(kFrameBeginQuery);
    // Resized rather than cleared, so that the names keep their storage from frame to frame.
    frameTimings.timers.resize(slot.timerCount);
    for (u32 i = 0; i < slot.timerCount; ++i)
    {
        GpuTimerResult& timer = frameTimings.timers[i];
        timer.name = slot.timers[i].name;
        timer.milliseconds = milliseconds(timerBeginQuery(i));
        timer.depth = slot.timers[i].depth;
    }
}

void Device::setVsync(bool enabled)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    if (enabled == impl.vsync)
    {
        return;
    }
    impl.vsync = enabled;
    // The present mode is fixed when the swapchain is created: the next beginFrame builds a new one.
    impl.swapchainOutdated = true;
    logDebug("Vsync {}: the swapchain is rebuilt at the next frame", enabled ? "on" : "off");
}

bool Device::isVsyncEnabled() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->vsync;
}

std::optional<PresentMode> Device::presentMode() const
{
    KAY_ASSERT(m_impl != nullptr);
    if (m_impl->swapchain.swapchain == VK_NULL_HANDLE)
    {
        return std::nullopt;
    }
    switch (m_impl->swapchain.present_mode)
    {
        case VK_PRESENT_MODE_FIFO_KHR:
            return PresentMode::Fifo;
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR:
            return PresentMode::FifoRelaxed;
        case VK_PRESENT_MODE_MAILBOX_KHR:
            return PresentMode::Mailbox;
        case VK_PRESENT_MODE_IMMEDIATE_KHR:
            return PresentMode::Immediate;
        default:
            // rebuildSwapchain asks only for the modes above, and vk-bootstrap falls back to FIFO.
            KAY_UNREACHABLE();
    }
    return std::nullopt;
}

void Device::setFrameRateLimit(f64 framesPerSecond)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const f64 limit = validFrameRateLimit(framesPerSecond);
    const u64 interval = frameIntervalNanoseconds(limit);
    if (interval == impl.frameIntervalNs)
    {
        return;
    }
    impl.frameRateLimit = limit;
    impl.frameIntervalNs = interval;
    if (limit > 0.0)
    {
        logDebug("Frame-rate limit: {:.2f} frames per second", limit);
    }
    else
    {
        logDebug("Frame-rate limit: off");
    }
}

f64 Device::frameRateLimit() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->frameRateLimit;
}

void Device::waitForNextFrame()
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(!impl.frameInProgress, "waitForNextFrame called between beginFrame and endFrame");
    if (std::exchange(impl.frameRateWaitDone, true))
    {
        return;
    }
    const u64 waitStart = monotonicNanoseconds();
    if (impl.lowLatency)
    {
        // beginFrame would wait for the GPU anyway, but with the input already read.
        impl.waitForSlot(impl.frames[impl.frameSlot]);
    }
    impl.waitForScreen();
    impl.waitForFrameRateLimit();
    impl.inputNs = monotonicNanoseconds();
    impl.frameRateWaitNs += impl.inputNs - waitStart;
}

void Device::Impl::waitForSlot(const FrameSlot& slot) const
{
    if (slot.completionValue == 0)
    {
        return;
    }
    VkSemaphoreWaitInfo waitInfo{};
    waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    waitInfo.semaphoreCount = 1;
    waitInfo.pSemaphores = &frameTimeline;
    waitInfo.pValues = &slot.completionValue;
    KAY_PROFILE_ZONE("Wait for GPU");
    const VkResult waited = vkWaitSemaphores(device.device, &waitInfo, std::numeric_limits<u64>::max());
    if (waited != VK_SUCCESS)
    {
        failed(std::format("Waiting for frame {}", slot.completionValue), waited);
    }
}

void Device::Impl::waitForFrameRateLimit()
{
    if (frameIntervalNs == 0)
    {
        return;
    }
    const u64 target = limitedFrameStartNs + frameIntervalNs;
    u64 now = monotonicNanoseconds();
    if (now < target)
    {
        KAY_PROFILE_ZONE("Frame-rate limit");
        // The sleep ends late by a fraction of a millisecond on Linux: precise enough for a frame rate.
        std::this_thread::sleep_for(
            std::chrono::nanoseconds(static_cast<std::chrono::nanoseconds::rep>(target - now)));
        now = monotonicNanoseconds();
    }
    // The frame counts as begun at the target, so the sleep's lateness does not shift the rhythm. A frame
    // late by a whole interval or more starts the count again from now, instead of catching up with a burst
    // of frames.
    limitedFrameStartNs = now >= target + frameIntervalNs ? now : target;
}

const FrameTimings& Device::frameTimings() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->frameTimings;
}

bool Device::gpuTimersSupported() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->gpuTimers;
}

} // namespace kay::rhi

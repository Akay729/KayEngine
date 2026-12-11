// SPDX-License-Identifier: MIT
#include "kay/rhi/Device.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "VulkanCommon.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Types.h"

namespace kay::rhi
{
namespace
{

// Vulkan 1.3 is the minimum (ARCHITECTURE.md §2): dynamic rendering, synchronization2 and maintenance4 are
// core.
constexpr u32 kRequiredApiMajor = 1;
constexpr u32 kRequiredApiMinor = 3;

constexpr const char* kValidationLayerName = "VK_LAYER_KHRONOS_validation";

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
// both graphics and compute.
[[nodiscard]] std::optional<u32> findGraphicsQueueFamily(const vkb::PhysicalDevice& gpu)
{
    const std::vector<VkQueueFamilyProperties> families = gpu.get_queue_families();
    for (usize index = 0; index < families.size(); ++index)
    {
        constexpr VkQueueFlags kRequired = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        if ((families[index].queueFlags & kRequired) == kRequired && families[index].queueCount > 0)
        {
            return static_cast<u32>(index);
        }
    }
    return std::nullopt;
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

// Receives the validation layer's and the loader's messages, on whatever thread made the Vulkan call.
// Warnings and errors are counted too, because a milestone is done only when there are none.
VKAPI_ATTR VkBool32 VKAPI_CALL onDebugMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                              VkDebugUtilsMessageTypeFlagsEXT /*types*/,
                                              const VkDebugUtilsMessengerCallbackDataEXT* data,
                                              void* userData)
{
    const std::string_view message = (data != nullptr && data->pMessage != nullptr)
                                         ? std::string_view(data->pMessage)
                                         : std::string_view();
    auto* const counter = static_cast<std::atomic<u32>*>(userData);

    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
    {
        logError("Vulkan: {}", message);
        counter->fetch_add(1, std::memory_order_relaxed);
    }
    else if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
    {
        logWarn("Vulkan: {}", message);
        counter->fetch_add(1, std::memory_order_relaxed);
    }
    else
    {
        logDebug("Vulkan: {}", message);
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

struct Device::Impl
{
    Impl() = default;
    ~Impl();
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;

    [[nodiscard]] bool createInstance(const DeviceDesc& desc);
    [[nodiscard]] bool createDevice();

    vkb::Instance instance;
    vkb::Device device;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    u32 graphicsQueueFamily = 0;
    GpuInfo gpuInfo;
    bool validationEnabled = false;
    // Incremented by onDebugMessage, which may run on any thread. Its address is the messenger's user data,
    // so Impl never moves (Device holds it through a pointer).
    std::atomic<u32> validationMessages{0};
};

Device::Impl::~Impl()
{
    if (device.device != VK_NULL_HANDLE)
    {
        // Nothing may still be running on the GPU when the objects it uses are destroyed.
        const VkResult result = vkDeviceWaitIdle(device.device);
        if (result != VK_SUCCESS)
        {
            logError("vkDeviceWaitIdle failed during shutdown: {}", toString(result));
        }
        vkb::destroy_device(device);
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
        // extensions, and the window will provide the exact list instead.
        .set_headless(true);

    if (desc.enableValidation)
    {
        if (system->validation_layers_available && system->debug_utils_available)
        {
            validationEnabled = true;
            builder.enable_validation_layers(true)
                .set_debug_callback(&onDebugMessage)
                .set_debug_callback_user_data_pointer(&validationMessages)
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
        else
        {
            logWarn("The Vulkan validation layer is not installed: running without validation "
                    "(on Fedora: sudo dnf install vulkan-validation-layers)");
        }
    }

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

bool Device::Impl::createDevice()
{
    // Every feature the engine relies on (ARCHITECTURE.md §4) is required up front: a GPU without one of them
    // is rejected here, not halfway through a frame.
    VkPhysicalDeviceFeatures features10{};
    features10.multiDrawIndirect = VK_TRUE;
    features10.samplerAnisotropy = VK_TRUE;
    features10.textureCompressionBC = VK_TRUE;
    features10.shaderInt64 = VK_TRUE;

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
    features12.runtimeDescriptorArray = VK_TRUE;
    features12.scalarBlockLayout = VK_TRUE;
    features12.timelineSemaphore = VK_TRUE;
    features12.bufferDeviceAddress = VK_TRUE;

    VkPhysicalDeviceVulkan13Features features13{};
    features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    features13.synchronization2 = VK_TRUE;
    features13.dynamicRendering = VK_TRUE;
    features13.maintenance4 = VK_TRUE;

    vkb::PhysicalDeviceSelector selector(instance);
    selector.set_minimum_version(kRequiredApiMajor, kRequiredApiMinor)
        .set_required_features(features10)
        .set_required_features_11(features11)
        .set_required_features_12(features12)
        .set_required_features_13(features13);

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

    const vkb::PhysicalDevice* chosen = nullptr;
    u32 chosenFamily = 0;
    for (const vkb::PhysicalDevice& candidate : candidates.value())
    {
        const std::optional<u32> family = findGraphicsQueueFamily(candidate);
        if (!family)
        {
            logDebug("GPU {} skipped: no queue family with graphics and compute", candidate.name);
            continue;
        }
        logDebug("GPU candidate: {} ({})", candidate.name,
                 toString(toGpuType(candidate.properties.deviceType)));
        if (chosen == nullptr || isPreferredGpu(candidate, *chosen))
        {
            chosen = &candidate;
            chosenFamily = *family;
        }
    }
    if (chosen == nullptr)
    {
        logError("No GPU has a queue family with graphics and compute");
        return false;
    }

    // One queue, from the chosen family. vk-bootstrap would otherwise create a queue in every family.
    vkb::DeviceBuilder builder(*chosen);
    builder.custom_queue_setup(std::vector<vkb::CustomQueueDescription>{
        vkb::CustomQueueDescription(chosenFamily, std::vector<float>{1.0f})});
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
    gpuInfo = describeGpu(*chosen);
    return true;
}

std::optional<Device> Device::create(const DeviceDesc& desc)
{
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
    if (!impl->createInstance(desc) || !impl->createDevice())
    {
        return std::nullopt; // the failing step has logged why; ~Impl releases what was created
    }

    const GpuInfo& gpu = impl->gpuInfo;
    constexpr f64 kBytesPerMiB = 1024.0 * 1024.0;
    logInfo("GPU: {} ({}, Vulkan {}.{}.{}, {}, {:.0f} MiB of video memory)", gpu.name, toString(gpu.type),
            gpu.apiVersionMajor, gpu.apiVersionMinor, gpu.apiVersionPatch, gpu.driver,
            static_cast<f64>(gpu.deviceLocalMemory) / kBytesPerMiB);
    logInfo("Vulkan validation: {}", impl->validationEnabled ? "on, with synchronization validation" : "off");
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
    return m_impl->validationMessages.load(std::memory_order_relaxed);
}

void Device::waitIdle()
{
    KAY_ASSERT(m_impl != nullptr);
    const VkResult result = vkDeviceWaitIdle(m_impl->device.device);
    if (result != VK_SUCCESS)
    {
        logError("vkDeviceWaitIdle failed: {}", toString(result));
    }
}

} // namespace kay::rhi

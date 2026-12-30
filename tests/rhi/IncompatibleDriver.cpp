// SPDX-License-Identifier: MIT

// A Vulkan driver (ICD) whose vkCreateInstance always fails with VK_ERROR_INCOMPATIBLE_DRIVER, like Mesa's
// Dozen on a machine without Direct3D 12: the loader skips it with a warning. The test entry
// kay-tests-incompatible-driver adds it to the real drivers through VK_ADD_DRIVER_FILES.

#include <cstring>

#include <vulkan/vulkan.h>

#if defined(_WIN32)
#    define KAY_ICD_EXPORT extern "C" __declspec(dllexport)
#else
#    define KAY_ICD_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace
{

VKAPI_ATTR VkResult VKAPI_CALL enumerateInstanceExtensionProperties(const char* /*layerName*/,
                                                                    uint32_t* count,
                                                                    VkExtensionProperties* /*properties*/)
{
    *count = 0;
    return VK_SUCCESS;
}

// Without it the loader warns that the manifest's 1.4 is treated as 1.0.
VKAPI_ATTR VkResult VKAPI_CALL enumerateInstanceVersion(uint32_t* version)
{
    *version = VK_API_VERSION_1_4;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL createInstance(const VkInstanceCreateInfo* /*info*/,
                                              const VkAllocationCallbacks* /*allocator*/,
                                              VkInstance* /*instance*/)
{
    return VK_ERROR_INCOMPATIBLE_DRIVER;
}

} // namespace

KAY_ICD_EXPORT VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t* version)
{
    constexpr uint32_t kInterfaceVersion = 5;
    if (*version > kInterfaceVersion)
    {
        *version = kInterfaceVersion;
    }
    return VK_SUCCESS;
}

KAY_ICD_EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance /*instance*/,
                                                                                  const char* name)
{
    if (std::strcmp(name, "vkEnumerateInstanceExtensionProperties") == 0)
    {
        return reinterpret_cast<PFN_vkVoidFunction>(&enumerateInstanceExtensionProperties);
    }
    if (std::strcmp(name, "vkEnumerateInstanceVersion") == 0)
    {
        return reinterpret_cast<PFN_vkVoidFunction>(&enumerateInstanceVersion);
    }
    if (std::strcmp(name, "vkCreateInstance") == 0)
    {
        return reinterpret_cast<PFN_vkVoidFunction>(&createInstance);
    }
    return nullptr;
}

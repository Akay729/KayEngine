// SPDX-License-Identifier: MIT
// Textures, the bindless descriptor set, the fixed samplers and the engine's pipeline layout. See
// DeviceImpl.h for the state.
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::rhi
{
namespace
{

// The blocks that `pixels` pixels take, along one side of an image.
[[nodiscard]] u32 blockCount(u32 pixels, const FormatBlock& block)
{
    return block.size == 0 ? 0 : pixels / block.size + (pixels % block.size != 0 ? 1 : 0);
}

} // namespace

FormatBlock formatBlock(Format format)
{
    switch (format)
    {
        case Format::Undefined:
            return {};
        case Format::R8Unorm:
            return {1, 1};
        case Format::Rg8Unorm:
            return {1, 2};
        case Format::R16Float:
            return {1, 2};
        case Format::Rgba8Unorm:
        case Format::Rgba8Srgb:
        case Format::Bgra8Srgb:
        case Format::Rg11b10Float:
        case Format::Rg16Snorm:
        case Format::Rg16Float:
        case Format::R32Float:
        case Format::R32Uint:
        case Format::D32Float:
            return {1, 4};
        case Format::Rgba16Float:
            return {1, 8};
        case Format::Bc4Unorm:
            return {4, 8};
        case Format::Bc5Unorm:
        case Format::Bc6hUfloat:
        case Format::Bc7Unorm:
        case Format::Bc7Srgb:
            return {4, 16};
    }
    return {};
}

u32 formatBytesPerPixel(Format format)
{
    const FormatBlock block = formatBlock(format);
    return block.size == 1 ? block.bytes : 0;
}

u64 formatImageBytes(Format format, u32 width, u32 height)
{
    const FormatBlock block = formatBlock(format);
    return u64{blockCount(width, block)} * blockCount(height, block) * block.bytes;
}

bool isDepthFormat(Format format)
{
    return format == Format::D32Float;
}

VkFormat toVkFormat(Format format)
{
    switch (format)
    {
        case Format::Undefined:
            return VK_FORMAT_UNDEFINED;
        case Format::R8Unorm:
            return VK_FORMAT_R8_UNORM;
        case Format::Rg8Unorm:
            return VK_FORMAT_R8G8_UNORM;
        case Format::Rgba8Unorm:
            return VK_FORMAT_R8G8B8A8_UNORM;
        case Format::Rgba8Srgb:
            return VK_FORMAT_R8G8B8A8_SRGB;
        case Format::Bgra8Srgb:
            return VK_FORMAT_B8G8R8A8_SRGB;
        case Format::Rgba16Float:
            return VK_FORMAT_R16G16B16A16_SFLOAT;
        case Format::Rg11b10Float:
            return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
        case Format::Rg16Snorm:
            return VK_FORMAT_R16G16_SNORM;
        case Format::Rg16Float:
            return VK_FORMAT_R16G16_SFLOAT;
        case Format::R16Float:
            return VK_FORMAT_R16_SFLOAT;
        case Format::R32Float:
            return VK_FORMAT_R32_SFLOAT;
        case Format::R32Uint:
            return VK_FORMAT_R32_UINT;
        case Format::D32Float:
            return VK_FORMAT_D32_SFLOAT;
        case Format::Bc4Unorm:
            return VK_FORMAT_BC4_UNORM_BLOCK;
        case Format::Bc5Unorm:
            return VK_FORMAT_BC5_UNORM_BLOCK;
        case Format::Bc6hUfloat:
            return VK_FORMAT_BC6H_UFLOAT_BLOCK;
        case Format::Bc7Unorm:
            return VK_FORMAT_BC7_UNORM_BLOCK;
        case Format::Bc7Srgb:
            return VK_FORMAT_BC7_SRGB_BLOCK;
    }
    return VK_FORMAT_UNDEFINED;
}

namespace
{

[[nodiscard]] MemoryCategory textureCategory(TextureUsage usage)
{
    const bool written = hasUsage(usage, TextureUsage::ColorAttachment) ||
                         hasUsage(usage, TextureUsage::DepthAttachment) ||
                         hasUsage(usage, TextureUsage::Storage);
    return written ? MemoryCategory::Targets : MemoryCategory::Textures;
}

[[nodiscard]] VkImageUsageFlags imageUsage(TextureUsage usage, u32 samples)
{
    VkImageUsageFlags flags = 0;
    if (hasUsage(usage, TextureUsage::Sampled))
    {
        flags |= VK_IMAGE_USAGE_SAMPLED_BIT;
        // uploadTexture copies into sampled textures of one sample.
        if (samples == 1)
        {
            flags |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        }
    }
    if (hasUsage(usage, TextureUsage::ColorAttachment))
    {
        flags |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    }
    if (hasUsage(usage, TextureUsage::DepthAttachment))
    {
        flags |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    }
    if (hasUsage(usage, TextureUsage::Storage))
    {
        flags |= VK_IMAGE_USAGE_STORAGE_BIT;
    }
    if (hasUsage(usage, TextureUsage::CopySource))
    {
        flags |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }
    return flags;
}

// The sample counts a texture of `format` with these usages can have on this GPU, as Vulkan's mask: the
// device's limits for each usage and those of the format.
[[nodiscard]] VkSampleCountFlags sampleCounts(VkPhysicalDevice gpu, const VkPhysicalDeviceLimits& limits,
                                              Format format, TextureUsage usage)
{
    const bool depth = isDepthFormat(format);
    VkSampleCountFlags counts =
        VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_2_BIT | VK_SAMPLE_COUNT_4_BIT | VK_SAMPLE_COUNT_8_BIT;
    if (hasUsage(usage, TextureUsage::ColorAttachment))
    {
        counts &= limits.framebufferColorSampleCounts;
    }
    if (hasUsage(usage, TextureUsage::DepthAttachment))
    {
        counts &= limits.framebufferDepthSampleCounts;
    }
    if (hasUsage(usage, TextureUsage::Sampled))
    {
        counts &= depth ? limits.sampledImageDepthSampleCounts : limits.sampledImageColorSampleCounts;
    }
    VkImageFormatProperties properties{};
    if (vkGetPhysicalDeviceImageFormatProperties(gpu, toVkFormat(format), VK_IMAGE_TYPE_2D,
                                                 VK_IMAGE_TILING_OPTIMAL, imageUsage(usage, 2), 0,
                                                 &properties) != VK_SUCCESS)
    {
        return VK_SAMPLE_COUNT_1_BIT; // not even as a multisampled image: one sample is up to the caller
    }
    return (counts & properties.sampleCounts) | VK_SAMPLE_COUNT_1_BIT;
}

// What the format must support, with optimal tiling, for these usages.
[[nodiscard]] VkFormatFeatureFlags formatFeatures(TextureUsage usage)
{
    VkFormatFeatureFlags features = 0;
    if (hasUsage(usage, TextureUsage::Sampled))
    {
        features |= VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    }
    if (hasUsage(usage, TextureUsage::ColorAttachment))
    {
        features |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
    }
    if (hasUsage(usage, TextureUsage::DepthAttachment))
    {
        features |= VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
    }
    if (hasUsage(usage, TextureUsage::Storage))
    {
        features |= VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;
    }
    if (hasUsage(usage, TextureUsage::CopySource))
    {
        features |= VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
    }
    return features;
}

// Logs why `desc` cannot become a texture on this GPU, or returns true.
[[nodiscard]] bool checkTextureDesc(const TextureDesc& desc, VkPhysicalDevice gpu,
                                    const VkPhysicalDeviceLimits& limits)
{
    const std::string_view name = desc.debugName;
    if (desc.width == 0 || desc.height == 0)
    {
        logError("Cannot create texture '{}': width and height must be greater than zero", name);
        return false;
    }
    if (desc.width > limits.maxImageDimension2D || desc.height > limits.maxImageDimension2D)
    {
        logError("Cannot create texture '{}': {}x{} is larger than this GPU's limit of {}", name, desc.width,
                 desc.height, limits.maxImageDimension2D);
        return false;
    }
    const auto fullChain = static_cast<u32>(std::bit_width(std::max(desc.width, desc.height)));
    if (desc.mipLevels == 0 || desc.mipLevels > fullChain)
    {
        logError("Cannot create texture '{}': {} mip levels, a {}x{} texture has 1 to {}", name,
                 desc.mipLevels, desc.width, desc.height, fullChain);
        return false;
    }
    if (desc.format == Format::Undefined || desc.usage == TextureUsage::None)
    {
        logError("Cannot create texture '{}': it needs a format and at least one usage", name);
        return false;
    }
    const bool depth = isDepthFormat(desc.format);
    if (depth &&
        (hasUsage(desc.usage, TextureUsage::ColorAttachment) || hasUsage(desc.usage, TextureUsage::Storage)))
    {
        logError(
            "Cannot create texture '{}': a depth format can only be sampled, copied and drawn into as depth",
            name);
        return false;
    }
    if (!depth && hasUsage(desc.usage, TextureUsage::DepthAttachment))
    {
        logError("Cannot create texture '{}': only a depth format can be a depth attachment", name);
        return false;
    }
    // A target or a storage descriptor sees exactly one mip level, and each texture has one view, over all
    // its levels; views of single levels come when a pass needs them.
    const bool written = hasUsage(desc.usage, TextureUsage::ColorAttachment) ||
                         hasUsage(desc.usage, TextureUsage::DepthAttachment) ||
                         hasUsage(desc.usage, TextureUsage::Storage);
    if (written && desc.mipLevels != 1)
    {
        logError("Cannot create texture '{}': render targets and storage textures have one mip level", name);
        return false;
    }
    const VkFormat format = toVkFormat(desc.format);
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(gpu, format, &properties);
    const VkFormatFeatureFlags needed = formatFeatures(desc.usage);
    if ((properties.optimalTilingFeatures & needed) != needed)
    {
        logError("Cannot create texture '{}': this GPU does not support {} with the requested usages", name,
                 toString(format));
        return false;
    }
    if (desc.samples != 1 && desc.samples != 2 && desc.samples != 4 && desc.samples != 8)
    {
        logError("Cannot create texture '{}': {} samples, it can have 1, 2, 4 or 8", name, desc.samples);
        return false;
    }
    if (desc.cube && (desc.width != desc.height || desc.usage != TextureUsage::Sampled || desc.samples != 1))
    {
        logError("Cannot create texture '{}': the faces of a cubemap are square, and only Sampled", name);
        return false;
    }
    if (desc.samples > 1)
    {
        if (!hasUsage(desc.usage, TextureUsage::ColorAttachment) &&
            !hasUsage(desc.usage, TextureUsage::DepthAttachment))
        {
            logError("Cannot create texture '{}': a multisampled texture must be drawn into", name);
            return false;
        }
        if (hasUsage(desc.usage, TextureUsage::Storage) || hasUsage(desc.usage, TextureUsage::CopySource))
        {
            logError(
                "Cannot create texture '{}': a multisampled texture is neither a storage texture nor read "
                "back",
                name);
            return false;
        }
        if ((sampleCounts(gpu, limits, desc.format, desc.usage) & desc.samples) == 0)
        {
            logError(
                "Cannot create texture '{}': this GPU does not support {} with {} samples and the requested "
                "usages",
                name, toString(format), desc.samples);
            return false;
        }
    }
    return true;
}

// The fixed samplers, in the order of the kSampler* indices of Bindless.h.
struct SamplerSettings
{
    VkFilter filter = VK_FILTER_LINEAR;
    VkSamplerMipmapMode mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    VkSamplerAddressMode addressMode = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    bool anisotropic = false;
    const char* name = "";
};

[[nodiscard]] SamplerSettings samplerSettings(u32 index)
{
    switch (index)
    {
        case kSamplerLinearRepeat:
            return {VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, true,
                    "Sampler: linear repeat"};
        case kSamplerLinearClamp:
            return {VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                    false, "Sampler: linear clamp"};
        case kSamplerNearestRepeat:
            return {VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_REPEAT, false,
                    "Sampler: nearest repeat"};
        case kSamplerNearestClamp:
            return {VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                    false, "Sampler: nearest clamp"};
        default:
            KAY_UNREACHABLE();
    }
    return {};
}

// Size of one mip level, in pixels.
[[nodiscard]] u32 levelExtent(u32 size, u32 level)
{
    return std::max(1u, size >> level);
}

} // namespace

LevelLayout levelLayout(const TextureRecord& texture, u32 level)
{
    LevelLayout layout;
    layout.width = levelExtent(texture.width, level);
    layout.height = levelExtent(texture.height, level);
    layout.layerRowCount = blockCount(layout.height, texture.block);
    layout.rowCount = layout.layerRowCount * texture.layers;
    layout.rowBytes = u64{blockCount(layout.width, texture.block)} * texture.block.bytes;
    return layout;
}

VkBufferImageCopy rowCopy(const TextureRecord& texture, u32 level, u32 firstRow, u32 rows, u64 bufferOffset)
{
    const LevelLayout layout = levelLayout(texture, level);
    VkBufferImageCopy region{};
    region.bufferOffset = bufferOffset;
    region.bufferRowLength = 0; // rows are tightly packed
    region.bufferImageHeight = 0;
    KAY_ASSERT_MSG(firstRow % layout.layerRowCount + rows <= layout.layerRowCount,
                   "A copy cannot go from a face of a cubemap to the next");
    region.imageSubresource = {texture.aspect, level, firstRow / layout.layerRowCount, 1};
    // In pixels: the last row of blocks may go past the end of the level, the copy must not.
    const u32 firstPixelRow = firstRow % layout.layerRowCount * texture.block.size;
    region.imageOffset = {0, static_cast<i32>(firstPixelRow), 0};
    region.imageExtent = {layout.width, std::min(rows * texture.block.size, layout.height - firstPixelRow),
                          1};
    return region;
}

bool Device::Impl::createBindlessResources()
{
    // Array lengths: the engine's maximum, lowered to the device's limits. Every GPU with descriptor indexing
    // guarantees at least 500'000 descriptors, so the lowering is only a safety net.
    VkPhysicalDeviceVulkan12Properties properties12{};
    properties12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES;
    VkPhysicalDeviceProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &properties12;
    vkGetPhysicalDeviceProperties2(device.physical_device.physical_device, &properties);
    // Three arrays of sampled textures, of one sample, multisampled and cubemaps, share the limits on sampled
    // images.
    textureCapacity =
        std::min({kMaxBindlessTextures, properties12.maxPerStageDescriptorUpdateAfterBindSampledImages / 3,
                  properties12.maxDescriptorSetUpdateAfterBindSampledImages / 3});
    storageTextureCapacity =
        std::min({kMaxBindlessStorageTextures, properties12.maxPerStageDescriptorUpdateAfterBindStorageImages,
                  properties12.maxDescriptorSetUpdateAfterBindStorageImages});
    constexpr u32 kAllSamplers = kSamplerCount + kComparisonSamplerCount;
    const u64 resources = u64{textureCapacity} * 3 + storageTextureCapacity + kAllSamplers;
    if (resources > properties12.maxPerStageUpdateAfterBindResources ||
        kAllSamplers > properties12.maxPerStageDescriptorUpdateAfterBindSamplers)
    {
        logError("The GPU cannot hold the bindless descriptor set ({} descriptors per stage, at most {})",
                 resources, properties12.maxPerStageUpdateAfterBindResources);
        return false;
    }

    // Every binding can be updated while the set is bound, as long as the frames in flight do not use the
    // descriptors being written, and may hold descriptors that no shader reads.
    constexpr VkDescriptorBindingFlags kBindingFlags = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
                                                       VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
                                                       VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
    std::array<VkDescriptorSetLayoutBinding, 6> bindings{};
    bindings[0] = {kBindlessTexturesBinding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, textureCapacity,
                   VK_SHADER_STAGE_ALL, nullptr};
    bindings[1] = {kBindlessSamplersBinding, VK_DESCRIPTOR_TYPE_SAMPLER, kSamplerCount, VK_SHADER_STAGE_ALL,
                   nullptr};
    bindings[2] = {kBindlessStorageTexturesBinding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, storageTextureCapacity,
                   VK_SHADER_STAGE_ALL, nullptr};
    bindings[3] = {kBindlessComparisonSamplersBinding, VK_DESCRIPTOR_TYPE_SAMPLER, kComparisonSamplerCount,
                   VK_SHADER_STAGE_ALL, nullptr};
    bindings[4] = {kBindlessMultisampledTexturesBinding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, textureCapacity,
                   VK_SHADER_STAGE_ALL, nullptr};
    bindings[5] = {kBindlessCubeTexturesBinding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, textureCapacity,
                   VK_SHADER_STAGE_ALL, nullptr};
    const std::array<VkDescriptorBindingFlags, 6> bindingFlags = {
        kBindingFlags, kBindingFlags, kBindingFlags, kBindingFlags, kBindingFlags, kBindingFlags};
    VkDescriptorSetLayoutBindingFlagsCreateInfo flagsInfo{};
    flagsInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
    flagsInfo.bindingCount = static_cast<u32>(bindingFlags.size());
    flagsInfo.pBindingFlags = bindingFlags.data();
    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.pNext = &flagsInfo;
    layoutInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    layoutInfo.bindingCount = static_cast<u32>(bindings.size());
    layoutInfo.pBindings = bindings.data();
    if (!succeeded(vkCreateDescriptorSetLayout(device.device, &layoutInfo, nullptr, &bindlessLayout),
                   "vkCreateDescriptorSetLayout (bindless)"))
    {
        return false;
    }

    const std::array<VkDescriptorPoolSize, 3> poolSizes = {{
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, textureCapacity * 3},
        {VK_DESCRIPTOR_TYPE_SAMPLER, kAllSamplers},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, storageTextureCapacity},
    }};
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = static_cast<u32>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    if (!succeeded(vkCreateDescriptorPool(device.device, &poolInfo, nullptr, &bindlessPool),
                   "vkCreateDescriptorPool (bindless)"))
    {
        return false;
    }
    VkDescriptorSetAllocateInfo setInfo{};
    setInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    setInfo.descriptorPool = bindlessPool;
    setInfo.descriptorSetCount = 1;
    setInfo.pSetLayouts = &bindlessLayout;
    if (!succeeded(vkAllocateDescriptorSets(device.device, &setInfo, &bindlessSet),
                   "vkAllocateDescriptorSets (bindless)"))
    {
        return false;
    }

    // The fixed samplers. Device::create has put DeviceDesc::anisotropy in `anisotropy`.
    maxAnisotropy =
        std::max(1u, static_cast<u32>(device.physical_device.properties.limits.maxSamplerAnisotropy));
    anisotropy = std::clamp(anisotropy, 1u, maxAnisotropy);
    for (u32 i = 0; i < kSamplerCount; ++i)
    {
        samplers[i] = createSampler(i, anisotropy);
        if (samplers[i] == VK_NULL_HANDLE)
        {
            return false;
        }
        writeSamplerDescriptor(kBindlessSamplersBinding, i, samplers[i]);
    }
    for (u32 i = 0; i < kComparisonSamplerCount; ++i)
    {
        comparisonSamplers[i] = createComparisonSampler(i);
        if (comparisonSamplers[i] == VK_NULL_HANDLE)
        {
            return false;
        }
        writeSamplerDescriptor(kBindlessComparisonSamplersBinding, i, comparisonSamplers[i]);
    }

    // The engine's only pipeline layout (ARCHITECTURE.md §4).
    VkPushConstantRange pushConstants{};
    pushConstants.stageFlags = VK_SHADER_STAGE_ALL;
    pushConstants.offset = 0;
    pushConstants.size = kPushConstantSize;
    VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
    pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayoutInfo.setLayoutCount = 1;
    pipelineLayoutInfo.pSetLayouts = &bindlessLayout;
    pipelineLayoutInfo.pushConstantRangeCount = 1;
    pipelineLayoutInfo.pPushConstantRanges = &pushConstants;
    if (!succeeded(vkCreatePipelineLayout(device.device, &pipelineLayoutInfo, nullptr, &pipelineLayout),
                   "vkCreatePipelineLayout"))
    {
        return false;
    }

    setDebugName(VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT, std::bit_cast<u64>(bindlessLayout),
                 "Bindless set layout");
    setDebugName(VK_OBJECT_TYPE_DESCRIPTOR_SET, std::bit_cast<u64>(bindlessSet), "Bindless set");
    setDebugName(VK_OBJECT_TYPE_PIPELINE_LAYOUT, std::bit_cast<u64>(pipelineLayout),
                 "Engine pipeline layout");
    logDebug(
        "Bindless arrays: {} textures, {} storage textures, {} samplers (anisotropy {} of {}), {} comparison "
        "samplers",
        textureCapacity, storageTextureCapacity, kSamplerCount, anisotropy, maxAnisotropy,
        kComparisonSamplerCount);
    return true;
}

VkSampler Device::Impl::createSampler(u32 index, u32 samplerAnisotropy) const
{
    const SamplerSettings settings = samplerSettings(index);
    // Anisotropy 1 is plain trilinear filtering: the sampler then leaves anisotropy off.
    const bool anisotropic = settings.anisotropic && samplerAnisotropy > 1;
    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = settings.filter;
    samplerInfo.minFilter = settings.filter;
    samplerInfo.mipmapMode = settings.mipmapMode;
    samplerInfo.addressModeU = settings.addressMode;
    samplerInfo.addressModeV = settings.addressMode;
    samplerInfo.addressModeW = settings.addressMode;
    samplerInfo.anisotropyEnable = anisotropic ? VK_TRUE : VK_FALSE;
    samplerInfo.maxAnisotropy = anisotropic ? static_cast<f32>(samplerAnisotropy) : 1.0f;
    samplerInfo.minLod = 0.0f;
    samplerInfo.maxLod = VK_LOD_CLAMP_NONE;
    samplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    VkSampler sampler = VK_NULL_HANDLE;
    if (!succeeded(vkCreateSampler(device.device, &samplerInfo, nullptr, &sampler), "vkCreateSampler"))
    {
        return VK_NULL_HANDLE;
    }
    setDebugName(VK_OBJECT_TYPE_SAMPLER, std::bit_cast<u64>(sampler), settings.name);
    return sampler;
}

VkSampler Device::Impl::createComparisonSampler(u32 index) const
{
    KAY_ASSERT(index == kComparisonSamplerShadow);
    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    // Linear filtering of the comparison results: each sample weighs the 2 x 2 texels around it.
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    // Depth 0 is the far plane with reversed Z: outside the shadow map nothing casts a shadow.
    samplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
    samplerInfo.compareEnable = VK_TRUE;
    // Passes where the depth compared is nearer than or as near as the texel's: D_ref >= D_texel.
    samplerInfo.compareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
    samplerInfo.minLod = 0.0f;
    samplerInfo.maxLod = 0.0f;
    VkSampler sampler = VK_NULL_HANDLE;
    if (!succeeded(vkCreateSampler(device.device, &samplerInfo, nullptr, &sampler), "vkCreateSampler"))
    {
        return VK_NULL_HANDLE;
    }
    setDebugName(VK_OBJECT_TYPE_SAMPLER, std::bit_cast<u64>(sampler), "Comparison sampler: shadow");
    return sampler;
}

void Device::Impl::writeSamplerDescriptor(u32 binding, u32 index, VkSampler sampler) const
{
    VkDescriptorImageInfo samplerInfo{};
    samplerInfo.sampler = sampler;
    VkWriteDescriptorSet samplerWrite{};
    samplerWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    samplerWrite.dstSet = bindlessSet;
    samplerWrite.dstBinding = binding;
    samplerWrite.dstArrayElement = index;
    samplerWrite.descriptorCount = 1;
    samplerWrite.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    samplerWrite.pImageInfo = &samplerInfo;
    vkUpdateDescriptorSets(device.device, 1, &samplerWrite, 0, nullptr);
}

void Device::Impl::writeSampledDescriptor(u32 index, VkImageView view) const
{
    const VkDescriptorImageInfo info{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = bindlessSet;
    write.dstBinding = kBindlessTexturesBinding;
    write.dstArrayElement = index;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(device.device, 1, &write, 0, nullptr);
}

void Device::Impl::destroyBindlessResources()
{
    // Destroying a null handle is a no-op, so a partly created set needs no special case.
    vkDestroyPipelineLayout(device.device, pipelineLayout, nullptr);
    for (VkSampler& sampler : samplers)
    {
        vkDestroySampler(device.device, sampler, nullptr);
        sampler = VK_NULL_HANDLE;
    }
    for (VkSampler& sampler : comparisonSamplers)
    {
        vkDestroySampler(device.device, sampler, nullptr);
        sampler = VK_NULL_HANDLE;
    }
    vkDestroyDescriptorPool(device.device, bindlessPool, nullptr); // frees the set too
    vkDestroyDescriptorSetLayout(device.device, bindlessLayout, nullptr);
    pipelineLayout = VK_NULL_HANDLE;
    bindlessPool = VK_NULL_HANDLE;
    bindlessSet = VK_NULL_HANDLE;
    bindlessLayout = VK_NULL_HANDLE;
}

void Device::Impl::destroyAllTextures()
{
    u32 liveTextures = 0;
    textures.forEach(
        [this, &liveTextures](TextureHandle, TextureRecord& record)
        {
            // A destroyed texture's objects belong to its pending destruction; a swapchain image's to the
            // swapchain.
            if (!record.destroyed && !record.swapchainImage)
            {
                vkDestroyImageView(device.device, record.view, nullptr);
                freeImage(record.image, record.allocation);
                ++liveTextures;
            }
        });
    textures.clear();
    if (liveTextures > 0)
    {
        logDebug("{} textures were still alive and are destroyed with the device", liveTextures);
    }
}

TextureRecord* Device::Impl::liveTexture(TextureHandle texture)
{
    TextureRecord* record = textures.get(texture);
    return record != nullptr && !record->destroyed ? record : nullptr;
}

const TextureRecord* Device::Impl::liveTexture(TextureHandle texture) const
{
    const TextureRecord* record = textures.get(texture);
    return record != nullptr && !record->destroyed ? record : nullptr;
}

void Device::Impl::transitionTexture(VkCommandBuffer commands, TextureRecord& texture, VkImageLayout layout,
                                     VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess)
{
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    // Nothing to make available from an undefined image: its contents are discarded.
    barrier.srcAccessMask =
        texture.layout == VK_IMAGE_LAYOUT_UNDEFINED ? VK_ACCESS_2_NONE : VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = texture.layout;
    barrier.newLayout = layout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = texture.image;
    barrier.subresourceRange.aspectMask = texture.aspect;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = texture.mipLevels;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = texture.layers;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
    texture.layout = layout;
}

TextureHandle Device::createTexture(const TextureDesc& desc)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    if (!checkTextureDesc(desc, impl.device.physical_device.physical_device,
                          impl.device.physical_device.properties.limits))
    {
        return {};
    }

    const VkFormat format = toVkFormat(desc.format);
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent = {desc.width, desc.height, 1};
    imageInfo.mipLevels = desc.mipLevels;
    imageInfo.arrayLayers = desc.cube ? kCubeFaces : 1;
    imageInfo.flags = desc.cube ? VkImageCreateFlags{VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT} : 0;
    imageInfo.samples =
        static_cast<VkSampleCountFlagBits>(desc.samples); // the bit of each count is the count
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = imageUsage(desc.usage, desc.samples);
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

    TextureRecord record;
    record.format = format;
    record.aspect = isDepthFormat(desc.format) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    record.width = desc.width;
    record.height = desc.height;
    record.mipLevels = desc.mipLevels;
    record.samples = desc.samples;
    record.layers = imageInfo.arrayLayers;
    record.block = formatBlock(desc.format);
    record.usage = desc.usage;
    const VkResult created =
        vmaCreateImage(impl.allocator, &imageInfo, &allocation, &record.image, &record.allocation, nullptr);
    if (created != VK_SUCCESS)
    {
        logError("Cannot create texture '{}' ({}x{}, {}): {}", desc.debugName, desc.width, desc.height,
                 toString(format), toString(created));
        return {};
    }
    impl.countAllocation(record.allocation, textureCategory(desc.usage));

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = record.image;
    viewInfo.viewType = desc.cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange = {record.aspect, 0, desc.mipLevels, 0, record.layers};
    if (!succeeded(vkCreateImageView(impl.device.device, &viewInfo, nullptr, &record.view),
                   "vkCreateImageView"))
    {
        impl.freeImage(record.image, record.allocation);
        return {};
    }

    // The handle's index is the texture's bindless index, so it must fit the arrays it is written into.
    const TextureHandle handle = impl.textures.emplace(record);
    const bool sampled = hasUsage(desc.usage, TextureUsage::Sampled);
    const bool storage = hasUsage(desc.usage, TextureUsage::Storage);
    if ((sampled && handle.index() >= impl.textureCapacity) ||
        (storage && handle.index() >= impl.storageTextureCapacity))
    {
        logError(
            "Cannot create texture '{}': the bindless arrays are full ({} textures, {} storage textures)",
            desc.debugName, impl.textureCapacity, impl.storageTextureCapacity);
        impl.textures.remove(handle);
        vkDestroyImageView(impl.device.device, record.view, nullptr);
        impl.freeImage(record.image, record.allocation);
        return {};
    }

    // No frame in flight reads this index: a slot is reused only after the GPU has finished with the texture
    // that had it, so the descriptors can be written at once.
    const VkDescriptorImageInfo sampledInfo{VK_NULL_HANDLE, record.view,
                                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo storageInfo{VK_NULL_HANDLE, record.view, VK_IMAGE_LAYOUT_GENERAL};
    std::array<VkWriteDescriptorSet, 2> writes{};
    u32 writeCount = 0;
    if (sampled)
    {
        VkWriteDescriptorSet& write = writes[writeCount++];
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = impl.bindlessSet;
        write.dstBinding = desc.cube          ? kBindlessCubeTexturesBinding
                           : desc.samples > 1 ? kBindlessMultisampledTexturesBinding
                                              : kBindlessTexturesBinding;
        write.dstArrayElement = handle.index();
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        write.pImageInfo = &sampledInfo;
    }
    if (storage)
    {
        VkWriteDescriptorSet& write = writes[writeCount++];
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = impl.bindlessSet;
        write.dstBinding = kBindlessStorageTexturesBinding;
        write.dstArrayElement = handle.index();
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        write.pImageInfo = &storageInfo;
    }
    if (writeCount > 0)
    {
        vkUpdateDescriptorSets(impl.device.device, writeCount, writes.data(), 0, nullptr);
    }

    impl.setDebugName(VK_OBJECT_TYPE_IMAGE, std::bit_cast<u64>(record.image), desc.debugName);
    if (!desc.debugName.empty())
    {
        impl.setDebugName(VK_OBJECT_TYPE_IMAGE_VIEW, std::bit_cast<u64>(record.view),
                          desc.debugName + " (view)");
    }
    impl.checkMemoryBudget();
    return handle;
}

void Device::destroyTexture(TextureHandle texture)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    TextureRecord* record = impl.liveTexture(texture);
    if (record == nullptr)
    {
        return;
    }
    KAY_ASSERT_MSG(!record->swapchainImage, "destroyTexture: the backbuffer belongs to the swapchain");
    // A recorded upload may still copy into the image: those copies must run before it goes. Inside
    // submitImmediate there are none (it submits them first), and the image waits for its commands.
    if (impl.immediateRecording && !impl.insideSubmitImmediate)
    {
        impl.submitImmediateCommandsAndWait();
    }
    impl.cancelUploads({}, texture);
    record->destroyed = true;
    PendingDestruction objects;
    objects.uploadValue = record->uploadValue;
    objects.image = record->image;
    objects.view = record->view;
    objects.allocation = record->allocation;
    objects.textureSlot = texture;
    impl.releaseLater(objects); // may free the slot at once, so `record` is not used after this
}

bool Device::replaceTexture(TextureHandle texture, TextureHandle replacement)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    TextureRecord* const record = impl.liveTexture(texture);
    TextureRecord* const other = impl.liveTexture(replacement);
    KAY_ASSERT_MSG(record != nullptr && other != nullptr && record != other,
                   "replaceTexture: invalid or stale texture handles, or the same twice");
    KAY_ASSERT_MSG(!impl.insideSubmitImmediate, "replaceTexture: not inside submitImmediate");
    KAY_ASSERT_MSG(!impl.isUploading(texture) && !impl.isUploading(replacement),
                   "replaceTexture: an upload that does not wait is writing one of them");
    const auto isOnlyRead = [](const TextureRecord& read)
    {
        return read.layers == 1 && hasUsage(read.usage, TextureUsage::Sampled) &&
               !hasUsage(read.usage, TextureUsage::ColorAttachment) &&
               !hasUsage(read.usage, TextureUsage::DepthAttachment) &&
               !hasUsage(read.usage, TextureUsage::Storage);
    };
    KAY_ASSERT_MSG(isOnlyRead(*record) && isOnlyRead(*other),
                   "replaceTexture: only for Sampled textures that nothing draws into, and no cubemaps");
    // The frames in flight read the descriptor, as in setAnisotropy: it can change once they have finished.
    // The commands being recorded now have not been submitted, and will find the new one.
    if (!succeeded(vkDeviceWaitIdle(impl.device.device), "vkDeviceWaitIdle"))
    {
        return false;
    }
    std::swap(*record, *other);
    impl.writeSampledDescriptor(texture.index(), record->view);
    destroyTexture(replacement); // which has the old image now
    return true;
}

bool Device::isAlive(TextureHandle texture) const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->liveTexture(texture) != nullptr;
}

bool Device::uploadTexture(TextureHandle texture, u32 level, std::span<const std::byte> pixels)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    TextureRecord* record = impl.liveTexture(texture);
    KAY_ASSERT_MSG(record != nullptr, "uploadTexture: invalid or stale texture handle");
    KAY_ASSERT_MSG(!impl.isUploading(texture), "uploadTexture: an upload that does not wait is writing it");
    KAY_ASSERT_MSG(hasUsage(record->usage, TextureUsage::Sampled), "uploadTexture needs a Sampled texture");
    KAY_ASSERT_MSG(record->samples == 1, "uploadTexture: a multisampled texture cannot be uploaded");
    if (level >= record->mipLevels)
    {
        logError("uploadTexture: level {} of a texture with {} levels", level, record->mipLevels);
        return false;
    }
    const LevelLayout layout = levelLayout(*record, level);
    const u32 rowCount = layout.rowCount;
    const u64 rowBytes = layout.rowBytes;
    if (pixels.size() != layout.bytes())
    {
        logError("uploadTexture: level {} is {}x{}, {} bytes, not {}", level, layout.width, layout.height,
                 layout.bytes(), pixels.size());
        return false;
    }
    KAY_ASSERT(rowBytes <= kStagingBufferSize); // 32 MiB: far beyond any row the size limits allow
    if (!impl.createMappedBuffer(kStagingBufferSize, "Staging buffer", impl.staging))
    {
        return false;
    }

    // Whole rows at a time: each copy fills a band of the level. A full staging buffer is submitted and
    // reused, as in uploadBuffer.
    u32 row = 0;
    while (row < rowCount)
    {
        if (kStagingBufferSize - impl.stagingOffset < rowBytes)
        {
            impl.submitImmediateCommandsAndWait();
        }
        if (!impl.beginImmediateCommands())
        {
            return false;
        }
        if (record->layout != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
        {
            impl.transitionTexture(impl.immediateCommands, *record, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        }
        const u64 fittingRows = (kStagingBufferSize - impl.stagingOffset) / rowBytes;
        const u32 rowsLeft = layout.layerRowCount - row % layout.layerRowCount; // of the face, in a cubemap
        const auto rows = static_cast<u32>(std::min<u64>(rowsLeft, fittingRows));
        const u64 bytes = rowBytes * rows;
        std::memcpy(impl.staging.mapped + impl.stagingOffset, pixels.data() + rowBytes * row,
                    static_cast<usize>(bytes));

        const VkBufferImageCopy region = rowCopy(*record, level, row, rows, impl.stagingOffset);
        vkCmdCopyBufferToImage(impl.immediateCommands, impl.staging.buffer, record->image,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        impl.stagingOffset = alignUp(impl.stagingOffset + bytes, kStagingAlignment);
        row += rows;
    }
    // Ready for the shaders once the copies are done.
    impl.transitionTexture(impl.immediateCommands, *record, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                           VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    return true;
}

std::optional<std::vector<std::byte>> Device::readTexture(TextureHandle texture, u32 level)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const TextureRecord* checked = impl.liveTexture(texture);
    KAY_ASSERT_MSG(checked != nullptr, "readTexture: invalid or stale texture handle");
    KAY_ASSERT_MSG(!impl.isUploading(texture), "readTexture: an upload that does not wait is writing it");
    KAY_ASSERT_MSG(hasUsage(checked->usage, TextureUsage::CopySource),
                   "readTexture needs a CopySource texture");
    if (level >= checked->mipLevels)
    {
        logError("readTexture: level {} of a texture with {} levels", level, checked->mipLevels);
        return std::nullopt;
    }
    const u32 width = levelExtent(checked->width, level);
    const u32 height = levelExtent(checked->height, level);
    const u64 size =
        u64{blockCount(width, checked->block)} * blockCount(height, checked->block) * checked->block.bytes;

    // Pending uploads and frames in flight may still write the texture.
    flushUploads();
    waitIdle();
    BufferDesc readbackDesc;
    readbackDesc.size = size;
    readbackDesc.memory = MemoryType::Readback;
    readbackDesc.debugName = "readTexture";
    const BufferHandle readback = createBuffer(readbackDesc);
    if (!readback.isValid())
    {
        return std::nullopt;
    }
    const BufferRecord* target = impl.buffers.get(readback);
    TextureRecord* record = impl.liveTexture(texture);
    if (!impl.beginImmediateCommands())
    {
        destroyBuffer(readback);
        return std::nullopt;
    }
    const VkImageLayout previous = record->layout;
    impl.transitionTexture(impl.immediateCommands, *record, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy region{};
    region.imageSubresource = {record->aspect, level, 0, 1};
    region.imageExtent = {width, height, 1};
    vkCmdCopyImageToBuffer(impl.immediateCommands, record->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           target->buffer, 1, &region);
    // Back to where it was, unless it had never been written: an image cannot go back to undefined.
    if (previous != VK_IMAGE_LAYOUT_UNDEFINED)
    {
        impl.transitionTexture(impl.immediateCommands, *record, previous,
                               VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                               VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    }
    impl.submitImmediateCommandsAndWait();

    std::vector<std::byte> pixels(static_cast<usize>(size));
    std::memcpy(pixels.data(), target->mapped, pixels.size());
    destroyBuffer(readback);
    return pixels;
}

u32 Device::textureIndex(TextureHandle texture) const
{
    KAY_ASSERT(m_impl != nullptr);
    const TextureRecord* record = m_impl->liveTexture(texture);
    KAY_ASSERT_MSG(record != nullptr, "textureIndex: invalid or stale texture handle");
    KAY_ASSERT_MSG(hasUsage(record->usage, TextureUsage::Sampled) ||
                       hasUsage(record->usage, TextureUsage::Storage),
                   "textureIndex: the texture is neither Sampled nor Storage");
    return texture.index();
}

bool Device::canDrawInto(Format format) const
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(format != Format::Undefined, "canDrawInto: undefined format");
    const VkFormatFeatureFlags needed = formatFeatures(
        (isDepthFormat(format) ? TextureUsage::DepthAttachment : TextureUsage::ColorAttachment) |
        TextureUsage::Sampled);
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(m_impl->device.physical_device.physical_device, toVkFormat(format),
                                        &properties);
    return (properties.optimalTilingFeatures & needed) == needed;
}

u32 Device::supportedSampleCounts(Format format) const
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(format != Format::Undefined, "supportedSampleCounts: undefined format");
    const TextureUsage usage =
        (isDepthFormat(format) ? TextureUsage::DepthAttachment : TextureUsage::ColorAttachment) |
        TextureUsage::Sampled;
    const vkb::PhysicalDevice& gpu = m_impl->device.physical_device;
    return sampleCounts(gpu.physical_device, gpu.properties.limits, format, usage);
}

void Device::setAnisotropy(u32 anisotropy)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(!impl.frameInProgress && !impl.insideSubmitImmediate,
                   "setAnisotropy: not while commands are recorded");
    const u32 clamped = std::clamp(anisotropy, 1u, impl.maxAnisotropy);
    if (clamped == impl.anisotropy)
    {
        return;
    }
    // The frames in flight read the sampler's descriptor, so it can change only once they have finished.
    // Rare (a settings change), so waiting for the GPU is simpler than keeping two samplers.
    if (!succeeded(vkDeviceWaitIdle(impl.device.device), "vkDeviceWaitIdle"))
    {
        return;
    }
    const VkSampler sampler = impl.createSampler(kSamplerLinearRepeat, clamped);
    if (sampler == VK_NULL_HANDLE)
    {
        return;
    }
    impl.writeSamplerDescriptor(kBindlessSamplersBinding, kSamplerLinearRepeat, sampler);
    vkDestroySampler(impl.device.device, impl.samplers[kSamplerLinearRepeat], nullptr);
    impl.samplers[kSamplerLinearRepeat] = sampler;
    logDebug("Anisotropy: {} (was {})", clamped, impl.anisotropy);
    impl.anisotropy = clamped;
}

u32 Device::anisotropy() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->anisotropy;
}

u32 Device::maxAnisotropy() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->maxAnisotropy;
}

} // namespace kay::rhi

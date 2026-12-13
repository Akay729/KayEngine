// SPDX-License-Identifier: MIT
// Graphics and compute pipelines, created from the SPIR-V the build writes, and the pipeline cache kept on
// disk between runs. See DeviceImpl.h for the state.
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"

namespace kay::rhi
{
namespace
{

constexpr u32 kSpirvMagic = 0x07230203;
constexpr usize kSpirvHeaderWords = 5; // magic, version, generator, id bound, schema
constexpr u32 kOpEntryPoint = 15;
// SPIR-V execution models of the entry points the engine uses.
constexpr u32 kExecutionModelVertex = 0;
constexpr u32 kExecutionModelFragment = 4;
constexpr u32 kExecutionModelGLCompute = 5;

// Bytes of VkPipelineCacheHeaderVersionOne: header size, header version, vendor id, device id and the cache
// UUID.
constexpr usize kPipelineCacheHeaderSize = 16 + VK_UUID_SIZE;

[[nodiscard]] std::string_view executionModelName(u32 model)
{
    switch (model)
    {
        case kExecutionModelVertex:
            return "vertex";
        case kExecutionModelFragment:
            return "fragment";
        case kExecutionModelGLCompute:
            return "compute";
        default:
            return "unknown";
    }
}

// The shader as 32-bit words, which Vulkan wants aligned; nullopt (logged) when it is not a SPIR-V module.
[[nodiscard]] std::optional<std::vector<u32>> spirvWords(std::span<const std::byte> shader,
                                                         std::string_view name)
{
    if (shader.size() < kSpirvHeaderWords * sizeof(u32) || shader.size() % sizeof(u32) != 0)
    {
        logError("Cannot create pipeline '{}': the shader is not a SPIR-V module ({} bytes)", name,
                 shader.size());
        return std::nullopt;
    }
    std::vector<u32> words(shader.size() / sizeof(u32));
    std::memcpy(words.data(), shader.data(), shader.size());
    if (words[0] != kSpirvMagic)
    {
        logError("Cannot create pipeline '{}': the shader is not a SPIR-V module (magic {:#010x})", name,
                 words[0]);
        return std::nullopt;
    }
    return words;
}

// True when the module declares an entry point called `entryPoint` for the execution model. A missing entry
// point would otherwise be undefined behavior in the driver, not an error.
[[nodiscard]] bool hasEntryPoint(std::span<const u32> words, u32 executionModel, std::string_view entryPoint)
{
    usize offset = kSpirvHeaderWords;
    while (offset < words.size())
    {
        // First word of an instruction: word count in the high 16 bits, opcode in the low 16.
        const u32 wordCount = words[offset] >> 16;
        const u32 opcode = words[offset] & 0xFFFFu;
        if (wordCount == 0 || offset + wordCount > words.size())
        {
            return false; // malformed: the driver would reject it too
        }
        // OpEntryPoint: execution model, function id, then the name, NUL-terminated and packed into words.
        if (opcode == kOpEntryPoint && wordCount >= 4 && words[offset + 1] == executionModel)
        {
            const auto* const characters = reinterpret_cast<const char*>(words.data() + offset + 3);
            const usize maxLength = (wordCount - 3) * sizeof(u32);
            const std::string_view name(characters, std::find(characters, characters + maxLength, '\0'));
            if (name == entryPoint)
            {
                return true;
            }
        }
        offset += wordCount;
    }
    return false;
}

[[nodiscard]] bool checkEntryPoint(std::span<const u32> words, u32 executionModel,
                                   std::string_view entryPoint, std::string_view name)
{
    if (hasEntryPoint(words, executionModel, entryPoint))
    {
        return true;
    }
    logError("Cannot create pipeline '{}': the shader has no {} entry point called '{}'", name,
             executionModelName(executionModel), entryPoint);
    return false;
}

[[nodiscard]] VkShaderModule createShaderModule(VkDevice device, std::span<const u32> words)
{
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = words.size_bytes();
    info.pCode = words.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (!succeeded(vkCreateShaderModule(device, &info, nullptr, &module), "vkCreateShaderModule"))
    {
        return VK_NULL_HANDLE;
    }
    return module;
}

[[nodiscard]] VkCompareOp toVkCompareOp(CompareOp op)
{
    switch (op)
    {
        case CompareOp::Never:
            return VK_COMPARE_OP_NEVER;
        case CompareOp::Less:
            return VK_COMPARE_OP_LESS;
        case CompareOp::Equal:
            return VK_COMPARE_OP_EQUAL;
        case CompareOp::LessOrEqual:
            return VK_COMPARE_OP_LESS_OR_EQUAL;
        case CompareOp::Greater:
            return VK_COMPARE_OP_GREATER;
        case CompareOp::NotEqual:
            return VK_COMPARE_OP_NOT_EQUAL;
        case CompareOp::GreaterOrEqual:
            return VK_COMPARE_OP_GREATER_OR_EQUAL;
        case CompareOp::Always:
            return VK_COMPARE_OP_ALWAYS;
    }
    return VK_COMPARE_OP_ALWAYS;
}

[[nodiscard]] VkCullModeFlags toVkCullMode(CullMode mode)
{
    switch (mode)
    {
        case CullMode::None:
            return VK_CULL_MODE_NONE;
        case CullMode::Back:
            return VK_CULL_MODE_BACK_BIT;
        case CullMode::Front:
            return VK_CULL_MODE_FRONT_BIT;
    }
    return VK_CULL_MODE_NONE;
}

[[nodiscard]] VkPrimitiveTopology toVkTopology(Topology topology)
{
    switch (topology)
    {
        case Topology::TriangleList:
            return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        case Topology::TriangleStrip:
            return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        case Topology::LineList:
            return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
        case Topology::PointList:
            return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    }
    return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

// Logs why the targets of `desc` cannot make a pipeline, or returns true.
[[nodiscard]] bool checkTargets(const GraphicsPipelineDesc& desc)
{
    const std::string_view name = desc.debugName;
    if (desc.colorFormats.size() > kMaxColorTargets)
    {
        logError("Cannot create pipeline '{}': {} color targets, at most {}", name, desc.colorFormats.size(),
                 kMaxColorTargets);
        return false;
    }
    if (desc.colorFormats.empty() && desc.depthFormat == Format::Undefined)
    {
        logError("Cannot create pipeline '{}': it has no color or depth target", name);
        return false;
    }
    for (const Format format : desc.colorFormats)
    {
        if (format == Format::Undefined || isDepthFormat(format))
        {
            logError("Cannot create pipeline '{}': a color target needs a color format", name);
            return false;
        }
    }
    if (desc.depthFormat != Format::Undefined && !isDepthFormat(desc.depthFormat))
    {
        logError("Cannot create pipeline '{}': the depth target needs a depth format", name);
        return false;
    }
    if ((desc.depthTest || desc.depthWrite) && desc.depthFormat == Format::Undefined)
    {
        logError("Cannot create pipeline '{}': depth test and depth write need a depth target", name);
        return false;
    }
    return true;
}

// Reads a little-endian 32-bit value, as the pipeline cache header stores it whatever the host's byte order.
[[nodiscard]] u32 readLittleEndian32(std::span<const std::byte> bytes)
{
    return std::to_integer<u32>(bytes[0]) | (std::to_integer<u32>(bytes[1]) << 8) |
           (std::to_integer<u32>(bytes[2]) << 16) | (std::to_integer<u32>(bytes[3]) << 24);
}

// True when the cache data was written by this GPU and driver. Drivers must reject foreign data themselves,
// but some have crashed on it: checking the header first is cheap.
[[nodiscard]] bool isCompatibleCache(std::span<const std::byte> data, const VkPhysicalDeviceProperties& gpu)
{
    if (data.size() < kPipelineCacheHeaderSize)
    {
        return false;
    }
    const u32 headerSize = readLittleEndian32(data.subspan(0, 4));
    const u32 headerVersion = readLittleEndian32(data.subspan(4, 4));
    const u32 vendorId = readLittleEndian32(data.subspan(8, 4));
    const u32 deviceId = readLittleEndian32(data.subspan(12, 4));
    const std::span<const std::byte> uuid = data.subspan(16, VK_UUID_SIZE);
    return headerSize >= kPipelineCacheHeaderSize && headerSize <= data.size() &&
           headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE && vendorId == gpu.vendorID &&
           deviceId == gpu.deviceID && std::memcmp(uuid.data(), gpu.pipelineCacheUUID, VK_UUID_SIZE) == 0;
}

constexpr f64 kBytesPerKiB = 1024.0;

} // namespace

bool Device::Impl::createPipelineCache(const std::filesystem::path& path)
{
    pipelineCachePath = path;
    std::vector<std::byte> initialData;
    if (!path.empty())
    {
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error))
        {
            std::optional<std::vector<std::byte>> data = readBinaryFile(path);
            if (data.has_value() && isCompatibleCache(*data, device.physical_device.properties))
            {
                initialData = std::move(*data);
            }
            else if (data.has_value())
            {
                // Expected after a driver update or on another GPU: the pipelines are simply compiled again.
                logInfo(
                    "Pipeline cache {} was written by another GPU or driver, or is damaged: it is ignored",
                    toUtf8String(path));
            }
        }
        else
        {
            logDebug("No pipeline cache at {} yet", toUtf8String(path));
        }
    }

    VkPipelineCacheCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    info.initialDataSize = initialData.size();
    info.pInitialData = initialData.empty() ? nullptr : initialData.data();
    if (!succeeded(vkCreatePipelineCache(device.device, &info, nullptr, &pipelineCache),
                   "vkCreatePipelineCache"))
    {
        return false;
    }
    if (!initialData.empty())
    {
        logDebug("Pipeline cache loaded from {} ({:.0f} KiB)", toUtf8String(path),
                 static_cast<f64>(initialData.size()) / kBytesPerKiB);
    }
    return true;
}

void Device::Impl::destroyPipelineResources()
{
    u32 livePipelines = 0;
    pipelines.forEach(
        [this, &livePipelines](PipelineHandle, PipelineRecord& record)
        {
            vkDestroyPipeline(device.device, record.pipeline, nullptr);
            ++livePipelines;
        });
    pipelines.clear();
    if (livePipelines > 0)
    {
        logDebug("{} pipelines were still alive and are destroyed with the device", livePipelines);
    }
    if (pipelineCache == VK_NULL_HANDLE)
    {
        return;
    }

    if (!pipelineCachePath.empty())
    {
        usize size = 0;
        std::vector<std::byte> data;
        if (succeeded(vkGetPipelineCacheData(device.device, pipelineCache, &size, nullptr),
                      "vkGetPipelineCacheData"))
        {
            data.resize(size);
            if (!succeeded(vkGetPipelineCacheData(device.device, pipelineCache, &size, data.data()),
                           "vkGetPipelineCacheData"))
            {
                data.clear();
            }
            data.resize(std::min(size, data.size()));
        }
        // Written beside the old file and then renamed over it: an interrupted write never leaves a damaged
        // cache behind.
        std::error_code error;
        std::filesystem::create_directories(pipelineCachePath.parent_path(), error);
        std::filesystem::path temporary = pipelineCachePath;
        temporary += ".tmp";
        if (!data.empty() && writeBinaryFile(temporary, data))
        {
            std::filesystem::rename(temporary, pipelineCachePath, error);
            if (error)
            {
                logWarn("Cannot save the pipeline cache to {}: {}", toUtf8String(pipelineCachePath),
                        error.message());
                std::filesystem::remove(temporary, error);
            }
            else
            {
                logDebug("Pipeline cache saved to {} ({:.0f} KiB)", toUtf8String(pipelineCachePath),
                         static_cast<f64>(data.size()) / kBytesPerKiB);
            }
        }
    }
    vkDestroyPipelineCache(device.device, pipelineCache, nullptr);
    pipelineCache = VK_NULL_HANDLE;
}

PipelineHandle Device::createGraphicsPipeline(const GraphicsPipelineDesc& desc)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const std::string_view name = desc.debugName;
    if (!checkTargets(desc))
    {
        return {};
    }
    const std::optional<std::vector<u32>> words = spirvWords(desc.shader, name);
    if (!words.has_value() || !checkEntryPoint(*words, kExecutionModelVertex, desc.vertexEntryPoint, name))
    {
        return {};
    }
    const bool hasFragment = !desc.fragmentEntryPoint.empty();
    if (hasFragment && !checkEntryPoint(*words, kExecutionModelFragment, desc.fragmentEntryPoint, name))
    {
        return {};
    }
    const VkShaderModule module = createShaderModule(impl.device.device, *words);
    if (module == VK_NULL_HANDLE)
    {
        return {};
    }

    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = module;
    stages[0].pName = desc.vertexEntryPoint.c_str();
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = module;
    stages[1].pName = desc.fragmentEntryPoint.c_str();

    PipelineRecord record;
    record.bindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    record.colorCount = static_cast<u32>(desc.colorFormats.size());
    for (u32 i = 0; i < record.colorCount; ++i)
    {
        record.colorFormats[i] = toVkFormat(desc.colorFormats[i]);
    }
    record.depthFormat = toVkFormat(desc.depthFormat);
    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = record.colorCount;
    rendering.pColorAttachmentFormats = record.colorFormats.data();
    rendering.depthAttachmentFormat = record.depthFormat;

    // No vertex input: shaders read vertices through buffer addresses (ARCHITECTURE.md §4).
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = toVkTopology(desc.topology);
    // Viewport and scissor are dynamic: beginRendering sets them to the targets, setScissor changes the
    // scissor.
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = toVkCullMode(desc.cullMode);
    // Counter-clockwise on screen, Y up: the viewport's negative height keeps glTF's winding.
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = desc.depthTest ? VK_TRUE : VK_FALSE;
    depthStencil.depthWriteEnable = desc.depthWrite ? VK_TRUE : VK_FALSE;
    depthStencil.depthCompareOp = desc.depthTest ? toVkCompareOp(desc.depthCompare) : VK_COMPARE_OP_ALWAYS;
    std::array<VkPipelineColorBlendAttachmentState, kMaxColorTargets> blendAttachments{};
    for (VkPipelineColorBlendAttachmentState& attachment : blendAttachments)
    {
        attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                    VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (desc.blend == BlendMode::Alpha)
        {
            attachment.blendEnable = VK_TRUE;
            attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            attachment.colorBlendOp = VK_BLEND_OP_ADD;
            attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            attachment.alphaBlendOp = VK_BLEND_OP_ADD;
        }
    }
    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.attachmentCount = record.colorCount;
    colorBlend.pAttachments = blendAttachments.data();
    constexpr std::array<VkDynamicState, 2> kDynamicStates = {VK_DYNAMIC_STATE_VIEWPORT,
                                                              VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = static_cast<u32>(kDynamicStates.size());
    dynamicState.pDynamicStates = kDynamicStates.data();

    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &rendering;
    info.stageCount = hasFragment ? 2u : 1u;
    info.pStages = stages.data();
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &inputAssembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &rasterization;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthStencil;
    info.pColorBlendState = &colorBlend;
    info.pDynamicState = &dynamicState;
    info.layout = impl.pipelineLayout;

    const Stopwatch stopwatch;
    const VkResult created = vkCreateGraphicsPipelines(impl.device.device, impl.pipelineCache, 1, &info,
                                                       nullptr, &record.pipeline);
    vkDestroyShaderModule(impl.device.device, module, nullptr);
    if (!succeeded(created, "vkCreateGraphicsPipelines"))
    {
        logError("Cannot create pipeline '{}'", name);
        return {};
    }
    impl.setDebugName(VK_OBJECT_TYPE_PIPELINE, std::bit_cast<u64>(record.pipeline), name);
    logDebug("Pipeline '{}' created in {:.1f} ms", name, stopwatch.elapsedMilliseconds());
    return impl.pipelines.emplace(record);
}

PipelineHandle Device::createComputePipeline(const ComputePipelineDesc& desc)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const std::string_view name = desc.debugName;
    const std::optional<std::vector<u32>> words = spirvWords(desc.shader, name);
    if (!words.has_value() || !checkEntryPoint(*words, kExecutionModelGLCompute, desc.entryPoint, name))
    {
        return {};
    }
    const VkShaderModule module = createShaderModule(impl.device.device, *words);
    if (module == VK_NULL_HANDLE)
    {
        return {};
    }

    VkComputePipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    info.stage.module = module;
    info.stage.pName = desc.entryPoint.c_str();
    info.layout = impl.pipelineLayout;

    PipelineRecord record;
    record.bindPoint = VK_PIPELINE_BIND_POINT_COMPUTE;
    const Stopwatch stopwatch;
    const VkResult created =
        vkCreateComputePipelines(impl.device.device, impl.pipelineCache, 1, &info, nullptr, &record.pipeline);
    vkDestroyShaderModule(impl.device.device, module, nullptr);
    if (!succeeded(created, "vkCreateComputePipelines"))
    {
        logError("Cannot create pipeline '{}'", name);
        return {};
    }
    impl.setDebugName(VK_OBJECT_TYPE_PIPELINE, std::bit_cast<u64>(record.pipeline), name);
    logDebug("Pipeline '{}' created in {:.1f} ms", name, stopwatch.elapsedMilliseconds());
    return impl.pipelines.emplace(record);
}

void Device::destroyPipeline(PipelineHandle pipeline)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const PipelineRecord* record = impl.pipelines.get(pipeline);
    if (record == nullptr)
    {
        return;
    }
    PendingDestruction objects;
    objects.pipeline = record->pipeline;
    impl.pipelines.remove(pipeline);
    impl.releaseLater(objects);
}

bool Device::isAlive(PipelineHandle pipeline) const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->pipelines.contains(pipeline);
}

} // namespace kay::rhi

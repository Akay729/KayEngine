// SPDX-License-Identifier: MIT
// Graphics and compute pipelines, created from the SPIR-V the build writes and rebuilt when it changes
// (reloadShaders), and the pipeline cache kept on disk between runs. See DeviceImpl.h for the state.
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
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
    if (desc.samples != 1 && desc.samples != 2 && desc.samples != 4 && desc.samples != 8)
    {
        logError("Cannot create pipeline '{}': {} samples, it can have 1, 2, 4 or 8", name, desc.samples);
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

// 64-bit FNV-1a of the bytes: enough to tell whether a shader file has changed since its pipeline was built.
[[nodiscard]] u64 hashBytes(std::span<const std::byte> bytes)
{
    constexpr u64 kOffsetBasis = 0xcbf29ce484222325ull;
    constexpr u64 kPrime = 0x100000001b3ull;
    u64 hash = kOffsetBasis;
    for (const std::byte byte : bytes)
    {
        hash ^= std::to_integer<u64>(byte);
        hash *= kPrime;
    }
    return hash;
}

// What a record keeps for reloadShaders: null when the pipeline has no shader file. The caller's SPIR-V may
// be freed once the pipeline exists, so the copy of the desc has none: reloads read the file.
[[nodiscard]] std::unique_ptr<PipelineSource> makeSource(const GraphicsPipelineDesc& desc)
{
    if (desc.shaderPath.empty())
    {
        return nullptr;
    }
    KAY_ASSERT_MSG(desc.vertexShader.empty() == desc.vertexShaderPath.empty(),
                   "GraphicsPipelineDesc: with shaderPath, vertexShader needs vertexShaderPath");
    auto source = std::make_unique<PipelineSource>();
    source->graphics = desc;
    source->graphics.shader = {};
    source->graphics.vertexShader = {};
    source->shaderHash = hashBytes(desc.shader);
    source->vertexShaderHash = desc.vertexShader.empty() ? 0 : hashBytes(desc.vertexShader);
    return source;
}

[[nodiscard]] std::unique_ptr<PipelineSource> makeSource(const ComputePipelineDesc& desc)
{
    if (desc.shaderPath.empty())
    {
        return nullptr;
    }
    auto source = std::make_unique<PipelineSource>();
    source->compute = desc;
    source->compute.shader = {};
    source->shaderHash = hashBytes(desc.shader);
    return source;
}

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
        std::error_code error;
        if (!data.empty() && !isCompatibleCache(data, device.physical_device.properties))
        {
            // Seen with llvmpipe of Mesa 26.2.5: 20 bytes, shorter than the header they announce. Reading it
            // back would only be rejected at every start, so it is not saved, and an older file goes too.
            logInfo("The driver returned an incomplete pipeline cache ({} bytes): it is not saved, so the "
                    "pipelines are compiled again at every start",
                    data.size());
            std::filesystem::remove(pipelineCachePath, error);
            data.clear();
        }
        std::filesystem::create_directories(pipelineCachePath.parent_path(), error);
        // replaceBinaryFile: an interrupted write never leaves a damaged cache behind.
        if (!data.empty() && replaceBinaryFile(pipelineCachePath, data))
        {
            logDebug("Pipeline cache saved to {} ({:.0f} KiB)", toUtf8String(pipelineCachePath),
                     static_cast<f64>(data.size()) / kBytesPerKiB);
        }
    }
    vkDestroyPipelineCache(device.device, pipelineCache, nullptr);
    pipelineCache = VK_NULL_HANDLE;
}

VkPipeline Device::Impl::buildPipeline(const GraphicsPipelineDesc& desc, std::span<const std::byte> shader,
                                       std::span<const std::byte> vertexShader)
{
    KAY_PROFILE_ZONE("Build graphics pipeline");
    const std::string_view name = desc.debugName;
    if (!checkTargets(desc))
    {
        return VK_NULL_HANDLE;
    }
    const std::optional<std::vector<u32>> words = spirvWords(shader, name);
    if (!words.has_value())
    {
        return VK_NULL_HANDLE;
    }
    std::optional<std::vector<u32>> vertexWords;
    if (!vertexShader.empty())
    {
        vertexWords = spirvWords(vertexShader, name);
        if (!vertexWords.has_value())
        {
            return VK_NULL_HANDLE;
        }
    }
    if (!checkEntryPoint(vertexWords ? *vertexWords : *words, kExecutionModelVertex, desc.vertexEntryPoint,
                         name))
    {
        return VK_NULL_HANDLE;
    }
    const bool hasFragment = !desc.fragmentEntryPoint.empty();
    if (hasFragment && !checkEntryPoint(*words, kExecutionModelFragment, desc.fragmentEntryPoint, name))
    {
        return VK_NULL_HANDLE;
    }
    const VkShaderModule module = createShaderModule(device.device, *words);
    if (module == VK_NULL_HANDLE)
    {
        return VK_NULL_HANDLE;
    }
    const VkShaderModule vertexModule =
        vertexWords ? createShaderModule(device.device, *vertexWords) : module;
    if (vertexModule == VK_NULL_HANDLE)
    {
        vkDestroyShaderModule(device.device, module, nullptr);
        return VK_NULL_HANDLE;
    }

    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = desc.vertexEntryPoint.c_str();
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = module;
    stages[1].pName = desc.fragmentEntryPoint.c_str();

    const auto colorCount = static_cast<u32>(desc.colorFormats.size());
    std::array<VkFormat, kMaxColorTargets> colorFormats{};
    for (u32 i = 0; i < colorCount; ++i)
    {
        colorFormats[i] = toVkFormat(desc.colorFormats[i]);
    }
    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = colorCount;
    rendering.pColorAttachmentFormats = colorFormats.data();
    rendering.depthAttachmentFormat = toVkFormat(desc.depthFormat);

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
    // The amount is dynamic state, set by CommandList::setDepthBias.
    rasterization.depthBiasEnable = desc.depthBias ? VK_TRUE : VK_FALSE;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = static_cast<VkSampleCountFlagBits>(desc.samples);
    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = desc.depthTest ? VK_TRUE : VK_FALSE;
    depthStencil.depthWriteEnable = desc.depthWrite ? VK_TRUE : VK_FALSE;
    depthStencil.depthCompareOp = desc.depthTest ? toVkCompareOp(desc.depthCompare) : VK_COMPARE_OP_ALWAYS;
    std::array<VkPipelineColorBlendAttachmentState, kMaxColorTargets> blendAttachments{};
    for (usize target = 0; target < kMaxColorTargets; ++target)
    {
        VkPipelineColorBlendAttachmentState& attachment = blendAttachments[target];
        const bool kept = (desc.keptColorTargets >> target & 1u) != 0;
        attachment.colorWriteMask = kept ? 0u
                                         : VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                               VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        switch (desc.blend)
        {
            case BlendMode::Opaque:
                break;
            case BlendMode::Alpha:
                attachment.blendEnable = VK_TRUE;
                attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                attachment.colorBlendOp = VK_BLEND_OP_ADD;
                attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                attachment.alphaBlendOp = VK_BLEND_OP_ADD;
                break;
            case BlendMode::Premultiplied:
                attachment.blendEnable = VK_TRUE;
                attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                attachment.colorBlendOp = VK_BLEND_OP_ADD;
                attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                attachment.alphaBlendOp = VK_BLEND_OP_ADD;
                break;
            case BlendMode::Additive:
                attachment.blendEnable = VK_TRUE;
                attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.colorBlendOp = VK_BLEND_OP_ADD;
                attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.alphaBlendOp = VK_BLEND_OP_ADD;
                break;
        }
    }
    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.attachmentCount = colorCount;
    colorBlend.pAttachments = blendAttachments.data();
    constexpr std::array<VkDynamicState, 3> kDynamicStates = {
        VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    // The depth bias is dynamic only in pipelines that use it.
    dynamicState.dynamicStateCount = desc.depthBias ? 3u : 2u;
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
    info.layout = pipelineLayout;

    const Stopwatch stopwatch;
    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult created =
        vkCreateGraphicsPipelines(device.device, pipelineCache, 1, &info, nullptr, &pipeline);
    vkDestroyShaderModule(device.device, module, nullptr);
    if (vertexModule != module)
    {
        vkDestroyShaderModule(device.device, vertexModule, nullptr);
    }
    if (!succeeded(created, "vkCreateGraphicsPipelines"))
    {
        logError("Cannot create pipeline '{}'", name);
        return VK_NULL_HANDLE;
    }
    setDebugName(VK_OBJECT_TYPE_PIPELINE, std::bit_cast<u64>(pipeline), name);
    logDebug("Pipeline '{}' created in {:.1f} ms", name, stopwatch.elapsedMilliseconds());
    return pipeline;
}

VkPipeline Device::Impl::buildPipeline(const ComputePipelineDesc& desc, std::span<const std::byte> shader)
{
    KAY_PROFILE_ZONE("Build compute pipeline");
    const std::string_view name = desc.debugName;
    const std::optional<std::vector<u32>> words = spirvWords(shader, name);
    if (!words.has_value() || !checkEntryPoint(*words, kExecutionModelGLCompute, desc.entryPoint, name))
    {
        return VK_NULL_HANDLE;
    }
    const VkShaderModule module = createShaderModule(device.device, *words);
    if (module == VK_NULL_HANDLE)
    {
        return VK_NULL_HANDLE;
    }

    VkComputePipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    info.stage.module = module;
    info.stage.pName = desc.entryPoint.c_str();
    info.layout = pipelineLayout;

    const Stopwatch stopwatch;
    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult created =
        vkCreateComputePipelines(device.device, pipelineCache, 1, &info, nullptr, &pipeline);
    vkDestroyShaderModule(device.device, module, nullptr);
    if (!succeeded(created, "vkCreateComputePipelines"))
    {
        logError("Cannot create pipeline '{}'", name);
        return VK_NULL_HANDLE;
    }
    setDebugName(VK_OBJECT_TYPE_PIPELINE, std::bit_cast<u64>(pipeline), name);
    logDebug("Pipeline '{}' created in {:.1f} ms", name, stopwatch.elapsedMilliseconds());
    return pipeline;
}

PipelineHandle Device::createGraphicsPipeline(const GraphicsPipelineDesc& desc)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    PipelineRecord record;
    record.pipeline = impl.buildPipeline(desc, desc.shader, desc.vertexShader);
    if (record.pipeline == VK_NULL_HANDLE)
    {
        return {};
    }
    record.bindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    record.colorCount = static_cast<u32>(desc.colorFormats.size());
    for (u32 i = 0; i < record.colorCount; ++i)
    {
        record.colorFormats[i] = toVkFormat(desc.colorFormats[i]);
    }
    record.depthFormat = toVkFormat(desc.depthFormat);
    record.samples = desc.samples;
    record.depthBias = desc.depthBias;
    record.source = makeSource(desc);
    return impl.pipelines.emplace(std::move(record));
}

PipelineHandle Device::createComputePipeline(const ComputePipelineDesc& desc)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    PipelineRecord record;
    record.pipeline = impl.buildPipeline(desc, desc.shader);
    if (record.pipeline == VK_NULL_HANDLE)
    {
        return {};
    }
    record.bindPoint = VK_PIPELINE_BIND_POINT_COMPUTE;
    record.source = makeSource(desc);
    return impl.pipelines.emplace(std::move(record));
}

ShaderReloadResult Device::reloadShaders()
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(!impl.frameInProgress && !impl.insideSubmitImmediate,
                   "reloadShaders: not while commands are recorded");
    const Stopwatch stopwatch;
    ShaderReloadResult result;
    // Each file is read once, however many pipelines come from it; nullopt when it cannot be read.
    std::map<std::filesystem::path, std::optional<std::vector<std::byte>>> files;
    const auto read =
        [&files](const std::filesystem::path& path) -> const std::optional<std::vector<std::byte>>&
    {
        const auto [file, firstRead] = files.try_emplace(path);
        if (firstRead)
        {
            file->second = readBinaryFile(path); // logs why it fails
        }
        return file->second;
    };
    impl.pipelines.forEach(
        [&impl, &result, &read](PipelineHandle, PipelineRecord& record)
        {
            if (record.source == nullptr)
            {
                return;
            }
            PipelineSource& source = *record.source;
            const bool graphics = record.bindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS;
            const std::filesystem::path& path =
                graphics ? source.graphics.shaderPath : source.compute.shaderPath;
            const std::string_view name = graphics ? source.graphics.debugName : source.compute.debugName;
            ++result.checked;

            const std::optional<std::vector<std::byte>>& file = read(path);
            if (!file.has_value())
            {
                logError("Pipeline '{}' keeps its shader: {} cannot be read", name, toUtf8String(path));
                ++result.failed;
                return;
            }
            const std::span<const std::byte> spirv = *file;
            const u64 hash = hashBytes(spirv);
            // The vertex shader, when it has a file of its own.
            std::span<const std::byte> vertexSpirv;
            u64 vertexHash = 0;
            if (graphics && !source.graphics.vertexShaderPath.empty())
            {
                const std::filesystem::path& vertexPath = source.graphics.vertexShaderPath;
                const std::optional<std::vector<std::byte>>& vertexFile = read(vertexPath);
                if (!vertexFile.has_value())
                {
                    logError("Pipeline '{}' keeps its shader: {} cannot be read", name,
                             toUtf8String(vertexPath));
                    ++result.failed;
                    return;
                }
                vertexSpirv = *vertexFile;
                vertexHash = hashBytes(vertexSpirv);
            }
            if (hash == source.shaderHash && vertexHash == source.vertexShaderHash)
            {
                return;
            }
            const VkPipeline pipeline = graphics ? impl.buildPipeline(source.graphics, spirv, vertexSpirv)
                                                 : impl.buildPipeline(source.compute, spirv);
            if (pipeline == VK_NULL_HANDLE)
            {
                logError("Pipeline '{}' keeps its shader: the new {} does not make a pipeline (see above)",
                         name, toUtf8String(path));
                ++result.failed;
                return;
            }
            // The frames in flight may still run the old pipeline: it goes when they have finished.
            PendingDestruction old;
            old.pipeline = std::exchange(record.pipeline, pipeline);
            impl.releaseLater(old);
            source.shaderHash = hash;
            source.vertexShaderHash = vertexHash;
            ++result.reloaded;
            logInfo("Pipeline '{}' reloaded from {}", name, toUtf8String(path));
        });
    logDebug("Shader reload: {} pipelines checked, {} reloaded, {} failed, in {:.1f} ms", result.checked,
             result.reloaded, result.failed, stopwatch.elapsedMilliseconds());
    return result;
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

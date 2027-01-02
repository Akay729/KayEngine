// SPDX-License-Identifier: MIT
#include "kay/render/SmaaPass.h"

#include <optional>
#include <string>
#include <utility>

#include <AreaTex.h>
#include <SearchTex.h>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/rhi/CommandList.h"

namespace kay::render
{
namespace
{

constexpr rhi::Format kEdgesFormat = rhi::Format::Rg8Unorm;
constexpr rhi::Format kWeightsFormat = rhi::Format::Rgba8Unorm;

// What a quality stands for: the presets of the reference.
[[nodiscard]] SmaaPushConstants constantsOf(SmaaQuality quality)
{
    SmaaPushConstants constants;
    switch (quality)
    {
        case SmaaQuality::Low:
            constants.threshold = 0.15f;
            constants.maxSearchSteps = 4;
            constants.maxDiagonalSteps = 0;
            constants.cornerRounding = 100.0f;
            return constants;
        case SmaaQuality::Medium:
            constants.threshold = 0.1f;
            constants.maxSearchSteps = 8;
            constants.maxDiagonalSteps = 0;
            constants.cornerRounding = 100.0f;
            return constants;
        case SmaaQuality::High:
            constants.threshold = 0.1f;
            constants.maxSearchSteps = 16;
            constants.maxDiagonalSteps = 8;
            constants.cornerRounding = 25.0f;
            return constants;
        case SmaaQuality::Ultra:
            constants.threshold = 0.05f;
            constants.maxSearchSteps = 32;
            constants.maxDiagonalSteps = 16;
            constants.cornerRounding = 25.0f;
            return constants;
    }
    KAY_UNREACHABLE();
    return constants;
}

void setSize(SmaaPushConstants& constants, platform::Extent2D size)
{
    KAY_ASSERT(size.width > 0 && size.height > 0);
    constants.size = {static_cast<f32>(size.width), static_cast<f32>(size.height)};
    constants.texelSize = {1.0f / constants.size[0], 1.0f / constants.size[1]};
}

// A table of the reference; invalid (logged) on failure.
[[nodiscard]] rhi::TextureHandle createTable(rhi::Device& device, u32 width, u32 height, rhi::Format format,
                                             std::span<const unsigned char> bytes, std::string name)
{
    rhi::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = format;
    desc.usage = rhi::TextureUsage::Sampled;
    desc.debugName = std::move(name);
    const rhi::TextureHandle texture = device.createTexture(desc);
    if (texture && !device.uploadTexture(texture, 0, std::as_bytes(bytes)))
    {
        device.destroyTexture(texture);
        return {};
    }
    return texture;
}

} // namespace

std::optional<SmaaPass> SmaaPass::create(rhi::Device& device, const SmaaPassDesc& desc)
{
    SmaaPass pass(device); // its destructor destroys what there is when something fails
    pass.m_extraUsage = desc.extraUsage;
    const auto createPipeline = [&](std::string_view name, std::string_view entry, rhi::Format format)
    {
        rhi::GraphicsPipelineDesc pipelineDesc;
        pipelineDesc.shader = desc.shader;
        pipelineDesc.shaderPath = desc.shaderPath;
        pipelineDesc.vertexEntryPoint = std::string("vs").append(entry);
        pipelineDesc.fragmentEntryPoint = std::string("ps").append(entry);
        pipelineDesc.colorFormats = {format};
        pipelineDesc.cullMode = rhi::CullMode::None;
        pipelineDesc.debugName = name;
        return device.createGraphicsPipeline(pipelineDesc);
    };
    pass.m_edgesPipeline = createPipeline(kEdgesName, "Edges", kEdgesFormat);
    pass.m_weightsPipeline = createPipeline(kWeightsName, "Weights", kWeightsFormat);
    bool succeeded = pass.m_edgesPipeline && pass.m_weightsPipeline;
    KAY_ASSERT_MSG(desc.outputFormats[0] != rhi::Format::Undefined, "SmaaPassDesc: no output format");
    for (usize i = 0; i < desc.outputFormats.size(); ++i)
    {
        if (desc.outputFormats[i] != rhi::Format::Undefined)
        {
            pass.m_blendPipelines[i] = createPipeline(kName, "Blend", desc.outputFormats[i]);
            succeeded = succeeded && pass.m_blendPipelines[i];
        }
    }
    pass.m_areaTexture =
        createTable(device, AREATEX_WIDTH, AREATEX_HEIGHT, rhi::Format::Rg8Unorm, areaTexBytes, "SMAA areas");
    pass.m_searchTexture = createTable(device, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, rhi::Format::R8Unorm,
                                       searchTexBytes, "SMAA search");
    if (!succeeded || !pass.m_areaTexture || !pass.m_searchTexture)
    {
        return std::nullopt; // the device has logged why
    }
    return pass;
}

void SmaaPass::destroy()
{
    if (m_device == nullptr)
    {
        return;
    }
    // Invalid handles are ignored.
    m_device->destroyPipeline(m_edgesPipeline);
    m_device->destroyPipeline(m_weightsPipeline);
    for (const rhi::PipelineHandle pipeline : m_blendPipelines)
    {
        m_device->destroyPipeline(pipeline);
    }
    m_device->destroyTexture(m_areaTexture);
    m_device->destroyTexture(m_searchTexture);
}

SmaaPass::~SmaaPass()
{
    destroy();
}

SmaaPass::SmaaPass(SmaaPass&& other) noexcept
    : m_device(std::exchange(other.m_device, nullptr)), m_extraUsage(other.m_extraUsage),
      m_edgesPipeline(other.m_edgesPipeline), m_weightsPipeline(other.m_weightsPipeline),
      m_blendPipelines(other.m_blendPipelines), m_areaTexture(other.m_areaTexture),
      m_searchTexture(other.m_searchTexture)
{
}

SmaaPass& SmaaPass::operator=(SmaaPass&& other) noexcept
{
    if (this != &other)
    {
        destroy();
        m_device = std::exchange(other.m_device, nullptr);
        m_extraUsage = other.m_extraUsage;
        m_edgesPipeline = other.m_edgesPipeline;
        m_weightsPipeline = other.m_weightsPipeline;
        m_blendPipelines = other.m_blendPipelines;
        m_areaTexture = other.m_areaTexture;
        m_searchTexture = other.m_searchTexture;
    }
    return *this;
}

SmaaTargets SmaaPass::addWeightPasses(RenderGraph& graph, GraphTexture source, platform::Extent2D size,
                                      const SmaaSettings& settings) const
{
    KAY_ASSERT_MSG(m_device != nullptr, "SmaaPass::addWeightPasses on a moved-from pass");
    SmaaPushConstants constants = constantsOf(settings.quality);
    setSize(constants, size);
    SmaaTargets targets;
    targets.edges = graph.createTexture(
        TransientTextureDesc{size.width, size.height, kEdgesFormat, m_extraUsage, "SMAA edges", 1});
    targets.weights = graph.createTexture(
        TransientTextureDesc{size.width, size.height, kWeightsFormat, m_extraUsage, "SMAA weights", 1});
    graph.addPass(kEdgesName)
        .read(source)
        .colorAttachment(targets.edges, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .execute(
            [device = m_device, &graph, source, constants,
             pipeline = m_edgesPipeline](rhi::CommandList& commands) mutable
            {
                constants.sourceTexture = device->textureIndex(graph.texture(source));
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    constants.areaTexture = m_device->textureIndex(m_areaTexture);
    constants.searchTexture = m_device->textureIndex(m_searchTexture);
    graph.addPass(kWeightsName)
        .read(targets.edges)
        .colorAttachment(targets.weights, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, edges = targets.edges, constants,
             pipeline = m_weightsPipeline](rhi::CommandList& commands) mutable
            {
                constants.sourceTexture = device->textureIndex(graph.texture(edges));
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    return targets;
}

void SmaaPass::addBlendPass(RenderGraph& graph, GraphTexture source, const SmaaTargets& targets,
                            platform::Extent2D size, GraphTexture output, u32 format, GraphTexture overlay,
                            std::string_view name) const
{
    KAY_ASSERT_MSG(m_device != nullptr, "SmaaPass::addBlendPass on a moved-from pass");
    KAY_ASSERT_MSG(format < m_blendPipelines.size() && m_blendPipelines[format],
                   "SmaaPass::addBlendPass: SmaaPassDesc::outputFormats has no such format");
    SmaaPushConstants constants;
    setSize(constants, size);
    // Every pixel of the output is written: its old contents are not needed.
    PassBuilder pass = graph.addPass(name);
    pass.read(source).read(targets.weights);
    if (overlay.isValid())
    {
        pass.read(overlay);
    }
    pass.colorAttachment(output, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, source, weights = targets.weights, overlay, constants,
             pipeline = m_blendPipelines[format]](rhi::CommandList& commands) mutable
            {
                constants.sourceTexture = device->textureIndex(graph.texture(source));
                constants.secondTexture = device->textureIndex(graph.texture(weights));
                if (overlay.isValid())
                {
                    constants.overlayTexture = device->textureIndex(graph.texture(overlay));
                    constants.overlayPart = graph.usedPart(overlay);
                }
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
}

} // namespace kay::render

// SPDX-License-Identifier: MIT
#include "kay/render/Sgsr2Upscaler.h"

#include <algorithm>
#include <limits>
#include <string>
#include <utility>

#include "GpuTypes.h"
#include "HistoryFromClip.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/rhi/CommandList.h"

namespace kay::render
{

std::optional<Sgsr2Upscaler> Sgsr2Upscaler::create(rhi::Device& device, const Sgsr2UpscalerDesc& desc)
{
    Sgsr2Upscaler upscaler(device);
    upscaler.m_extraUsage = desc.extraUsage;
    rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.entryPoint = "csConvert";
    pipelineDesc.debugName = kPassNames[0];
    upscaler.m_convertPipeline = device.createComputePipeline(pipelineDesc);
    pipelineDesc.entryPoint = "csUpscale";
    pipelineDesc.debugName = kPassNames[1];
    upscaler.m_upscalePipeline = device.createComputePipeline(pipelineDesc);
    if (!upscaler.m_convertPipeline || !upscaler.m_upscalePipeline)
    {
        return std::nullopt; // the device has logged why
    }
    return upscaler;
}

void Sgsr2Upscaler::destroyHistory()
{
    for (rhi::TextureHandle& texture : m_history)
    {
        m_device->destroyTexture(texture); // an invalid handle is ignored
        texture = {};
    }
    m_size = {0, 0};
}

void Sgsr2Upscaler::destroy()
{
    if (m_device != nullptr)
    {
        destroyHistory();
        m_device->destroyPipeline(m_convertPipeline);
        m_device->destroyPipeline(m_upscalePipeline);
        m_convertPipeline = {};
        m_upscalePipeline = {};
    }
}

Sgsr2Upscaler::~Sgsr2Upscaler()
{
    destroy();
}

Sgsr2Upscaler::Sgsr2Upscaler(Sgsr2Upscaler&& other) noexcept
    : m_device(std::exchange(other.m_device, nullptr)), m_convertPipeline(other.m_convertPipeline),
      m_upscalePipeline(other.m_upscalePipeline), m_extraUsage(other.m_extraUsage),
      m_history(other.m_history), m_size(other.m_size), m_read(other.m_read), m_frames(other.m_frames)
{
}

Sgsr2Upscaler& Sgsr2Upscaler::operator=(Sgsr2Upscaler&& other) noexcept
{
    if (this != &other)
    {
        destroy();
        m_device = std::exchange(other.m_device, nullptr);
        m_convertPipeline = other.m_convertPipeline;
        m_upscalePipeline = other.m_upscalePipeline;
        m_extraUsage = other.m_extraUsage;
        m_history = other.m_history;
        m_size = other.m_size;
        m_read = other.m_read;
        m_frames = other.m_frames;
    }
    return *this;
}

bool Sgsr2Upscaler::createHistory(platform::Extent2D size)
{
    destroyHistory();
    rhi::TextureDesc desc;
    desc.width = size.width;
    desc.height = size.height;
    desc.format = kHistoryFormat;
    desc.usage = rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled | m_extraUsage;
    for (u32 i = 0; i < 2; ++i)
    {
        desc.debugName = "SGSR history " + std::to_string(i);
        m_history[i] = m_device->createTexture(desc);
        if (!m_history[i])
        {
            logError("SGSR: cannot create the history of {}x{} pixels", size.width, size.height);
            destroyHistory();
            return false;
        }
    }
    m_size = size;
    m_read = 0;
    return true;
}

void Sgsr2Upscaler::reset()
{
    m_frames = 0;
}

u32 Sgsr2Upscaler::historyFrames() const
{
    return m_frames;
}

GraphTexture Sgsr2Upscaler::addPass(RenderGraph& graph, const UpscalerParams& params)
{
    KAY_ASSERT_MSG(m_device != nullptr, "Sgsr2Upscaler::addPass on a moved-from upscaler");
    KAY_ASSERT_MSG(params.current.isValid() && params.velocity.isValid() && params.depth.isValid(),
                   "Sgsr2Upscaler::addPass needs hdr, the velocity and the depth");
    const platform::Extent2D size = params.size;
    const platform::Extent2D outputSize =
        params.outputSize == platform::Extent2D{} ? size : params.outputSize;
    KAY_ASSERT_MSG(outputSize.width >= size.width && outputSize.height >= size.height,
                   "Sgsr2Upscaler::addPass from {}x{} pixels to fewer, {}x{}", size.width, size.height,
                   outputSize.width, outputSize.height);
    if (outputSize != m_size || params.resetHistory)
    {
        m_frames = 0;
    }
    if (outputSize != m_size && !createHistory(outputSize))
    {
        return {};
    }
    m_frames = std::min(m_frames + 1, std::numeric_limits<u32>::max() - 1);
    const bool hasHistory = m_frames > 1;
    const u32 write = m_read ^ 1u;

    Sgsr2PushConstants constants;
    constants.frame = params.frameConstants;
    constants.outputSize = {outputSize.width, outputSize.height};
    constants.exposure = params.exposure;
    constants.tanHalfView = params.tanHalfView.x;
    constants.hasHistory = hasHistory ? 1 : 0;
    if (params.previousClipFromClip)
    {
        constants.historyFromClip = historyFromClip(*params.previousClipFromClip, params.jitter, size);
        constants.cameraMoved = 1;
    }

    TransientTextureDesc desc;
    desc.width = size.width;
    desc.height = size.height;
    const platform::Extent2D reserved = graph.reservedSize(params.current);
    desc.reservedWidth = reserved.width;
    desc.reservedHeight = reserved.height;
    desc.format = rhi::Format::Rgba16Float;
    desc.debugName = "SGSR colors";
    const GraphTexture color = graph.createTexture(desc);
    desc.debugName = "SGSR motion";
    const GraphTexture motion = graph.createTexture(desc);

    PassBuilder convert = graph.addPass(kPassNames[0]);
    convert.read(params.current).read(params.velocity).read(params.depth).write(color).write(motion);
    convert.execute(
        [device = m_device, &graph, constants, params, color, motion, size,
         pipeline = m_convertPipeline](rhi::CommandList& commands) mutable
        {
            constants.currentTexture = device->textureIndex(graph.texture(params.current));
            constants.velocityTexture = device->textureIndex(graph.texture(params.velocity));
            constants.depthTexture = device->textureIndex(graph.texture(params.depth));
            constants.colorTexture = device->textureIndex(graph.texture(color));
            constants.motionTexture = device->textureIndex(graph.texture(motion));
            commands.bindPipeline(pipeline);
            commands.pushConstants(constants);
            commands.dispatch((size.width + kGroupSize - 1) / kGroupSize,
                              (size.height + kGroupSize - 1) / kGroupSize);
        });

    // The image written in this frame comes back as the history of the next one: the graph leaves it, like
    // the history, readable by shaders.
    const GraphTexture output =
        graph.importTexture(m_history[write], rhi::TextureState::ShaderRead, "SGSR image");
    GraphTexture history;
    PassBuilder upscale = graph.addPass(kPassNames[1]);
    upscale.read(color).read(motion).write(output);
    if (hasHistory)
    {
        history = graph.importTexture(m_history[m_read], rhi::TextureState::ShaderRead, "SGSR history");
        upscale.read(history);
    }
    if (params.reactive)
    {
        upscale.read(params.reactive);
    }
    upscale.execute(
        [device = m_device, &graph, constants, reactive = params.reactive, color, motion, history, output,
         outputSize, pipeline = m_upscalePipeline](rhi::CommandList& commands) mutable
        {
            constants.colorTexture = device->textureIndex(graph.texture(color));
            constants.motionTexture = device->textureIndex(graph.texture(motion));
            constants.outputTexture = device->textureIndex(graph.texture(output));
            if (history)
            {
                constants.historyTexture = device->textureIndex(graph.texture(history));
            }
            if (reactive)
            {
                constants.reactiveTexture = device->textureIndex(graph.texture(reactive));
            }
            commands.bindPipeline(pipeline);
            commands.pushConstants(constants);
            commands.dispatch((outputSize.width + kGroupSize - 1) / kGroupSize,
                              (outputSize.height + kGroupSize - 1) / kGroupSize);
        });
    m_read = write;
    return output;
}

} // namespace kay::render

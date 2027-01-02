// SPDX-License-Identifier: MIT
#include "kay/render/TaaPass.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/rhi/CommandList.h"

namespace kay::render
{

namespace
{

// The weights of one axis: the neighbors at -1, 0 and 1 were drawn at their centers moved by `jitter`, which
// moves the image. Normalized to a sum of 1, so the products of two axes add up to 1 too.
std::array<f32, 3> filterAxis(f32 jitter)
{
    std::array<f32, 3> weights{};
    f32 sum = 0.0f;
    for (usize i = 0; i < weights.size(); ++i)
    {
        const f32 distance = static_cast<f32>(i) - 1.0f - jitter;
        weights[i] = std::exp(-TaaPass::kFilterSharpness * distance * distance);
        sum += weights[i];
    }
    for (f32& weight : weights)
    {
        weight /= sum;
    }
    return weights;
}

} // namespace

TaaFilterWeights taaFilterWeights(math::Vec2 jitter)
{
    return TaaFilterWeights{filterAxis(jitter.x), filterAxis(jitter.y)};
}

std::optional<TaaPass> TaaPass::create(rhi::Device& device, const TaaPassDesc& desc)
{
    rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.debugName = kName;
    const rhi::PipelineHandle pipeline = device.createComputePipeline(pipelineDesc);
    pipelineDesc.entryPoint = "csUpscale";
    pipelineDesc.debugName = "TAA, to a larger image";
    const rhi::PipelineHandle upscalePipeline = device.createComputePipeline(pipelineDesc);
    if (!pipeline || !upscalePipeline)
    {
        device.destroyPipeline(pipeline); // invalid handles are ignored
        device.destroyPipeline(upscalePipeline);
        return std::nullopt; // the device has logged why
    }
    return TaaPass(device, pipeline, upscalePipeline, desc.extraUsage);
}

TaaPass::TaaPass(rhi::Device& device, rhi::PipelineHandle pipeline, rhi::PipelineHandle upscalePipeline,
                 rhi::TextureUsage extraUsage)
    : m_device(&device), m_pipeline(pipeline), m_upscalePipeline(upscalePipeline), m_extraUsage(extraUsage)
{
}

void TaaPass::destroyHistory()
{
    for (rhi::TextureHandle& texture : m_history)
    {
        m_device->destroyTexture(texture); // an invalid handle is ignored
        texture = {};
    }
    m_size = {0, 0};
}

void TaaPass::destroy()
{
    if (m_pipeline)
    {
        destroyHistory();
        m_device->destroyPipeline(m_pipeline);
        m_device->destroyPipeline(m_upscalePipeline);
        m_pipeline = {};
        m_upscalePipeline = {};
    }
}

TaaPass::~TaaPass()
{
    destroy();
}

TaaPass::TaaPass(TaaPass&& other) noexcept
    : m_device(other.m_device), m_pipeline(std::exchange(other.m_pipeline, rhi::PipelineHandle{})),
      m_upscalePipeline(std::exchange(other.m_upscalePipeline, rhi::PipelineHandle{})),
      m_extraUsage(other.m_extraUsage), m_history(std::exchange(other.m_history, {})),
      m_size(std::exchange(other.m_size, {0, 0})), m_read(other.m_read),
      m_frames(std::exchange(other.m_frames, 0))
{
}

TaaPass& TaaPass::operator=(TaaPass&& other) noexcept
{
    if (this != &other)
    {
        destroy();
        m_device = other.m_device;
        m_pipeline = std::exchange(other.m_pipeline, rhi::PipelineHandle{});
        m_upscalePipeline = std::exchange(other.m_upscalePipeline, rhi::PipelineHandle{});
        m_extraUsage = other.m_extraUsage;
        m_history = std::exchange(other.m_history, {});
        m_size = std::exchange(other.m_size, {0, 0});
        m_read = other.m_read;
        m_frames = std::exchange(other.m_frames, 0);
    }
    return *this;
}

bool TaaPass::createHistory(platform::Extent2D size)
{
    destroyHistory();
    rhi::TextureDesc desc;
    desc.width = size.width;
    desc.height = size.height;
    desc.format = kHistoryFormat;
    desc.usage = rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled | m_extraUsage;
    for (u32 i = 0; i < 2; ++i)
    {
        desc.debugName = "TAA history " + std::to_string(i);
        m_history[i] = m_device->createTexture(desc);
        if (!m_history[i])
        {
            logError("TAA: cannot create the history of {}x{} pixels", size.width, size.height);
            destroyHistory();
            return false;
        }
    }
    m_size = size;
    m_read = 0;
    return true;
}

void TaaPass::reset()
{
    m_frames = 0;
}

u32 TaaPass::historyFrames() const
{
    return m_frames;
}

GraphTexture TaaPass::addPass(RenderGraph& graph, const TaaParams& params)
{
    KAY_ASSERT_MSG(m_pipeline, "TaaPass::addPass on a moved-from pass");
    KAY_ASSERT_MSG(params.current.isValid() && params.velocity.isValid() && params.depth.isValid(),
                   "TaaPass::addPass needs hdr, the velocity and the depth");
    const platform::Extent2D outputSize =
        params.outputSize == platform::Extent2D{} ? params.size : params.outputSize;
    KAY_ASSERT_MSG(outputSize.width >= params.size.width && outputSize.height >= params.size.height,
                   "TaaPass::addPass from {}x{} pixels to fewer, {}x{}", params.size.width,
                   params.size.height, outputSize.width, outputSize.height);
    const bool upscales = outputSize != params.size;
    if (outputSize != m_size || !m_history[0])
    {
        // A new size: the history starts over. The new images are not in a state yet; the first frame does
        // not read the history, and its writing gives the image one.
        if (!createHistory(outputSize))
        {
            m_frames = 0;
            return {};
        }
        m_frames = 0;
    }
    if (params.resetHistory)
    {
        m_frames = 0;
    }
    m_frames = std::min(m_frames + 1, std::numeric_limits<u32>::max() - 1);
    const bool hasHistory = m_frames > 1;
    const u32 write = m_read ^ 1u;

    TaaPushConstants constants;
    constants.frame = params.frameConstants;
    constants.exposure = params.exposure;
    // The first frames are averaged evenly, then each one counts kCurrentWeight: the image converges fast
    // after a start and stays steady afterwards.
    constants.currentWeight = std::max(1.0f / static_cast<f32>(m_frames), kCurrentWeight);
    // The shader takes the nine products, which spare it a multiplication per neighbor.
    const TaaFilterWeights filter = taaFilterWeights(params.jitter);
    for (usize y = 0; y < 3; ++y)
    {
        for (usize x = 0; x < 3; ++x)
        {
            constants.filterWeights[y * 3 + x] = filter.x[x] * filter.y[y];
        }
    }
    // The history of a still point of this frame's clip space: in the frame before's normalized device
    // coordinates, then in texture coordinates (+Y down), moved by the jitter of this frame, which the
    // velocity does not count. The rows of u and v carry w, so the shader divides once.
    if (params.previousClipFromClip)
    {
        const math::Mat4& clip = *params.previousClipFromClip;
        const math::Vec2 offset =
            math::Vec2(0.5f) + params.jitter / math::Vec2(static_cast<f32>(params.size.width),
                                                          static_cast<f32>(params.size.height));
        for (u32 column = 0; column < 4; ++column)
        {
            const math::Vec4 previous = clip[static_cast<math::Mat4::length_type>(column)];
            constants.historyFromClip[column] = 0.5f * previous.x + offset.x * previous.w;
            constants.historyFromClip[4 + column] = -0.5f * previous.y + offset.y * previous.w;
            constants.historyFromClip[8 + column] = previous.w;
        }
        constants.cameraMoved = 1;
    }
    // The image written in this frame comes back as the history of the next one: the graph leaves it, like
    // the history, readable by shaders.
    const GraphTexture output =
        graph.importTexture(m_history[write], rhi::TextureState::ShaderRead, "TAA image");
    GraphTexture history;
    if (hasHistory)
    {
        history = graph.importTexture(m_history[m_read], rhi::TextureState::ShaderRead, "TAA history");
    }
    PassBuilder pass = graph.addPass(kName);
    pass.read(params.current);
    pass.read(params.velocity);
    pass.read(params.depth);
    if (hasHistory)
    {
        pass.read(history);
    }
    if (params.reactive)
    {
        pass.read(params.reactive);
    }
    // Every pixel is written, by a group of kGroupSize x kGroupSize pixels.
    pass.write(output).execute(
        [device = m_device, &graph, current = params.current, velocity = params.velocity,
         depth = params.depth, reactive = params.reactive, history, output, constants, size = outputSize,
         pipeline = upscales ? m_upscalePipeline : m_pipeline](rhi::CommandList& commands) mutable
        {
            constants.currentTexture = device->textureIndex(graph.texture(current));
            constants.velocityTexture = device->textureIndex(graph.texture(velocity));
            constants.depthTexture = device->textureIndex(graph.texture(depth));
            constants.outputTexture = device->textureIndex(graph.texture(output));
            if (reactive)
            {
                constants.reactiveTexture = device->textureIndex(graph.texture(reactive));
            }
            // Without a history the shader does not read it: any valid index will do.
            constants.historyTexture =
                history.isValid() ? device->textureIndex(graph.texture(history)) : constants.currentTexture;
            commands.bindPipeline(pipeline);
            commands.pushConstants(constants);
            commands.dispatch((size.width + kGroupSize - 1) / kGroupSize,
                              (size.height + kGroupSize - 1) / kGroupSize);
        });
    m_read = write;
    return output;
}

} // namespace kay::render

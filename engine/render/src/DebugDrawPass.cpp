// SPDX-License-Identifier: MIT
#include "kay/render/DebugDrawPass.h"

#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>

#include "FrameUploadBuffer.h"
#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/render/GBufferPass.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// The buffer of a frame starts with room for this many lines, and grows when needed.
constexpr u64 kMinLines = 1024;

[[nodiscard]] u32 packed(DebugColor color)
{
    return u32{color.red} | (u32{color.green} << 8) | (u32{color.blue} << 16);
}

[[nodiscard]] rhi::BufferDesc lineBufferDesc()
{
    rhi::BufferDesc desc;
    desc.size = kMinLines * sizeof(GpuDebugLine);
    desc.debugName = "Debug lines";
    return desc;
}

} // namespace

struct DebugDrawPass::Impl
{
    explicit Impl(rhi::Device& owner) : device(&owner), lineBuffer(owner, lineBufferDesc()) {}
    ~Impl() { device->destroyPipeline(pipeline); } // an invalid handle is ignored
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;

    rhi::Device* device = nullptr;
    rhi::PipelineHandle pipeline;
    FrameUploadBuffer lineBuffer;
};

std::optional<DebugDrawPass> DebugDrawPass::create(rhi::Device& device, const DebugDrawPassDesc& desc)
{
    auto impl = std::make_unique<Impl>(device);
    rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.colorFormats = {kDebugDrawFormat};
    pipelineDesc.depthFormat = kGBufferDepthFormat;
    pipelineDesc.topology = rhi::Topology::LineList;
    pipelineDesc.cullMode = rhi::CullMode::None;
    // Against the depth of the scene, which stays as it is: of two lines, the one added last is on top.
    pipelineDesc.depthTest = true;
    pipelineDesc.depthWrite = false;
    pipelineDesc.debugName = kName;
    impl->pipeline = device.createGraphicsPipeline(pipelineDesc);
    if (!impl->pipeline)
    {
        return std::nullopt; // createGraphicsPipeline has logged why
    }
    return DebugDrawPass(std::move(impl));
}

DebugDrawPass::DebugDrawPass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
DebugDrawPass::~DebugDrawPass() = default;
DebugDrawPass::DebugDrawPass(DebugDrawPass&& other) noexcept = default;
DebugDrawPass& DebugDrawPass::operator=(DebugDrawPass&& other) noexcept = default;

GraphTexture DebugDrawPass::addPass(RenderGraph& graph, GraphTexture depth, platform::Extent2D size,
                                    u64 frameConstants, std::span<const DebugLine> lines)
{
    KAY_ASSERT_MSG(m_impl != nullptr, "DebugDrawPass::addPass on a moved-from pass");
    Impl& impl = *m_impl;
    if (lines.empty())
    {
        return {};
    }
    const rhi::BufferHandle buffer = impl.lineBuffer.take(lines.size() * sizeof(GpuDebugLine));
    if (!buffer)
    {
        return {}; // the device has logged why
    }
    const std::span<std::byte> memory = impl.device->mappedMemory(buffer);
    for (usize i = 0; i < lines.size(); ++i)
    {
        const GpuDebugLine line{lines[i].from, lines[i].to, packed(lines[i].color)};
        std::memcpy(memory.data() + i * sizeof(GpuDebugLine), &line, sizeof(GpuDebugLine));
    }

    DebugDrawPushConstants constants;
    constants.frame = frameConstants;
    constants.lines = impl.device->bufferAddress(buffer);
    const platform::Extent2D reserved = graph.reservedSize(depth);
    const GraphTexture image = graph.createTexture(
        TransientTextureDesc{size.width, size.height, kDebugDrawFormat, rhi::TextureUsage::None,
                             "Debug drawing", 1, reserved.width, reserved.height});
    graph.addPass(kName)
        .colorAttachment(image, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .depthAttachment(depth, rhi::LoadOp::Load)
        .execute(
            [constants, pipeline = impl.pipeline,
             vertexCount = static_cast<u32>(2 * lines.size())](rhi::CommandList& commands)
            {
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(vertexCount);
            });
    return image;
}

} // namespace kay::render

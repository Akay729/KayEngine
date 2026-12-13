// SPDX-License-Identifier: MIT
// Command recording: CommandList with its GPU timers, the frame's command list and submitImmediate. See
// DeviceImpl.h for the state.
#include "kay/rhi/CommandList.h"

#include <array>
#include <cstddef>
#include <functional>
#include <span>
#include <string_view>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::rhi
{
namespace
{

// Where a TextureState puts a texture, and what the texture needs for it.
struct StateInfo
{
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkPipelineStageFlags2 stages = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access = VK_ACCESS_2_NONE;
    TextureUsage usage = TextureUsage::None;
    const char* name = "";
};

[[nodiscard]] StateInfo stateInfo(TextureState state)
{
    switch (state)
    {
        case TextureState::ShaderRead:
            return {VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, TextureUsage::Sampled, "ShaderRead"};
        case TextureState::ColorAttachment:
            return {VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    TextureUsage::ColorAttachment, "ColorAttachment"};
        case TextureState::DepthAttachment:
            // The depth-stencil layout needs no extra device feature and suits a depth-only format too.
            return {VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    TextureUsage::DepthAttachment, "DepthAttachment"};
        case TextureState::Storage:
            return {VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                    TextureUsage::Storage, "Storage"};
    }
    KAY_UNREACHABLE();
    return {};
}

[[nodiscard]] VkAttachmentLoadOp toVkLoadOp(LoadOp load)
{
    switch (load)
    {
        case LoadOp::Load:
            return VK_ATTACHMENT_LOAD_OP_LOAD;
        case LoadOp::Clear:
            return VK_ATTACHMENT_LOAD_OP_CLEAR;
        case LoadOp::DontCare:
            return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    }
    return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
}

} // namespace

VkCommandBuffer Device::Impl::recordingCommands() const
{
    KAY_ASSERT_MSG(recording.commands != VK_NULL_HANDLE,
                   "CommandList used outside its frame or its submitImmediate");
    return recording.commands;
}

void Device::Impl::checkDraw() const
{
    KAY_ASSERT_MSG(recording.insideRendering, "draw outside beginRendering and endRendering");
    const PipelineRecord* pipeline = pipelines.get(recording.pipeline);
    KAY_ASSERT_MSG(pipeline != nullptr && pipeline->bindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS,
                   "draw without a graphics pipeline bound");
    KAY_ASSERT_MSG(pipeline->colorCount == recording.colorCount &&
                       pipeline->colorFormats == recording.colorFormats &&
                       pipeline->depthFormat == recording.depthFormat,
                   "draw with a pipeline made for other target formats than the rendering's");
}

void CommandList::transition(TextureHandle texture, TextureState state)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    KAY_ASSERT_MSG(!impl.recording.insideRendering,
                   "transition inside a rendering: call it before beginRendering");
    TextureRecord* record = impl.liveTexture(texture);
    KAY_ASSERT_MSG(record != nullptr, "transition: invalid or stale texture handle");
    const StateInfo info = stateInfo(state);
    KAY_ASSERT_MSG(hasUsage(record->usage, info.usage),
                   "transition: the texture has no usage for the {} state", info.name);
    impl.transitionTexture(commands, *record, info.layout, info.stages, info.access);
}

void CommandList::beginRendering(const RenderingDesc& desc)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    KAY_ASSERT_MSG(!impl.recording.insideRendering,
                   "beginRendering inside a rendering: call endRendering first");

    // All targets have the size of the first one.
    u32 width = 0;
    u32 height = 0;
    const auto checkTarget = [&width, &height](const TextureRecord& target)
    {
        KAY_ASSERT_MSG(target.mipLevels == 1, "beginRendering: a target has more than one mip level");
        if (width == 0)
        {
            width = target.width;
            height = target.height;
        }
        KAY_ASSERT_MSG(target.width == width && target.height == height,
                       "beginRendering: the targets have different sizes");
    };

    CommandRecording& recording = impl.recording;
    recording.colorFormats = {};
    recording.colorCount = 0;
    std::array<VkRenderingAttachmentInfo, kMaxColorTargets> colors{};
    for (const ColorTarget& target : desc.colorTargets)
    {
        if (!target.texture.isValid())
        {
            break;
        }
        const TextureRecord* record = impl.liveTexture(target.texture);
        KAY_ASSERT_MSG(record != nullptr, "beginRendering: invalid or stale color target");
        KAY_ASSERT_MSG(record->layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       "beginRendering: color target {} is not in the ColorAttachment state",
                       recording.colorCount);
        checkTarget(*record);
        VkRenderingAttachmentInfo& color = colors[recording.colorCount];
        color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        color.imageView = record->view;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = toVkLoadOp(target.load);
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        for (usize channel = 0; channel < 4; ++channel)
        {
            color.clearValue.color.float32[channel] = target.clearColor[channel];
        }
        recording.colorFormats[recording.colorCount] = record->format;
        ++recording.colorCount;
    }
    for (u32 i = recording.colorCount; i < kMaxColorTargets; ++i)
    {
        KAY_ASSERT_MSG(!desc.colorTargets[i].texture.isValid(),
                       "beginRendering: a color target follows an empty slot");
    }

    VkRenderingAttachmentInfo depth{};
    recording.depthFormat = VK_FORMAT_UNDEFINED;
    if (desc.depthTarget.texture.isValid())
    {
        const TextureRecord* record = impl.liveTexture(desc.depthTarget.texture);
        KAY_ASSERT_MSG(record != nullptr, "beginRendering: invalid or stale depth target");
        KAY_ASSERT_MSG(record->layout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                       "beginRendering: the depth target is not in the DepthAttachment state");
        checkTarget(*record);
        depth.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depth.imageView = record->view;
        depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depth.loadOp = toVkLoadOp(desc.depthTarget.load);
        depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depth.clearValue.depthStencil.depth = desc.depthTarget.clearDepth;
        recording.depthFormat = record->format;
    }
    KAY_ASSERT_MSG(width > 0, "beginRendering needs at least one target");

    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea.extent = {width, height};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = recording.colorCount;
    rendering.pColorAttachments = colors.data();
    rendering.pDepthAttachment = desc.depthTarget.texture.isValid() ? &depth : nullptr;
    vkCmdBeginRendering(commands, &rendering);

    // A negative height flips the viewport, so Y goes up in normalized device coordinates (core since Vulkan
    // 1.1). Depth spans the whole [0, 1] range: 1 is near, 0 far.
    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = static_cast<f32>(height);
    viewport.width = static_cast<f32>(width);
    viewport.height = -static_cast<f32>(height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, {width, height}};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    recording.insideRendering = true;
}

void CommandList::endRendering()
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    KAY_ASSERT_MSG(impl.recording.insideRendering, "endRendering without beginRendering");
    vkCmdEndRendering(commands);
    impl.recording.insideRendering = false;
}

void CommandList::bindPipeline(PipelineHandle pipeline)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    const PipelineRecord* record = impl.pipelines.get(pipeline);
    KAY_ASSERT_MSG(record != nullptr, "bindPipeline: invalid or stale pipeline handle");
    vkCmdBindPipeline(commands, record->bindPoint, record->pipeline);
    // Every pipeline shares the layout, so the set stays bound across pipelines of the same bind point.
    bool& setBound = record->bindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS ? impl.recording.graphicsSetBound
                                                                          : impl.recording.computeSetBound;
    if (!setBound)
    {
        vkCmdBindDescriptorSets(commands, record->bindPoint, impl.pipelineLayout, 0, 1, &impl.bindlessSet, 0,
                                nullptr);
        setBound = true;
    }
    impl.recording.pipeline = pipeline;
}

void CommandList::pushConstantBytes(std::span<const std::byte> data, u32 offset)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    KAY_ASSERT_MSG(offset % 4 == 0 && data.size() % 4 == 0,
                   "push constants: offset and size must be multiples of 4");
    KAY_ASSERT_MSG(!data.empty() && offset + data.size() <= kPushConstantSize,
                   "push constants: {} bytes at offset {} do not fit in {} bytes", data.size(), offset,
                   kPushConstantSize);
    vkCmdPushConstants(commands, impl.pipelineLayout, VK_SHADER_STAGE_ALL, offset,
                       static_cast<u32>(data.size()), data.data());
}

void CommandList::bindIndexBuffer(BufferHandle buffer, IndexType type, u64 offset)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    const BufferRecord* record = impl.buffers.get(buffer);
    KAY_ASSERT_MSG(record != nullptr, "bindIndexBuffer: invalid or stale buffer handle");
    KAY_ASSERT_MSG(record->indexData, "bindIndexBuffer: the buffer was not created with indexData");
    const u64 indexSize = type == IndexType::U16 ? 2 : 4;
    KAY_ASSERT_MSG(offset % indexSize == 0 && offset < record->size,
                   "bindIndexBuffer: the offset must be a multiple of the index size, inside the buffer");
    vkCmdBindIndexBuffer(commands, record->buffer, offset,
                         type == IndexType::U16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
    impl.recording.indexBufferBound = true;
}

void CommandList::draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    impl.checkDraw();
    vkCmdDraw(commands, vertexCount, instanceCount, firstVertex, firstInstance);
}

void CommandList::drawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 vertexOffset,
                              u32 firstInstance)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    impl.checkDraw();
    KAY_ASSERT_MSG(impl.recording.indexBufferBound, "drawIndexed without an index buffer bound");
    vkCmdDrawIndexed(commands, indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
}

void CommandList::dispatch(u32 groupsX, u32 groupsY, u32 groupsZ)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    KAY_ASSERT_MSG(!impl.recording.insideRendering, "dispatch inside a rendering: call endRendering first");
    const PipelineRecord* pipeline = impl.pipelines.get(impl.recording.pipeline);
    KAY_ASSERT_MSG(pipeline != nullptr && pipeline->bindPoint == VK_PIPELINE_BIND_POINT_COMPUTE,
                   "dispatch without a compute pipeline bound");
    vkCmdDispatch(commands, groupsX, groupsY, groupsZ);
}

void CommandList::beginTimer(std::string_view name)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    KAY_ASSERT_MSG(impl.frameInProgress && !impl.insideSubmitImmediate,
                   "GPU timers are available only in frames, not in submitImmediate");
    Device::Impl::FrameSlot& slot = impl.frames[impl.frameSlot];
    KAY_ASSERT_MSG(slot.timerCount < kMaxGpuTimers, "beginTimer: more than {} GPU timers in a frame",
                   kMaxGpuTimers);
    Device::Impl::FrameSlot::Timer& timer = slot.timers[slot.timerCount];
    timer.name.assign(name);
    timer.depth = slot.openTimerCount;
    slot.openTimers[slot.openTimerCount] = slot.timerCount;
    ++slot.openTimerCount;
    if (impl.gpuTimers)
    {
        // ALL_COMMANDS: the timestamp is written once all the work recorded before it has finished.
        vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.timestampPool,
                             timerBeginQuery(slot.timerCount));
    }
    ++slot.timerCount;
}

void CommandList::endTimer()
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = impl.recordingCommands();
    KAY_ASSERT_MSG(impl.frameInProgress && !impl.insideSubmitImmediate,
                   "GPU timers are available only in frames, not in submitImmediate");
    Device::Impl::FrameSlot& slot = impl.frames[impl.frameSlot];
    KAY_ASSERT_MSG(slot.openTimerCount > 0, "endTimer without beginTimer");
    --slot.openTimerCount;
    const u32 timer = slot.openTimers[slot.openTimerCount];
    if (impl.gpuTimers)
    {
        vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.timestampPool,
                             timerBeginQuery(timer) + 1);
    }
}

CommandList Device::commandList()
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(m_impl->frameInProgress, "commandList is available between beginFrame and endFrame");
    return CommandList(*m_impl);
}

bool Device::submitImmediate(const std::function<void(CommandList&)>& record)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(static_cast<bool>(record), "submitImmediate needs a function that records the commands");
    KAY_ASSERT_MSG(!impl.frameInProgress, "submitImmediate cannot run between beginFrame and endFrame");
    KAY_ASSERT_MSG(!impl.insideSubmitImmediate, "submitImmediate cannot be nested");

    // The uploads recorded so far run in their own submission: once it has finished, their data is visible to
    // these commands.
    flushUploads();
    if (!impl.beginImmediateCommands())
    {
        return false;
    }
    impl.recording = CommandRecording{};
    impl.recording.commands = impl.immediateCommands;
    impl.insideSubmitImmediate = true;
    CommandList commands(impl);
    record(commands);
    KAY_ASSERT_MSG(!impl.recording.insideRendering, "submitImmediate: a rendering was not ended");
    impl.insideSubmitImmediate = false;
    impl.recording = CommandRecording{};
    impl.submitImmediateCommandsAndWait();
    return true;
}

} // namespace kay::rhi

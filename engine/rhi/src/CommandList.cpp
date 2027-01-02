// SPDX-License-Identifier: MIT
// Command recording: CommandList with its barriers, GPU timers and debug labels, the frame's command list and
// submitImmediate. See DeviceImpl.h for the state.
#include "kay/rhi/CommandList.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::rhi
{
namespace
{

// Barriers recorded by one vkCmdPipelineBarrier2 call at most; CommandList::barriers and bufferBarriers split
// longer lists.
constexpr usize kBarrierBatchSize = 16;

// The work that used a texture last, in the layout it left the texture in: a barrier out of that layout waits
// for these stages and makes these writes available.
struct SourceScope
{
    VkPipelineStageFlags2 stages = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkAccessFlags2 access = VK_ACCESS_2_NONE;
};

[[nodiscard]] SourceScope sourceScope(VkImageLayout layout)
{
    switch (layout)
    {
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
            // Only reads: waiting for them is enough, there is nothing to make available.
            return {VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_NONE};
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            // Loads, blending and stores all happen in the color output stage.
            return {VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            // Depth loads and clears happen in the early fragment tests, stores in the late ones. A depth
            // texture can also be the destination of a resolve, which Vulkan does in the color output stage.
            return {VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
        case VK_IMAGE_LAYOUT_GENERAL:
            return {VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
        case VK_IMAGE_LAYOUT_UNDEFINED:
            // Never written. Waiting for all earlier work costs little once per texture, and also covers
            // memory that belonged to a destroyed texture.
            return {VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_NONE};
        default:
            // Layouts rhi uses only inside its own calls (copies, presentation): wait for everything.
            return {VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT};
    }
}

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
            // The depth-stencil layout needs no extra device feature and suits a depth-only format too. The
            // color output stage is for the resolve into a depth texture (DepthTarget::resolve), which Vulkan
            // does there, with the accesses of color attachments.
            return {VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                        VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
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

// The command buffer of a list, which must be recording.
[[nodiscard]] VkCommandBuffer openCommands(const CommandRecording& recording)
{
    KAY_ASSERT_MSG(recording.commands != VK_NULL_HANDLE,
                   "CommandList used outside its frame, its submitImmediate or its part of a rendering");
    return recording.commands;
}

// As openCommands, for a command about to be recorded: while a rendering is recorded in parts, the list that
// began it takes none, since they would run before the parts.
[[nodiscard]] VkCommandBuffer recordingCommands(const CommandRecording& recording)
{
    KAY_ASSERT_MSG(recording.partCount == 0,
                   "command recorded into a rendering made of parts: record it into a part (beginPart)");
    return openCommands(recording);
}

// The viewport and the scissor over the whole targets of the rendering of `recording`.
void setFullViewport(const CommandRecording& recording)
{
    // A negative height flips the viewport, so Y goes up in normalized device coordinates (core since Vulkan
    // 1.1). Depth spans the whole [0, 1] range: 1 is near, 0 far.
    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = static_cast<f32>(recording.renderHeight);
    viewport.width = static_cast<f32>(recording.renderWidth);
    viewport.height = -static_cast<f32>(recording.renderHeight);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(recording.commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, {recording.renderWidth, recording.renderHeight}};
    vkCmdSetScissor(recording.commands, 0, 1, &scissor);
}

} // namespace

RenderingParts& Device::Impl::currentRenderingParts()
{
    return insideSubmitImmediate ? immediateParts : frames[frameSlot].renderingParts;
}

u32 Device::Impl::takeRenderingParts(u32 count)
{
    RenderingParts& taken = currentRenderingParts();
    const u32 first = taken.used;
    taken.used += count;
    for (u32 i = first; i < taken.used; ++i)
    {
        if (i < taken.parts.size())
        {
            taken.parts[i]->recording = CommandRecording{};
            continue;
        }
        auto part = std::make_unique<RenderingPart>();
        VkCommandPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        poolInfo.queueFamilyIndex = graphicsQueueFamily;
        if (const VkResult created = vkCreateCommandPool(device.device, &poolInfo, nullptr, &part->pool);
            created != VK_SUCCESS)
        {
            failed("vkCreateCommandPool (part of a rendering)", created);
        }
        VkCommandBufferAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocateInfo.commandPool = part->pool;
        allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocateInfo.commandBufferCount = 1;
        if (const VkResult allocated =
                vkAllocateCommandBuffers(device.device, &allocateInfo, &part->commands);
            allocated != VK_SUCCESS)
        {
            failed("vkAllocateCommandBuffers (part of a rendering)", allocated);
        }
        setDebugName(VK_OBJECT_TYPE_COMMAND_BUFFER, std::bit_cast<u64>(part->commands), "Rendering part");
        taken.parts.push_back(std::move(part));
    }
    return first;
}

void Device::Impl::destroyRenderingParts(RenderingParts& parts)
{
    for (const std::unique_ptr<RenderingPart>& part : parts.parts)
    {
        vkDestroyCommandPool(device.device, part->pool, nullptr);
    }
    parts.parts.clear();
    parts.used = 0;
}

void Device::Impl::beginRenderingPart(RenderingPart& part) const
{
    // The GPU has finished with what the pool held: beginFrame has waited for it.
    if (const VkResult reset = vkResetCommandPool(device.device, part.pool, 0); reset != VK_SUCCESS)
    {
        failed("vkResetCommandPool (part of a rendering)", reset);
    }
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (const VkResult begun = vkBeginCommandBuffer(part.commands, &beginInfo); begun != VK_SUCCESS)
    {
        failed("vkBeginCommandBuffer (part of a rendering)", begun);
    }
}

void Device::Impl::completeCommands(RenderingParts& parts, VkCommandBuffer commands)
{
    if (const VkResult ended = vkEndCommandBuffer(commands); ended != VK_SUCCESS)
    {
        failed("vkEndCommandBuffer", ended);
    }
    VkCommandBufferSubmitInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    info.commandBuffer = commands;
    parts.complete.push_back(info);
}

void Device::Impl::checkDraw(const CommandRecording& list) const
{
    KAY_ASSERT_MSG(list.insideRendering, "draw outside beginRendering and endRendering");
    const PipelineRecord* pipeline = pipelines.get(list.pipeline);
    KAY_ASSERT_MSG(pipeline != nullptr && pipeline->bindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS,
                   "draw without a graphics pipeline bound");
    KAY_ASSERT_MSG(pipeline->colorCount == list.colorCount && pipeline->colorFormats == list.colorFormats &&
                       pipeline->depthFormat == list.depthFormat,
                   "draw with a pipeline made for other target formats than the rendering's");
    KAY_ASSERT_MSG(pipeline->samples == list.samples,
                   "draw with a pipeline of {} samples into targets of {} samples", pipeline->samples,
                   list.samples);
    KAY_ASSERT_MSG(!pipeline->depthBias || list.depthBiasSet,
                   "draw with a depthBias pipeline: call setDepthBias after binding it");
}

void CommandList::barriers(std::span<const TextureBarrier> textures)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    KAY_ASSERT_MSG(!m_recording->insideRendering,
                   "barriers inside a rendering: call them before beginRendering");
    KAY_ASSERT_MSG(
        [textures]
        {
            for (usize i = 0; i < textures.size(); ++i)
            {
                for (usize j = i + 1; j < textures.size(); ++j)
                {
                    if (textures[i].texture == textures[j].texture)
                    {
                        return false;
                    }
                }
            }
            return true;
        }(),
        "barriers: the same texture twice in one call");

    std::array<VkImageMemoryBarrier2, kBarrierBatchSize> batch{};
    u32 batchCount = 0;
    const auto recordBatch = [&]()
    {
        VkDependencyInfo dependency{};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.imageMemoryBarrierCount = batchCount;
        dependency.pImageMemoryBarriers = batch.data();
        vkCmdPipelineBarrier2(commands, &dependency);
        batchCount = 0;
    };
    for (const TextureBarrier& barrier : textures)
    {
        TextureRecord* record = impl.liveTexture(barrier.texture);
        KAY_ASSERT_MSG(record != nullptr, "barriers: invalid or stale texture handle");
        const StateInfo info = stateInfo(barrier.state);
        KAY_ASSERT_MSG(hasUsage(record->usage, info.usage),
                       "barriers: the texture has no usage for the {} state", info.name);
        const SourceScope source = sourceScope(record->layout);
        VkImageMemoryBarrier2& image = batch[batchCount];
        image = VkImageMemoryBarrier2{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        image.srcStageMask = source.stages;
        image.srcAccessMask = source.access;
        image.dstStageMask = info.stages;
        image.dstAccessMask = info.access;
        // From the undefined layout the GPU need not preserve the contents. The source scope stays: the new
        // writes must still come after the old accesses.
        image.oldLayout = barrier.discard ? VK_IMAGE_LAYOUT_UNDEFINED : record->layout;
        image.newLayout = info.layout;
        image.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        image.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        image.image = record->image;
        image.subresourceRange.aspectMask = record->aspect;
        image.subresourceRange.baseMipLevel = 0;
        image.subresourceRange.levelCount = record->mipLevels;
        image.subresourceRange.baseArrayLayer = 0;
        image.subresourceRange.layerCount = record->layers;
        record->layout = info.layout;
        ++batchCount;
        if (batchCount == kBarrierBatchSize)
        {
            recordBatch();
        }
    }
    if (batchCount > 0)
    {
        recordBatch();
    }
}

void CommandList::transition(TextureHandle texture, TextureState state)
{
    const TextureBarrier barrier{texture, state, false};
    barriers(std::span(&barrier, 1));
}

std::optional<TextureState> CommandList::textureState(TextureHandle texture) const
{
    const TextureRecord* record = m_device->liveTexture(texture);
    KAY_ASSERT_MSG(record != nullptr, "textureState: invalid or stale texture handle");
    switch (record->layout)
    {
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
            return TextureState::ShaderRead;
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            return TextureState::ColorAttachment;
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            return TextureState::DepthAttachment;
        case VK_IMAGE_LAYOUT_GENERAL:
            return TextureState::Storage;
        default:
            return std::nullopt;
    }
}

void CommandList::bufferBarriers(std::span<const BufferHandle> buffers)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    KAY_ASSERT_MSG(!m_recording->insideRendering,
                   "bufferBarriers inside a rendering: call them before beginRendering");
    std::array<VkBufferMemoryBarrier2, kBarrierBatchSize> batch{};
    for (usize first = 0; first < buffers.size(); first += kBarrierBatchSize)
    {
        const std::span<const BufferHandle> part =
            buffers.subspan(first, std::min(kBarrierBatchSize, buffers.size() - first));
        for (usize i = 0; i < part.size(); ++i)
        {
            const BufferRecord* record = impl.buffers.get(part[i]);
            KAY_ASSERT_MSG(record != nullptr, "bufferBarriers: invalid or stale buffer handle");
            VkBufferMemoryBarrier2& barrier = batch[i];
            barrier = VkBufferMemoryBarrier2{};
            barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
            // Buffers are reached through their address, from any stage: rhi does not know which ones did.
            barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            barrier.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            barrier.dstAccessMask =
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            if (record->indexData)
            {
                barrier.dstAccessMask |= VK_ACCESS_2_INDEX_READ_BIT;
            }
            if (record->memory == MemoryType::Readback)
            {
                // Waiting for the frame on the CPU does not make its writes visible there: this does.
                barrier.dstStageMask |= VK_PIPELINE_STAGE_2_HOST_BIT;
                barrier.dstAccessMask |= VK_ACCESS_2_HOST_READ_BIT;
            }
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.buffer = record->buffer;
            barrier.offset = 0;
            barrier.size = VK_WHOLE_SIZE;
        }
        VkDependencyInfo dependency{};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.bufferMemoryBarrierCount = static_cast<u32>(part.size());
        dependency.pBufferMemoryBarriers = batch.data();
        vkCmdPipelineBarrier2(commands, &dependency);
    }
}

void CommandList::beginRendering(const RenderingDesc& desc)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    KAY_ASSERT_MSG(!m_recording->insideRendering,
                   "beginRendering inside a rendering: call endRendering first");
    KAY_ASSERT_MSG(desc.parts <= kMaxRenderingParts, "beginRendering: {} parts, at most {}", desc.parts,
                   kMaxRenderingParts);

    // All targets have the size and the samples of the first one.
    u32 width = 0;
    u32 height = 0;
    u32 samples = 0;
    const auto checkTarget = [&width, &height, &samples](const TextureRecord& target)
    {
        KAY_ASSERT_MSG(target.mipLevels == 1, "beginRendering: a target has more than one mip level");
        if (width == 0)
        {
            width = target.width;
            height = target.height;
            samples = target.samples;
        }
        KAY_ASSERT_MSG(target.width == width && target.height == height,
                       "beginRendering: the targets have different sizes");
        KAY_ASSERT_MSG(target.samples == samples, "beginRendering: the targets have different samples");
    };
    // A resolve destination: one sample, the format and size of its multisampled target, in `layout`.
    const auto resolveView = [&impl](const TextureRecord& target, TextureHandle resolve, VkImageLayout layout)
    {
        const TextureRecord* record = impl.liveTexture(resolve);
        KAY_ASSERT_MSG(record != nullptr, "beginRendering: invalid or stale resolve texture");
        KAY_ASSERT_MSG(target.samples > 1, "beginRendering: a resolve needs a multisampled target");
        KAY_ASSERT_MSG(record->samples == 1 && record->mipLevels == 1,
                       "beginRendering: a resolve texture has one sample and one mip level");
        KAY_ASSERT_MSG(record->format == target.format && record->width == target.width &&
                           record->height == target.height,
                       "beginRendering: a resolve texture has the format and the size of its target");
        KAY_ASSERT_MSG(record->layout == layout,
                       "beginRendering: a resolve texture is not in the state of its "
                       "target");
        return record->view;
    };

    CommandRecording& recording = *m_recording;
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
        if (target.resolve.isValid())
        {
            color.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            color.resolveImageView =
                resolveView(*record, target.resolve, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            color.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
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
        if (desc.depthTarget.resolve.isValid())
        {
            // Sample 0: Vulkan 1.2 guarantees this mode for depth.
            depth.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
            depth.resolveImageView = resolveView(*record, desc.depthTarget.resolve,
                                                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            depth.resolveImageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        }
        recording.depthFormat = record->format;
    }
    KAY_ASSERT_MSG(width > 0, "beginRendering needs at least one target");
    KAY_ASSERT_MSG((desc.width > 0) == (desc.height > 0) && desc.width <= width && desc.height <= height,
                   "beginRendering: a part of {}x{} pixels of targets of {}x{}", desc.width, desc.height,
                   width, height);
    if (desc.width > 0 && desc.height > 0)
    {
        width = std::min(width, desc.width);
        height = std::min(height, desc.height);
    }

    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea.extent = {width, height};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = recording.colorCount;
    rendering.pColorAttachments = colors.data();
    rendering.pDepthAttachment = desc.depthTarget.texture.isValid() ? &depth : nullptr;
    recording.insideRendering = true;
    recording.renderWidth = width;
    recording.renderHeight = height;
    recording.samples = samples;
    if (desc.parts == 0)
    {
        vkCmdBeginRendering(commands, &rendering);
        setFullViewport(recording);
        return;
    }
    // Each part begins the rendering in its own command buffer (beginPart).
    RenderingParts& parts = impl.currentRenderingParts();
    parts.colorTargets = colors;
    parts.depthTarget = depth;
    parts.rendering = rendering;
    parts.rendering.pColorAttachments = parts.colorTargets.data();
    parts.rendering.pDepthAttachment = rendering.pDepthAttachment != nullptr ? &parts.depthTarget : nullptr;
    recording.firstPart = impl.takeRenderingParts(desc.parts + 1);
    recording.partCount = desc.parts;
}

void CommandList::endRendering()
{
    Device::Impl& impl = *m_device;
    CommandRecording& recording = *m_recording;
    const VkCommandBuffer commands = openCommands(recording);
    KAY_ASSERT_MSG(recording.insideRendering, "endRendering without beginRendering");
    KAY_ASSERT_MSG(!recording.isPart, "endRendering in a part of a rendering: call endPart");
    recording.insideRendering = false;
    if (recording.partCount > 0)
    {
        // The commands so far, then the parts; this list goes on in the command buffer after them.
        RenderingParts& parts = impl.currentRenderingParts();
        impl.completeCommands(parts, commands);
        for (u32 i = 0; i < recording.partCount; ++i)
        {
            const RenderingPart& part = *parts.parts[recording.firstPart + i];
            KAY_ASSERT_MSG(part.recording.partEnded,
                           "endRendering: part {} of {} was not recorded, or not ended", i,
                           recording.partCount);
            VkCommandBufferSubmitInfo info{};
            info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
            info.commandBuffer = part.commands;
            parts.complete.push_back(info);
        }
        RenderingPart& next = *parts.parts[recording.firstPart + recording.partCount];
        impl.beginRenderingPart(next);
        recording.commands = next.commands;
        recording.partCount = 0;
        // Nothing is bound in a new command buffer.
        recording.pipeline = {};
        recording.indexBufferBound = false;
        recording.depthBiasSet = false;
        recording.graphicsSetBound = false;
        recording.computeSetBound = false;
        return;
    }
    vkCmdEndRendering(commands);
}

CommandList CommandList::beginPart(u32 part) const
{
    Device::Impl& impl = *m_device;
    const CommandRecording& rendering = *m_recording;
    KAY_ASSERT_MSG(part < rendering.partCount, "beginPart: part {} of a rendering with {} parts", part,
                   rendering.partCount);
    RenderingPart& taken = *impl.currentRenderingParts().parts[rendering.firstPart + part];
    KAY_ASSERT_MSG(!taken.recording.isPart, "beginPart: part {} was already begun", part);
    impl.beginRenderingPart(taken);
    // The rendering goes on from part to part: only the first one loads or clears the targets, and only the
    // last one resolves them.
    VkRenderingInfo info = impl.currentRenderingParts().rendering;
    if (part > 0)
    {
        info.flags |= VK_RENDERING_RESUMING_BIT;
    }
    if (part + 1 < rendering.partCount)
    {
        info.flags |= VK_RENDERING_SUSPENDING_BIT;
    }
    vkCmdBeginRendering(taken.commands, &info);

    CommandRecording& recording = taken.recording;
    recording = CommandRecording{};
    recording.commands = taken.commands;
    recording.isPart = true;
    recording.insideRendering = true;
    recording.renderWidth = rendering.renderWidth;
    recording.renderHeight = rendering.renderHeight;
    recording.colorFormats = rendering.colorFormats;
    recording.colorCount = rendering.colorCount;
    recording.depthFormat = rendering.depthFormat;
    recording.samples = rendering.samples;
    setFullViewport(recording);
    return CommandList(impl, recording);
}

void CommandList::endPart()
{
    Device::Impl& impl = *m_device;
    CommandRecording& recording = *m_recording;
    const VkCommandBuffer commands = openCommands(recording);
    KAY_ASSERT_MSG(recording.isPart, "endPart on a list that is not of a part of a rendering");
    KAY_ASSERT_MSG(recording.openDebugLabels == 0, "endPart with a debug label still open");
    vkCmdEndRendering(commands);
    if (const VkResult ended = vkEndCommandBuffer(commands); ended != VK_SUCCESS)
    {
        impl.failed("vkEndCommandBuffer (part of a rendering)", ended);
    }
    recording.commands = VK_NULL_HANDLE;
    recording.partEnded = true;
}

void CommandList::setScissor(u32 x, u32 y, u32 width, u32 height)
{
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    const CommandRecording& recording = *m_recording;
    KAY_ASSERT_MSG(recording.insideRendering, "setScissor outside a rendering");
    // Clipped to the targets, without adding: huge values cannot wrap around. Vulkan accepts an empty
    // scissor, which lets nothing through.
    const u32 left = std::min(x, recording.renderWidth);
    const u32 top = std::min(y, recording.renderHeight);
    const VkRect2D scissor{
        {static_cast<i32>(left), static_cast<i32>(top)},
        {std::min(width, recording.renderWidth - left), std::min(height, recording.renderHeight - top)}};
    vkCmdSetScissor(commands, 0, 1, &scissor);
}

void CommandList::bindPipeline(PipelineHandle pipeline)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    const PipelineRecord* record = impl.pipelines.get(pipeline);
    KAY_ASSERT_MSG(record != nullptr, "bindPipeline: invalid or stale pipeline handle");
    vkCmdBindPipeline(commands, record->bindPoint, record->pipeline);
    // Every pipeline shares the layout, so the set stays bound across pipelines of the same bind point.
    bool& setBound = record->bindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS ? m_recording->graphicsSetBound
                                                                          : m_recording->computeSetBound;
    if (!setBound)
    {
        vkCmdBindDescriptorSets(commands, record->bindPoint, impl.pipelineLayout, 0, 1, &impl.bindlessSet, 0,
                                nullptr);
        setBound = true;
    }
    m_recording->pipeline = pipeline;
    if (record->bindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS && !record->depthBias)
    {
        m_recording->depthBiasSet = false;
    }
}

void CommandList::setDepthBias(f32 constantFactor, f32 slopeFactor)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    const PipelineRecord* pipeline = impl.pipelines.get(m_recording->pipeline);
    KAY_ASSERT_MSG(pipeline != nullptr && pipeline->depthBias,
                   "setDepthBias without a pipeline made with depthBias bound");
    // No clamp: depthBiasClamp is an optional feature.
    vkCmdSetDepthBias(commands, constantFactor, 0.0f, slopeFactor);
    m_recording->depthBiasSet = true;
}

void CommandList::pushConstantBytes(std::span<const std::byte> data, u32 offset)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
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
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    const BufferRecord* record = impl.buffers.get(buffer);
    KAY_ASSERT_MSG(record != nullptr, "bindIndexBuffer: invalid or stale buffer handle");
    KAY_ASSERT_MSG(record->indexData, "bindIndexBuffer: the buffer was not created with indexData");
    const u64 indexSize = type == IndexType::U16 ? 2 : 4;
    KAY_ASSERT_MSG(offset % indexSize == 0 && offset < record->size,
                   "bindIndexBuffer: the offset must be a multiple of the index size, inside the buffer");
    vkCmdBindIndexBuffer(commands, record->buffer, offset,
                         type == IndexType::U16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
    m_recording->indexBufferBound = true;
}

void CommandList::draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    impl.checkDraw(*m_recording);
    vkCmdDraw(commands, vertexCount, instanceCount, firstVertex, firstInstance);
}

void CommandList::drawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 vertexOffset,
                              u32 firstInstance)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    impl.checkDraw(*m_recording);
    KAY_ASSERT_MSG(m_recording->indexBufferBound, "drawIndexed without an index buffer bound");
    vkCmdDrawIndexed(commands, indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
}

void CommandList::dispatch(u32 groupsX, u32 groupsY, u32 groupsZ)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    KAY_ASSERT_MSG(!m_recording->insideRendering, "dispatch inside a rendering: call endRendering first");
    const PipelineRecord* pipeline = impl.pipelines.get(m_recording->pipeline);
    KAY_ASSERT_MSG(pipeline != nullptr && pipeline->bindPoint == VK_PIPELINE_BIND_POINT_COMPUTE,
                   "dispatch without a compute pipeline bound");
    vkCmdDispatch(commands, groupsX, groupsY, groupsZ);
}

void CommandList::beginTimer(std::string_view name)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    KAY_ASSERT_MSG(!m_recording->isPart, "beginTimer in a part of a rendering");
    if (impl.insideSubmitImmediate)
    {
        return; // no frame to report the time to
    }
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
    impl.gpuProfiler.beginZone(commands, name);
    ++slot.timerCount;
}

void CommandList::endTimer()
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    KAY_ASSERT_MSG(!m_recording->isPart, "endTimer in a part of a rendering");
    if (impl.insideSubmitImmediate)
    {
        return;
    }
    Device::Impl::FrameSlot& slot = impl.frames[impl.frameSlot];
    KAY_ASSERT_MSG(slot.openTimerCount > 0, "endTimer without beginTimer");
    --slot.openTimerCount;
    const u32 timer = slot.openTimers[slot.openTimerCount];
    impl.gpuProfiler.endZone(); // inside the timer, as it began
    if (impl.gpuTimers)
    {
        vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.timestampPool,
                             timerBeginQuery(timer) + 1);
    }
}

void CommandList::beginMarker(std::string_view name)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    KAY_ASSERT_MSG(!m_recording->isPart, "beginMarker in a part of a rendering");
    if (impl.insideSubmitImmediate)
    {
        return; // not part of a frame
    }
    Device::Impl::FrameSlot& slot = impl.frames[impl.frameSlot];
    KAY_ASSERT_MSG(!slot.markerOpen, "beginMarker inside another marker: call endMarker first");
    KAY_ASSERT_MSG(slot.markerCount < kMaxGpuMarkers, "beginMarker: more than {} GPU markers in a frame",
                   kMaxGpuMarkers);
    slot.markerNames[slot.markerCount].assign(name);
    impl.recordMarker(commands, slot.markerCount, /*finished=*/false);
    ++slot.markerCount;
    slot.markerOpen = true;
}

void CommandList::endMarker()
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    KAY_ASSERT_MSG(!m_recording->isPart, "endMarker in a part of a rendering");
    if (impl.insideSubmitImmediate)
    {
        return;
    }
    Device::Impl::FrameSlot& slot = impl.frames[impl.frameSlot];
    KAY_ASSERT_MSG(slot.markerOpen, "endMarker without beginMarker");
    impl.recordMarker(commands, slot.markerCount - 1, /*finished=*/true);
    slot.markerOpen = false;
}

void CommandList::beginDebugLabel(std::string_view name)
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    ++m_recording->openDebugLabels;
    if (!impl.debugUtilsEnabled || vkCmdBeginDebugUtilsLabelEXT == nullptr)
    {
        return;
    }
    // Vulkan takes a null-terminated name.
    std::array<char, 128> text{};
    name.copy(text.data(), text.size() - 1);
    VkDebugUtilsLabelEXT label{};
    label.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT;
    label.pLabelName = text.data();
    vkCmdBeginDebugUtilsLabelEXT(commands, &label);
}

void CommandList::endDebugLabel()
{
    Device::Impl& impl = *m_device;
    const VkCommandBuffer commands = recordingCommands(*m_recording);
    KAY_ASSERT_MSG(m_recording->openDebugLabels > 0, "endDebugLabel without beginDebugLabel");
    --m_recording->openDebugLabels;
    // The same condition as in beginDebugLabel, which does not change while the device lives.
    if (!impl.debugUtilsEnabled || vkCmdEndDebugUtilsLabelEXT == nullptr)
    {
        return;
    }
    vkCmdEndDebugUtilsLabelEXT(commands);
}

CommandList Device::commandList()
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(m_impl->frameInProgress, "commandList is available between beginFrame and endFrame");
    return CommandList(*m_impl, m_impl->recording);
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
    impl.immediateParts.used = 0;
    impl.insideSubmitImmediate = true;
    CommandList commands(impl, impl.recording);
    record(commands);
    KAY_ASSERT_MSG(!impl.recording.insideRendering, "submitImmediate: a rendering was not ended");
    KAY_ASSERT_MSG(impl.recording.openDebugLabels == 0, "submitImmediate: a debug label was not ended");
    impl.insideSubmitImmediate = false;
    const VkCommandBuffer last = impl.recording.commands;
    impl.recording = CommandRecording{};
    impl.submitImmediateCommandsAndWait(last);
    // The commands have run: what `record` destroyed can go, as soon as the frames in flight are done with
    // it.
    for (const PendingDestruction& objects : impl.immediateReleases)
    {
        impl.releaseLater(objects);
    }
    impl.immediateReleases.clear();
    return true;
}

} // namespace kay::rhi

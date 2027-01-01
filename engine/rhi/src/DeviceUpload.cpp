// SPDX-License-Identifier: MIT
// Uploads that do not wait: a queue of requests, copied a little at a time through a ring of staging memory
// by a queue of the GPU that works beside the frames, where there is one. See DeviceImpl.h for the state.
//
// The copies go in batches, at most one per beginFrame. Each batch is a command buffer that ends by
// signalling its number on a timeline semaphore. When the copies run on another family of queues than the
// frames, each resource changes owner: the batch that copies its last bytes releases it, and the first frame
// that begins after the batch has finished acquires it, with a second barrier. Only then the resource can be
// used.
#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <utility>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"

namespace kay::rhi
{
namespace
{

// The smallest piece of a buffer worth a copy of its own.
constexpr u64 kMinBufferChunk = 64ull * 1024;

[[nodiscard]] VkBufferMemoryBarrier2 bufferBarrier(VkBuffer buffer, u64 offset, u64 size)
{
    VkBufferMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.buffer = buffer;
    barrier.offset = offset;
    barrier.size = size;
    return barrier;
}

[[nodiscard]] VkImageMemoryBarrier2 imageBarrier(const TextureRecord& texture, VkImageLayout from,
                                                 VkImageLayout to)
{
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = texture.image;
    barrier.subresourceRange = {texture.aspect, 0, texture.mipLevels, 0, texture.layers};
    return barrier;
}

void recordBarriers(VkCommandBuffer commands, std::span<const VkBufferMemoryBarrier2> buffers,
                    std::span<const VkImageMemoryBarrier2> images)
{
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.bufferMemoryBarrierCount = static_cast<u32>(buffers.size());
    dependency.pBufferMemoryBarriers = buffers.data();
    dependency.imageMemoryBarrierCount = static_cast<u32>(images.size());
    dependency.pImageMemoryBarriers = images.data();
    vkCmdPipelineBarrier2(commands, &dependency);
}

// Ends the copies into a resource, whose `barrier` has everything but the stages: on the queue of the frames
// it is ready for them; otherwise it leaves this queue, and the barrier that acquires it goes in `acquires`.
template <typename Barrier>
void endCopies(Barrier& barrier, VkAccessFlags2 use, bool changesOwner, u32 uploadFamily, u32 graphicsFamily,
               std::vector<Barrier>& acquires)
{
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = use;
    if (!changesOwner)
    {
        return;
    }
    barrier.srcQueueFamilyIndex = uploadFamily;
    barrier.dstQueueFamilyIndex = graphicsFamily;
    Barrier& acquire = acquires.emplace_back(barrier);
    // The semaphore between the two submissions orders them, at every stage: each barrier says only what is
    // on its side.
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_NONE;
    barrier.dstAccessMask = VK_ACCESS_2_NONE;
    acquire.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    acquire.srcAccessMask = VK_ACCESS_2_NONE;
}

} // namespace

std::string_view toString(UploadQueue queue)
{
    switch (queue)
    {
        case UploadQueue::Transfer:
            return "transfer";
        case UploadQueue::Compute:
            return "compute";
        case UploadQueue::Graphics:
            return "graphics";
    }
    return "unknown";
}

bool Device::Impl::createUploadResources()
{
    if (uploadTimeline != VK_NULL_HANDLE)
    {
        return true;
    }
    if (!createMappedBuffer(kUploadRingSize, "Upload ring", uploadRing))
    {
        return false;
    }
    for (UploadBatch& batch : uploadBatches)
    {
        if (batch.pool != VK_NULL_HANDLE)
        {
            continue; // made by an attempt that then failed
        }
        VkCommandPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        poolInfo.queueFamilyIndex = uploadQueueFamily;
        if (!succeeded(vkCreateCommandPool(device.device, &poolInfo, nullptr, &batch.pool),
                       "vkCreateCommandPool (uploads)"))
        {
            return false;
        }
        VkCommandBufferAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocateInfo.commandPool = batch.pool;
        allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocateInfo.commandBufferCount = 1;
        if (!succeeded(vkAllocateCommandBuffers(device.device, &allocateInfo, &batch.commands),
                       "vkAllocateCommandBuffers (uploads)"))
        {
            return false;
        }
    }
    VkSemaphoreTypeCreateInfo timelineType{};
    timelineType.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    timelineType.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo timelineInfo{};
    timelineInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    timelineInfo.pNext = &timelineType;
    return succeeded(vkCreateSemaphore(device.device, &timelineInfo, nullptr, &uploadTimeline),
                     "vkCreateSemaphore (upload timeline)");
}

void Device::Impl::destroyUploadResources()
{
    uploadRequests.clear();
    for (UploadBatch& batch : uploadBatches)
    {
        vkDestroyCommandPool(device.device, batch.pool, nullptr);
        batch = UploadBatch{};
    }
    uploadBatchCount = 0;
    vkDestroySemaphore(device.device, uploadTimeline, nullptr);
    uploadTimeline = VK_NULL_HANDLE;
    if (uploadRing.buffer != VK_NULL_HANDLE)
    {
        freeBuffer(uploadRing.buffer, uploadRing.allocation);
        uploadRing = BufferRecord{};
    }
}

u64 Device::Impl::completedUploadValue() const
{
    if (uploadTimeline == VK_NULL_HANDLE)
    {
        return 0;
    }
    u64 value = 0;
    if (const VkResult result = vkGetSemaphoreCounterValue(device.device, uploadTimeline, &value);
        result != VK_SUCCESS)
    {
        failed("vkGetSemaphoreCounterValue (uploads)", result);
    }
    return value;
}

u64 Device::Impl::uploadSpace(u64 minimum)
{
    KAY_ASSERT(minimum <= kUploadRingSize);
    const u64 free = kUploadRingSize - (uploadHead - uploadTail);
    const u64 toEnd = kUploadRingSize - uploadHead % kUploadRingSize;
    if (toEnd >= minimum)
    {
        const u64 space = std::min(free, toEnd);
        return space >= minimum ? space : 0;
    }
    // The last bytes of the ring are too few: they are left out, and the copy goes to its start.
    if (free < toEnd + minimum)
    {
        return 0;
    }
    uploadHead += toEnd;
    return free - toEnd;
}

void Device::Impl::advanceUpload(UploadRequest& request, u64 bytes, u64& budget)
{
    uploadHead = alignUp(uploadHead + bytes, kStagingAlignment);
    request.bytesLeft -= bytes;
    pendingUploadBytes -= bytes;
    budget -= std::min(budget, bytes);
}

bool Device::Impl::stageBuffer(UploadRequest& request, UploadBatch& batch, u64& budget)
{
    BufferRecord& record = *buffers.get(request.buffer);
    record.uploadValue = batch.value;
    while (request.copied < request.data.size())
    {
        const u64 left = request.data.size() - request.copied;
        const u64 space = budget > 0 ? uploadSpace(std::min(left, kMinBufferChunk)) : 0;
        if (space == 0)
        {
            return false;
        }
        const u64 bytes = std::min({left, space, std::max(budget, kMinBufferChunk)});
        const u64 ringOffset = uploadHead % kUploadRingSize;
        std::memcpy(uploadRing.mapped + ringOffset, request.data.data() + request.copied,
                    static_cast<usize>(bytes));
        VkBufferCopy region{};
        region.srcOffset = ringOffset;
        region.dstOffset = request.offset + request.copied;
        region.size = bytes;
        vkCmdCopyBuffer(batch.commands, uploadRing.buffer, record.buffer, 1, &region);
        request.copied += bytes;
        advanceUpload(request, bytes, budget);
    }
    VkBufferMemoryBarrier2 barrier = bufferBarrier(record.buffer, request.offset, request.data.size());
    endCopies(barrier, VK_ACCESS_2_MEMORY_READ_BIT, uploadChangesOwner(), uploadQueueFamily,
              graphicsQueueFamily, batch.bufferAcquires);
    recordBarriers(batch.commands, {&barrier, 1}, {});
    return true;
}

bool Device::Impl::stageTexture(UploadRequest& request, UploadBatch& batch, u64& budget)
{
    TextureRecord& record = *textures.get(request.texture);
    record.uploadValue = batch.value;
    if (record.layout == VK_IMAGE_LAYOUT_UNDEFINED)
    {
        VkImageMemoryBarrier2 barrier =
            imageBarrier(record, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        recordBarriers(batch.commands, {}, {&barrier, 1});
        record.layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    }
    for (; request.level < record.mipLevels; ++request.level, request.row = 0)
    {
        const LevelLayout level = levelLayout(record, request.level);
        while (request.row < level.rowCount)
        {
            // Of the face, in a cubemap.
            const u32 rowsLeft = level.layerRowCount - request.row % level.layerRowCount;
            // As few rows as the queue can copy at a time.
            const u32 fewest = std::min(rowsLeft, uploadRowGranularity);
            const u64 space = budget > 0 ? uploadSpace(level.rowBytes * fewest) : 0;
            if (space == 0)
            {
                return false;
            }
            const u64 fitting = std::min(space, std::max(budget, level.rowBytes * fewest)) / level.rowBytes;
            auto rows = static_cast<u32>(std::min<u64>(rowsLeft, fitting));
            if (rows < rowsLeft)
            {
                rows -= rows % uploadRowGranularity;
            }
            const u64 bytes = level.rowBytes * rows;
            const u64 ringOffset = uploadHead % kUploadRingSize;
            std::memcpy(uploadRing.mapped + ringOffset,
                        request.levels[request.level].data() + level.rowBytes * request.row,
                        static_cast<usize>(bytes));
            const VkBufferImageCopy region = rowCopy(record, request.level, request.row, rows, ringOffset);
            vkCmdCopyBufferToImage(batch.commands, uploadRing.buffer, record.image,
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            request.row += rows;
            advanceUpload(request, bytes, budget);
        }
    }
    VkImageMemoryBarrier2 barrier =
        imageBarrier(record, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    endCopies(barrier, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, uploadChangesOwner(), uploadQueueFamily,
              graphicsQueueFamily, batch.imageAcquires);
    recordBarriers(batch.commands, {}, {&barrier, 1});
    record.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return true;
}

void Device::Impl::startUploads(u64 budget)
{
    if (uploadRequests.empty() || uploadBatchCount == uploadBatches.size() || uploadSpace(1) == 0)
    {
        return;
    }
    KAY_PROFILE_ZONE("Start uploads");
    UploadBatch& batch = uploadBatches[(firstUploadBatch + uploadBatchCount) % uploadBatches.size()];
    if (const VkResult reset = vkResetCommandPool(device.device, batch.pool, 0); reset != VK_SUCCESS)
    {
        failed("vkResetCommandPool (uploads)", reset);
    }
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (const VkResult begun = vkBeginCommandBuffer(batch.commands, &beginInfo); begun != VK_SUCCESS)
    {
        failed("vkBeginCommandBuffer (uploads)", begun);
    }
    batch.value = submittedUploads + 1;
    batch.finishedRequests = 0;
    batch.bufferAcquires.clear();
    batch.imageAcquires.clear();

    while (!uploadRequests.empty())
    {
        UploadRequest& request = uploadRequests.front();
        const bool finished = request.buffer.isValid() ? stageBuffer(request, batch, budget)
                                                       : stageTexture(request, batch, budget);
        if (!finished)
        {
            break;
        }
        batch.lastRequest = request.id;
        ++batch.finishedRequests;
        stagedRequest = request.id;
        uploadRequests.pop_front(); // its owner lets the data go
    }
    batch.ringEnd = uploadHead;

    if (const VkResult ended = vkEndCommandBuffer(batch.commands); ended != VK_SUCCESS)
    {
        failed("vkEndCommandBuffer (uploads)", ended);
    }
    VkCommandBufferSubmitInfo commandInfo{};
    commandInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commandInfo.commandBuffer = batch.commands;
    VkSemaphoreSubmitInfo signalInfo{};
    signalInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signalInfo.semaphore = uploadTimeline;
    signalInfo.value = batch.value;
    signalInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commandInfo;
    submit.signalSemaphoreInfoCount = 1;
    submit.pSignalSemaphoreInfos = &signalInfo;
    if (const VkResult submitted = vkQueueSubmit2(uploadQueue, 1, &submit, VK_NULL_HANDLE);
        submitted != VK_SUCCESS)
    {
        failed("vkQueueSubmit2 (uploads)", submitted);
    }
    submittedUploads = batch.value;
    ++uploadBatchCount;
    if (!uploadChangesOwner() && batch.finishedRequests > 0)
    {
        // The same queue runs the frames after these copies, and their barriers cover them.
        usableRequest = batch.lastRequest;
    }
}

u64 Device::Impl::finishUploads(VkCommandBuffer commands, u64 completed)
{
    u64 acquired = 0;
    while (uploadBatchCount > 0 && uploadBatches[firstUploadBatch].value <= completed)
    {
        UploadBatch& batch = uploadBatches[firstUploadBatch];
        if (!batch.bufferAcquires.empty() || !batch.imageAcquires.empty())
        {
            KAY_ASSERT(commands != VK_NULL_HANDLE);
            recordBarriers(commands, batch.bufferAcquires, batch.imageAcquires);
            acquired = batch.value;
            batch.bufferAcquires.clear();
            batch.imageAcquires.clear();
        }
        if (batch.finishedRequests > 0)
        {
            usableRequest = std::max(usableRequest, batch.lastRequest);
        }
        uploadTail = batch.ringEnd;
        batch.finishedRequests = 0;
        firstUploadBatch = (firstUploadBatch + 1) % static_cast<u32>(uploadBatches.size());
        --uploadBatchCount;
    }
    return acquired;
}

void Device::Impl::continueUploads()
{
    finishUploadsNow();
    startUploads(uploadBytesPerFrame);
}

void Device::Impl::finishUploadsNow()
{
    // Read once: a batch that finishes a moment later waits for the next call.
    const u64 completed = completedUploadValue();
    const bool toAcquire =
        uploadChangesOwner() && uploadBatchCount > 0 && uploadBatches[firstUploadBatch].value <= completed;
    if (toAcquire && !beginImmediateCommands())
    {
        return; // logged: the next call tries again
    }
    const u64 acquired = finishUploads(toAcquire ? immediateCommands : VK_NULL_HANDLE, completed);
    immediateUploadWait = std::max(immediateUploadWait, acquired);
    // What was destroyed while it was being copied.
    collectGarbage();
}

bool Device::Impl::isUploading(BufferHandle buffer, u64 offset, u64 size) const
{
    const auto overlaps = [offset, size](u64 otherOffset, u64 otherSize)
    {
        return offset < otherOffset + otherSize && otherOffset < offset + size;
    };
    if (std::ranges::any_of(
            uploadRequests, [&](const UploadRequest& request)
            { return request.buffer == buffer && overlaps(request.offset, request.data.size()); }))
    {
        return true;
    }
    const VkBuffer object = buffers.get(buffer)->buffer;
    return std::ranges::any_of(
        uploadBatches,
        [&](const UploadBatch& batch)
        {
            return std::ranges::any_of(
                batch.bufferAcquires, [&](const VkBufferMemoryBarrier2& barrier)
                { return barrier.buffer == object && overlaps(barrier.offset, barrier.size); });
        });
}

bool Device::Impl::isUploading(TextureHandle texture) const
{
    if (std::ranges::any_of(uploadRequests,
                            [texture](const UploadRequest& request) { return request.texture == texture; }))
    {
        return true;
    }
    const VkImage object = textures.get(texture)->image;
    return std::ranges::any_of(uploadBatches,
                               [object](const UploadBatch& batch)
                               {
                                   return std::ranges::any_of(batch.imageAcquires,
                                                              [object](const VkImageMemoryBarrier2& barrier)
                                                              { return barrier.image == object; });
                               });
}

void Device::Impl::cancelUploads(BufferHandle buffer, TextureHandle texture)
{
    std::erase_if(uploadRequests,
                  [&](const UploadRequest& request)
                  {
                      const bool cancelled = (buffer.isValid() && request.buffer == buffer) ||
                                             (texture.isValid() && request.texture == texture);
                      if (cancelled)
                      {
                          pendingUploadBytes -= request.bytesLeft;
                      }
                      return cancelled;
                  });
    // Nobody will use it: it stays with the queue that copied into it, until it is destroyed.
    const VkBuffer goneBuffer = buffer.isValid() ? buffers.get(buffer)->buffer : VK_NULL_HANDLE;
    const VkImage goneImage = texture.isValid() ? textures.get(texture)->image : VK_NULL_HANDLE;
    for (UploadBatch& batch : uploadBatches)
    {
        std::erase_if(batch.bufferAcquires, [goneBuffer](const VkBufferMemoryBarrier2& barrier)
                      { return barrier.buffer == goneBuffer; });
        std::erase_if(batch.imageAcquires, [goneImage](const VkImageMemoryBarrier2& barrier)
                      { return barrier.image == goneImage; });
    }
}

UploadTicket Device::Impl::queueUpload(UploadRequest request)
{
    request.id = nextUploadRequest++;
    request.bytesLeft = request.data.size();
    for (const std::span<const std::byte> level : request.levels)
    {
        request.bytesLeft += level.size();
    }
    pendingUploadBytes += request.bytesLeft;
    const UploadTicket ticket{request.id};
    uploadRequests.push_back(std::move(request));
    return ticket;
}

UploadTicket Device::uploadBufferAsync(BufferHandle buffer, u64 offset, std::span<const std::byte> data,
                                       std::shared_ptr<const void> owner)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const BufferRecord* record = impl.buffers.get(buffer);
    KAY_ASSERT_MSG(record != nullptr, "uploadBufferAsync: invalid or stale buffer handle");
    if (data.empty() || offset > record->size || data.size() > record->size - offset)
    {
        logError("uploadBufferAsync: {} bytes at offset {} for a buffer of {} bytes", data.size(), offset,
                 record->size);
        return {};
    }
    if (!impl.createUploadResources())
    {
        return {}; // logged
    }
    UploadRequest request;
    request.buffer = buffer;
    request.offset = offset;
    request.data = data;
    request.owner = std::move(owner);
    return impl.queueUpload(std::move(request));
}

UploadTicket Device::uploadTextureAsync(TextureHandle texture,
                                        std::span<const std::span<const std::byte>> levels,
                                        std::shared_ptr<const void> owner)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const TextureRecord* record = impl.liveTexture(texture);
    KAY_ASSERT_MSG(record != nullptr, "uploadTextureAsync: invalid or stale texture handle");
    KAY_ASSERT_MSG(hasUsage(record->usage, TextureUsage::Sampled) && record->samples == 1,
                   "uploadTextureAsync needs a Sampled texture of one sample");
    KAY_ASSERT_MSG(record->layout == VK_IMAGE_LAYOUT_UNDEFINED && !impl.isUploading(texture),
                   "uploadTextureAsync: the texture has already been written");
    if (levels.size() != record->mipLevels)
    {
        logError("uploadTextureAsync: {} levels for a texture with {}", levels.size(), record->mipLevels);
        return {};
    }
    for (u32 level = 0; level < record->mipLevels; ++level)
    {
        const u64 bytes = levelLayout(*record, level).bytes();
        if (levels[level].size() != bytes)
        {
            logError("uploadTextureAsync: level {} has {} bytes, not {}", level, bytes, levels[level].size());
            return {};
        }
    }
    if (!impl.createUploadResources())
    {
        return {}; // logged
    }
    UploadRequest request;
    request.texture = texture;
    request.levels.assign(levels.begin(), levels.end());
    request.owner = std::move(owner);
    return impl.queueUpload(std::move(request));
}

bool Device::isUploadComplete(UploadTicket ticket) const
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(ticket.isValid(), "isUploadComplete: the upload was refused");
    const Impl& impl = *m_impl;
    if (ticket.id <= impl.usableRequest)
    {
        return true;
    }
    // Copied, and not usable yet; or still in the queue. One that is in neither place was cancelled.
    return ticket.id > impl.stagedRequest &&
           !std::ranges::binary_search(impl.uploadRequests, ticket.id, {}, &UploadRequest::id);
}

void Device::updateUploads()
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(!m_impl->frameInProgress, "updateUploads: beginFrame has already done it for this frame");
    m_impl->continueUploads();
}

void Device::waitForUploads()
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_PROFILE_ZONE("Wait for uploads");
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(!impl.frameInProgress, "waitForUploads cannot run between beginFrame and endFrame");
    while (!impl.uploadRequests.empty() || impl.uploadBatchCount > 0)
    {
        impl.startUploads(kUploadRingSize);
        VkSemaphoreWaitInfo waitInfo{};
        waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        waitInfo.semaphoreCount = 1;
        waitInfo.pSemaphores = &impl.uploadTimeline;
        waitInfo.pValues = &impl.uploadBatches[impl.firstUploadBatch].value;
        if (const VkResult waited =
                vkWaitSemaphores(impl.device.device, &waitInfo, std::numeric_limits<u64>::max());
            waited != VK_SUCCESS)
        {
            impl.failed("Waiting for uploads", waited);
        }
        impl.finishUploadsNow();
    }
}

UploadStats Device::uploadStats() const
{
    KAY_ASSERT(m_impl != nullptr);
    const Impl& impl = *m_impl;
    UploadStats stats;
    stats.pendingBytes = impl.pendingUploadBytes;
    stats.bytesPerFrame = impl.uploadBytesPerFrame;
    stats.pendingUploads = static_cast<u32>(impl.uploadRequests.size());
    for (u32 i = 0; i < impl.uploadBatchCount && impl.uploadChangesOwner(); ++i)
    {
        stats.pendingUploads +=
            impl.uploadBatches[(impl.firstUploadBatch + i) % impl.uploadBatches.size()].finishedRequests;
    }
    return stats;
}

UploadQueue Device::uploadQueue() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->uploadQueueKind;
}

void Device::setUploadBytesPerFrame(u64 bytes)
{
    KAY_ASSERT(m_impl != nullptr);
    m_impl->uploadBytesPerFrame = std::max<u64>(bytes, 1);
}

} // namespace kay::rhi

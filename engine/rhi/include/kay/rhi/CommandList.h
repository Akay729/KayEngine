// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>

#include "kay/core/Types.h"
#include "kay/rhi/Bindless.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::rhi
{

struct CommandRecording; // private to rhi

// What a texture is about to be used for. A barrier (CommandList::barriers, CommandList::transition) moves a
// texture into a state; each state needs the matching usage (TextureUsage).
enum class TextureState : u8
{
    ShaderRead,      // sampled by shaders (Sampled)
    ColorAttachment, // drawn into as a color target (ColorAttachment)
    DepthAttachment, // the depth target, tested and written (DepthAttachment)
    Storage,         // read and written by shaders as a storage texture (Storage)
};

// One texture's move into a new state, recorded together with others by CommandList::barriers.
struct TextureBarrier
{
    TextureHandle texture;
    TextureState state = TextureState::ShaderRead; // the state after the barrier
    // The current contents are not needed: the GPU may drop them instead of carrying them into the new state,
    // which saves work on some GPUs. For a target about to be cleared or drawn over entirely. The barrier
    // still waits for the work that used the texture before.
    bool discard = false;
};

// What happens to a target's contents when a rendering begins.
enum class LoadOp : u8
{
    Load,     // kept
    Clear,    // cleared to the clear value
    DontCare, // undefined: use it when every pixel will be drawn over
};

struct ColorTarget
{
    // Invalid: this slot and the ones after it have no target.
    TextureHandle texture;
    LoadOp load = LoadOp::Clear;
    std::array<f32, 4> clearColor{0.0f, 0.0f, 0.0f, 1.0f}; // linear, like everything shaders write
    // For a multisampled target: a texture of one sample, of the same size and format and in the
    // ColorAttachment state, that gets the average of each pixel's samples when the rendering ends. Its
    // previous contents are lost. Invalid: none.
    TextureHandle resolve;
};

struct DepthTarget
{
    // Invalid: no depth target.
    TextureHandle texture;
    LoadOp load = LoadOp::Clear;
    f32 clearDepth = 0.0f; // the far plane, with reversed Z
    // As ColorTarget::resolve, in the DepthAttachment state: it gets the depth of each pixel's sample 0, the
    // one mode every GPU supports.
    TextureHandle resolve;
};

// The most parts of a rendering (RenderingDesc::parts).
inline constexpr u32 kMaxRenderingParts = 64;

struct RenderingDesc
{
    // The color targets, from the first; the first invalid texture ends the list.
    std::array<ColorTarget, kMaxColorTargets> colorTargets{};
    DepthTarget depthTarget;
    // The part of the targets that is drawn, from their top-left corner, in pixels: the viewport, the
    // scissor, the clears and the resolves stay within it, and the rest keeps what it had. 0: all of them.
    // For images kept as large as they may ever be, of which each frame uses what it needs.
    u32 width = 0;
    u32 height = 0;
    // More than 0, at most kMaxRenderingParts: the draws come in this many parts, each recorded into a list
    // of its own (CommandList::beginPart), so that several threads can record them at once. The list that
    // begins the rendering records nothing until endRendering. Worth it for hundreds of draws: a part costs
    // a command buffer.
    u32 parts = 0;
};

enum class IndexType : u8
{
    U16,
    U32,
};

// Records GPU commands: the commands of the current frame (Device::commandList) or of
// Device::submitImmediate. A small handle to the device, cheap to copy; it records only while its frame or
// its submitImmediate lasts.
//
// Barriers are explicit: a texture must be moved into the right state before it is drawn into, read or
// written, and again after it has been written and before it is used once more. The render graph
// (kay/render/RenderGraph.h) computes them from what each pass declares. The swapchain image is already in
// the ColorAttachment state when beginFrame returns. A buffer that shaders write needs them too
// (bufferBarriers), recorded by whoever writes it: the graph knows textures only. Misuse is a programming
// error (assert): drawing outside a rendering, without a pipeline, with targets the pipeline was not made
// for, or into a texture in the wrong state.
//
// Threads: the list of the frame and that of submitImmediate belong to the main thread. The parts of a
// rendering (RenderingDesc::parts) can be recorded on any thread, each part by one thread; meanwhile nothing
// may create or destroy buffers, textures or pipelines.
class CommandList
{
public:
    // Records the barriers, all in one command. After them each texture is in its new state: the work
    // recorded before that used the texture has finished with it, and that work's writes are visible. rhi
    // knows the state each texture is in, so a barrier waits only for the stages of that state, for example
    // only for the color output after ColorAttachment. Each texture at most once per call; outside renderings
    // only.
    void barriers(std::span<const TextureBarrier> textures);
    // One barrier that keeps the contents.
    void transition(TextureHandle texture, TextureState state);
    // The state the commands recorded so far leave the texture in; nullopt while its contents are undefined
    // (nothing has moved it into a state yet).
    [[nodiscard]] std::optional<TextureState> textureState(TextureHandle texture) const;

    // Records one barrier for each buffer, all in one command, for buffers that shaders write. Buffers have
    // no state to move into: after the barrier the work recorded before, in this frame and in the earlier
    // ones, has finished with them, and what shaders wrote is visible to shaders, to the index buffer
    // bindings of a buffer with indexData, and, in Readback memory, to the CPU once the GPU has finished the
    // commands. It belongs between a dispatch or a draw that writes a buffer and whatever reads or writes it
    // again, and between a read and a write that follows it. Outside renderings only.
    void bufferBarriers(std::span<const BufferHandle> buffers);

    // Starts drawing into the targets, which must be in the ColorAttachment or DepthAttachment state, have
    // one mip level, the same size and the same samples. The viewport and the scissor cover the whole
    // targets, or the part of RenderingDesc::width and height; the viewport has a negative height, so Y goes
    // up as in normalized device coordinates (ARCHITECTURE.md §4).
    void beginRendering(const RenderingDesc& desc);
    // With RenderingDesc::parts, every part must have ended: the GPU runs them in the order of their numbers,
    // whatever the order they were recorded in. Afterwards no pipeline and no index buffer is bound.
    void endRendering();
    // In a rendering with RenderingDesc::parts: the list that records part `part`, numbered from 0, from any
    // thread. Each part begins once. It starts with the whole targets as viewport and scissor and with
    // nothing bound, and takes draws only: no barriers, dispatches, GPU timers or GPU markers.
    [[nodiscard]] CommandList beginPart(u32 part) const;
    // On the list of a part, by the thread that recorded it: the part is complete.
    void endPart();
    // Limits the draws that follow to a rectangle of the targets, in pixels from their top-left corner (the
    // rows of the image, whatever the viewport's direction): pixels outside it are not touched. The rectangle
    // is clipped to the targets, and an empty one lets nothing through. Inside a rendering, until the next
    // setScissor or the end of the rendering.
    void setScissor(u32 x, u32 y, u32 width, u32 height);

    // Binds a pipeline and, with it, the bindless descriptor set.
    void bindPipeline(PipelineHandle pipeline);
    // The depth bias of the draws that follow, with pipelines made with depthBias: each fragment's depth
    // moves by `constantFactor` times the smallest difference the depth format resolves at that depth, plus
    // `slopeFactor` times the depth slope of its triangle, in depth per pixel. With reversed Z, negative
    // factors move it away from the camera, as a shadow map wants. It lasts until the next setDepthBias, or
    // until a pipeline without depthBias is bound.
    void setDepthBias(f32 constantFactor, f32 slopeFactor);
    // Writes push constants, read by every stage: offset and size are multiples of 4 and stay within
    // kPushConstantSize bytes.
    void pushConstantBytes(std::span<const std::byte> data, u32 offset = 0);
    template <typename T>
    void pushConstants(const T& data, u32 offset = 0)
    {
        static_assert(std::is_trivially_copyable_v<T>, "push constants are copied byte by byte");
        static_assert(sizeof(T) <= kPushConstantSize, "push constants are at most kPushConstantSize bytes");
        pushConstantBytes(std::as_bytes(std::span(&data, 1)), offset);
    }

    // The buffer must have been created with indexData; `offset` is a multiple of the index size.
    void bindIndexBuffer(BufferHandle buffer, IndexType type = IndexType::U16, u64 offset = 0);
    void draw(u32 vertexCount, u32 instanceCount = 1, u32 firstVertex = 0, u32 firstInstance = 0);
    void drawIndexed(u32 indexCount, u32 instanceCount = 1, u32 firstIndex = 0, i32 vertexOffset = 0,
                     u32 firstInstance = 0);
    // Runs a compute pipeline over groupsX * groupsY * groupsZ workgroups. Outside renderings only.
    void dispatch(u32 groupsX, u32 groupsY = 1, u32 groupsZ = 1);

    // GPU timers: beginTimer starts timing the GPU work recorded until the matching endTimer, and the result
    // arrives in Device::frameTimings once the GPU has finished the frame. Timers nest, can start and end
    // inside or outside renderings, and must all end before endFrame; at most kMaxGpuTimers per frame. Each
    // timestamp waits for all the work recorded before it, so consecutive timers do not overlap. They record
    // nothing in submitImmediate, which has no frame to report to, and when the GPU cannot time its work
    // (Device::gpuTimersSupported).
    void beginTimer(std::string_view name);
    void endTimer();

    // GPU markers: the GPU notes when it begins and when it has finished the work recorded between the two,
    // so that after a lost device the log says where it was (Device::gpuProgress). One after the other, never
    // one inside another; at most kMaxGpuMarkers per frame, and all ended before endFrame. The render graph
    // puts one around each pass. They make no work wait. They record nothing in submitImmediate, and without
    // the driver's support (Device::gpuMarkersSupported).
    void beginMarker(std::string_view name);
    void endMarker();

    // Debug labels: a named region of commands, shown by RenderDoc and in validation messages. Labels nest;
    // each one must end in the frame or submitImmediate where it began. They record nothing when Vulkan's
    // debug utilities are not available. Names longer than 127 bytes are cut.
    void beginDebugLabel(std::string_view name);
    void endDebugLabel();

private:
    friend class Device;
    CommandList(Device::Impl& device, CommandRecording& recording)
        : m_device(&device), m_recording(&recording)
    {
    }

    Device::Impl* m_device;
    CommandRecording* m_recording; // of the frame, of submitImmediate or of a part of a rendering
};

} // namespace kay::rhi

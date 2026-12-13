// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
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

// What a texture is about to be used for. CommandList::transition moves a texture into a state; each state
// needs the matching usage (TextureUsage).
enum class TextureState : u8
{
    ShaderRead,      // sampled by shaders (Sampled)
    ColorAttachment, // drawn into as a color target (ColorAttachment)
    DepthAttachment, // the depth target, tested and written (DepthAttachment)
    Storage,         // read and written by shaders as a storage texture (Storage)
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
};

struct DepthTarget
{
    // Invalid: no depth target.
    TextureHandle texture;
    LoadOp load = LoadOp::Clear;
    f32 clearDepth = 0.0f; // the far plane, with reversed Z
};

struct RenderingDesc
{
    // The color targets, from the first; the first invalid texture ends the list.
    std::array<ColorTarget, kMaxColorTargets> colorTargets{};
    DepthTarget depthTarget;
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
// Transitions are explicit until the render graph computes them (M3): a texture must be moved into the right
// state before it is drawn into, read or written. The swapchain image is already in the ColorAttachment state
// when beginFrame returns. Misuse is a programming error (assert): drawing outside a rendering, without a
// pipeline, with targets the pipeline was not made for, or into a texture in the wrong state.
class CommandList
{
public:
    // Records a barrier after which the texture is in `state`: everything recorded before has finished with
    // it. Outside renderings only.
    void transition(TextureHandle texture, TextureState state);

    // Starts drawing into the targets, which must be in the ColorAttachment or DepthAttachment state, have
    // one mip level and the same size. The viewport and the scissor cover the whole targets; the viewport has
    // a negative height, so Y goes up as in normalized device coordinates (ARCHITECTURE.md §4).
    void beginRendering(const RenderingDesc& desc);
    void endRendering();

    // Binds a pipeline and, with it, the bindless descriptor set.
    void bindPipeline(PipelineHandle pipeline);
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
    // inside or outside renderings, and must all end before endFrame. Frames only (not submitImmediate), at
    // most kMaxGpuTimers per frame. Each timestamp waits for all the work recorded before it, so consecutive
    // timers do not overlap. When the GPU cannot time its work (Device::gpuTimersSupported) they record
    // nothing.
    void beginTimer(std::string_view name);
    void endTimer();

private:
    friend class Device;
    explicit CommandList(Device::Impl& device) : m_device(&device) {}

    Device::Impl* m_device;
};

} // namespace kay::rhi

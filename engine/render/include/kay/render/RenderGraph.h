// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "kay/core/Handle.h"
#include "kay/core/LinearArena.h"
#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderSettings.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay
{
class JobSystem;
}

namespace kay::render
{

class RenderGraph;
class TexturePool;

struct GraphTextureTag;
// A texture of a RenderGraph, imported or temporary. Valid in the graph that returned it until the graph's
// next clear: using it afterwards is a programming error (assert).
using GraphTexture = Handle<GraphTextureTag>;

// A temporary texture: it exists only while the graph executes, and comes from a TexturePool.
struct TransientTextureDesc
{
    u32 width = 0;
    u32 height = 0;
    rhi::Format format = rhi::Format::Rgba16Float;
    // Usages beyond those of the passes, which the graph works out on its own: for example CopySource, to
    // read the texture back in a test.
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
    // Shown by RenderDoc and in validation messages. createTexture copies it.
    std::string_view debugName;
    // Samples per pixel (rhi::TextureDesc::samples): more than 1 for a multisampled target, which a pass
    // resolves into a texture of one sample (PassBuilder::resolve).
    u32 samples = 1;
    // The size the texture has on the GPU, when it is not `width` x `height`: at least as large. The passes
    // draw only into the top-left corner of `width` x `height` pixels, and the rest is undefined. An image
    // whose size changes from frame to frame (RenderSettings::dynamicResolution) reserves the largest, and no
    // frame creates a texture. 0: no more than it uses.
    u32 reservedWidth = 0;
    u32 reservedHeight = 0;
};

// A barrier computed by RenderGraph::compile: before a pass, or after the last one.
struct GraphBarrier
{
    GraphTexture texture;
    rhi::TextureState state = rhi::TextureState::ShaderRead; // the state after the barrier
    bool discard = false;                                    // see rhi::TextureBarrier

    friend bool operator==(const GraphBarrier&, const GraphBarrier&) = default;
};

// Declares what a pass uses; RenderGraph::addPass returns it. The calls chain, and execute ends the chain. It
// works on the last pass added only, and a texture can appear once per pass.
class PassBuilder
{
public:
    // The pass samples the texture in shaders (ShaderRead state).
    PassBuilder& read(GraphTexture texture);
    // The pass writes the texture as a storage texture in shaders, and may read it too (Storage state).
    PassBuilder& write(GraphTexture texture);
    // The pass draws into the texture, its next color target (at most rhi::kMaxColorTargets). Clear and
    // DontCare drop the previous contents. The clear color is linear.
    PassBuilder& colorAttachment(GraphTexture texture, rhi::LoadOp load = rhi::LoadOp::Load,
                                 std::array<f32, 4> clearColor = {0.0f, 0.0f, 0.0f, 1.0f});
    // The pass tests and writes the texture as its depth target. The default clear value is the far plane of
    // the reversed Z.
    PassBuilder& depthAttachment(GraphTexture texture, rhi::LoadOp load = rhi::LoadOp::Load,
                                 f32 clearDepth = 0.0f);
    // At the end of the pass, `attachment`, one of its multisampled attachments declared before, is resolved
    // into `destination`, a texture of one sample of the same format and size: the average of each pixel's
    // samples for a color attachment, sample 0 for the depth attachment (rhi::ColorTarget::resolve). The
    // pass writes all of `destination`, whose previous contents are lost.
    PassBuilder& resolve(GraphTexture attachment, GraphTexture destination);
    // The function that records the pass's commands. With attachments it runs inside a rendering into them,
    // which the graph begins and ends; without, outside renderings (compute). A pass with no function only
    // clears its attachments. The graph keeps the function, with what it captures, in memory that it reuses
    // at every frame. Nothing destroys it: it can capture values, pointers and references, not a type with a
    // destructor, such as a std::vector or a std::string.
    template <typename Function>
    void execute(Function function);
    // As execute, for a pass with attachments that records `drawCount` draws, numbered from 0:
    // function(commands, begin, end) records those from `begin` to `end` (excluded). When they are many the
    // graph splits them between several threads (GraphRecording) and calls the function once for each part,
    // at the same time: every call binds all it needs, as if it were the first, and changes nothing that the
    // others read. The GPU runs the draws in the order of their numbers in any case.
    template <typename Function>
    void executeDraws(u32 drawCount, Function function);

private:
    friend class RenderGraph;
    PassBuilder(RenderGraph& graph, u32 pass) : m_graph(&graph), m_pass(pass) {}

    // `invoke` calls the function that `closure` points to.
    void setFunction(void* closure, void (*invoke)(void*, rhi::CommandList&));
    void setDrawFunction(u32 drawCount, const void* closure,
                         void (*invoke)(const void*, rhi::CommandList&, u32, u32));

    RenderGraph* m_graph;
    u32 m_pass;
};

// How RenderGraph::execute records the passes with many draws (PassBuilder::executeDraws). The image is the
// same in any case: only the CPU time changes.
struct GraphRecording
{
    // The threads that record them. nullptr, or a job system with one thread: the calling thread records
    // everything.
    JobSystem* jobs = nullptr;
    // The fewest draws given to a thread: a pass with less than twice as many is recorded by the calling
    // thread, since waking the others would cost more than it saves.
    u32 minDrawsPerPart = RecordingSettings{}.minDrawsPerPart;
};

// The GPU work of a frame as a list of passes, each declaring the textures it reads and writes. The graph
// records the barriers between the passes and takes the temporary textures from a TexturePool; the passes run
// in the order they were added. Each pass gets a GPU timer (CommandList::beginTimer), a GPU marker
// (CommandList::beginMarker) and a debug label with its name, and the graph measures the CPU time of its
// recording (passCpuMilliseconds). Every frame:
//
//     graph.clear();
//     const GraphTexture backbuffer =
//         graph.importTexture(device.backbuffer(), rhi::TextureState::ColorAttachment, "Backbuffer");
//     const GraphTexture depth = graph.createTexture({width, height, rhi::Format::D32Float, {}, "Depth"});
//     graph.addPass("Cube")
//         .colorAttachment(backbuffer, rhi::LoadOp::Clear, background)
//         .depthAttachment(depth, rhi::LoadOp::Clear)
//         .execute([&](rhi::CommandList& commands) { /* bind a pipeline, draw */ });
//     if (!graph.execute(pool, commands)) { /* a temporary texture could not be created */ }
//
// Keep the graph between frames: clear keeps its memory. Misuse is a programming error (assert), for example
// reading a temporary texture before a pass has written it, or using one texture twice in a pass.
class RenderGraph
{
public:
    RenderGraph() = default;
    RenderGraph(const RenderGraph&) = delete;
    RenderGraph& operator=(const RenderGraph&) = delete;
    RenderGraph(RenderGraph&&) noexcept = default;
    RenderGraph& operator=(RenderGraph&&) noexcept = default;
    ~RenderGraph() = default;

    // Brings in a texture that lives outside the graph, such as the backbuffer or a texture kept between
    // frames. `state` is the state it is in when the graph executes (CommandList::textureState), and the
    // graph leaves it in that state at the end. In a state that can be written (ColorAttachment,
    // DepthAttachment, Storage) the work before the graph may have written it, so its first use waits for
    // that work. A texture just created, which has never been in a state, goes into `state` before the
    // passes, with its contents undefined: its first use should be a write.
    [[nodiscard]] GraphTexture importTexture(rhi::TextureHandle texture, rhi::TextureState state,
                                             std::string_view name);
    // Declares a temporary texture, with one mip level. Its contents are undefined until a pass writes them:
    // its first use must be a write, or an attachment that does not Load. Its usages are those of the passes,
    // plus desc.extraUsage. A temporary texture that no pass uses gets no texture.
    [[nodiscard]] GraphTexture createTexture(const TransientTextureDesc& desc);
    // The size that a temporary texture has on the GPU, and {0, 0} for an imported one: what another texture
    // used at the same size should reserve.
    [[nodiscard]] platform::Extent2D reservedSize(GraphTexture texture) const;
    // What part of each side of it the passes use, more than 0 and at most 1: what the shaders that read it
    // by coordinates from 0 to 1 multiply them by (samplePart in shaders/common/bindless.slang). 1 for an
    // imported texture.
    [[nodiscard]] std::array<f32, 2> usedPart(GraphTexture texture) const;
    // Adds a pass, which runs after the ones added before it.
    [[nodiscard]] PassBuilder addPass(std::string_view name);

    // Works out the barriers and the usages. execute calls it when the graph has changed since the last
    // call; call it directly to inspect the result.
    void compile();
    // After compile: the barriers recorded before pass `pass` (numbered from 0 in the order of addPass), and
    // after the last pass, those that bring the imported textures back to their state.
    [[nodiscard]] std::span<const GraphBarrier> barriersBefore(u32 pass) const;
    [[nodiscard]] std::span<const GraphBarrier> finalBarriers() const;
    // After compile: the usages the passes need; a temporary texture is created with them and its
    // extraUsage.
    [[nodiscard]] rhi::TextureUsage textureUsage(GraphTexture texture) const;

    // Records the passes into `commands`, in a frame (Device::commandList) or in Device::submitImmediate.
    // The GPU timers and markers work in frames only. It takes the temporary textures from `pool` first: when
    // one cannot be created, it records nothing and returns false (logged).
    // `recording` tells whether other threads help; the calling one belongs to their job system, and waits
    // for them.
    [[nodiscard]] bool execute(TexturePool& pool, rhi::CommandList& commands,
                               const GraphRecording& recording = {});
    // The rhi texture behind a graph texture, for the pass functions (for example for Device::textureIndex).
    // A temporary texture has one from the start of execute: after execute returns, the pool may give it to
    // another graph.
    [[nodiscard]] rhi::TextureHandle texture(GraphTexture texture) const;

    // Forgets the passes and the textures, keeping the memory. The GraphTexture values returned so far
    // become stale.
    void clear();

    [[nodiscard]] u32 passCount() const { return static_cast<u32>(m_passes.size()); }
    [[nodiscard]] u32 textureCount() const { return static_cast<u32>(m_textures.size()); }
    // The bytes of system memory that the graph keeps between frames.
    [[nodiscard]] u64 systemMemoryBytes() const;
    // The name of pass `pass`, numbered from 0 in the order of addPass.
    [[nodiscard]] std::string_view passName(u32 pass) const;
    // After execute: the CPU time spent recording pass `pass`, in milliseconds. It covers the pass's debug
    // label, timer and barriers, the beginning and the end of its rendering, and its function. 0 before
    // execute, and after an execute that returned false.
    [[nodiscard]] f64 passCpuMilliseconds(u32 pass) const;
    // After execute: the parts that pass `pass` was recorded in, each by one thread (GraphRecording); 1 when
    // the calling thread recorded it by itself.
    [[nodiscard]] u32 passParts(u32 pass) const;

private:
    friend class PassBuilder;

    // How a pass uses a texture.
    enum class Access : u8
    {
        Read,
        Write,
        ColorAttachment,
        DepthAttachment,
    };

    struct TextureUse
    {
        GraphTexture texture;
        Access access = Access::Read;
        rhi::LoadOp load = rhi::LoadOp::Load; // attachments only
    };

    struct TextureEntry
    {
        std::string_view name;       // in m_arena
        rhi::TextureHandle imported; // invalid for a temporary texture
        rhi::TextureState importState = rhi::TextureState::ShaderRead;
        u32 width = 0; // the size and format of a temporary texture
        u32 height = 0;
        u32 reservedWidth = 0; // at least as large: what the GPU has
        u32 reservedHeight = 0;
        rhi::Format format = rhi::Format::Undefined;
        u32 samples = 1;
        rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
        rhi::TextureUsage usage = rhi::TextureUsage::None; // computed by compile
        bool used = false;                                 // by a pass; computed by compile
        rhi::TextureHandle physical;                       // set by execute
    };

    struct ColorAttachmentUse
    {
        GraphTexture texture;
        rhi::LoadOp load = rhi::LoadOp::Load;
        std::array<f32, 4> clearColor{};
        GraphTexture resolve; // invalid: none
    };

    struct DepthAttachmentUse
    {
        GraphTexture texture; // invalid: no depth target
        rhi::LoadOp load = rhi::LoadOp::Load;
        f32 clearDepth = 0.0f;
        GraphTexture resolve; // invalid: none
    };

    struct Pass
    {
        std::string_view name; // in m_arena
        u32 firstUse = 0;      // into m_uses
        u32 useCount = 0;
        std::array<ColorAttachmentUse, rhi::kMaxColorTargets> colors{};
        u32 colorCount = 0;
        DepthAttachmentUse depth;
        void* closure = nullptr; // the function of the pass, in m_arena; nullptr: none
        void (*invoke)(void*, rhi::CommandList&) = nullptr; // calls it
        // Instead of the two above, for executeDraws.
        const void* drawClosure = nullptr;
        void (*invokeDraws)(const void*, rhi::CommandList&, u32, u32) = nullptr;
        u32 drawCount = 0;
        u32 firstBarrier = 0; // into m_barriers, set by compile
        u32 barrierCount = 0;
        f64 cpuMilliseconds = 0.0; // set by execute
        u32 parts = 1;             // set by execute
    };

    // What compile knows about a texture while it walks the passes.
    struct TrackedState
    {
        std::optional<rhi::TextureState> state; // nullopt: undefined contents
        bool written = false;                   // the last use may have written it
    };

    // Asserts that `texture` belongs to this graph and is not stale; returns its entry.
    [[nodiscard]] TextureEntry& entry(GraphTexture texture);
    [[nodiscard]] const TextureEntry& entry(GraphTexture texture) const;
    // Adds a use to the last pass (PassBuilder).
    void addUse(u32 pass, GraphTexture texture, Access access, rhi::LoadOp load);
    // Records `barriers` into `commands`, with the rhi textures behind them.
    void recordBarriers(rhi::CommandList& commands, std::span<const GraphBarrier> barriers);
    // Records the draws of `pass` into `commands`, inside its rendering, in pass.parts parts.
    static void recordDraws(const Pass& pass, rhi::CommandList& commands, JobSystem* jobs);

    // The names and the functions of the passes, until the next clear.
    LinearArena m_arena;
    std::vector<TextureEntry> m_textures;
    std::vector<Pass> m_passes;
    std::vector<TextureUse> m_uses;
    std::vector<GraphBarrier> m_barriers;
    u32 m_firstFinalBarrier = 0;
    std::vector<TrackedState> m_tracked;               // compile's working memory
    std::vector<rhi::TextureBarrier> m_recordBarriers; // working memory of execute
    u32 m_generation = 1;                              // of the GraphTexture values; changes at every clear
    bool m_compiled = false;
};

template <typename Function>
void PassBuilder::execute(Function function)
{
    static_assert(std::is_invocable_v<Function&, rhi::CommandList&>,
                  "the function of a pass takes a CommandList&");
    static_assert(std::is_trivially_destructible_v<Function>,
                  "the function of a pass cannot capture by value a type with a destructor");
    setFunction(m_graph->m_arena.create<Function>(std::move(function)),
                [](void* closure, rhi::CommandList& commands)
                { (*static_cast<Function*>(closure))(commands); });
}

template <typename Function>
void PassBuilder::executeDraws(u32 drawCount, Function function)
{
    // Called through a const reference: a `mutable` lambda, whose captures the threads would share, does not
    // compile.
    static_assert(std::is_invocable_v<const Function&, rhi::CommandList&, u32, u32>,
                  "the function of executeDraws takes a CommandList& and two u32, and is not mutable");
    static_assert(std::is_trivially_destructible_v<Function>,
                  "the function of a pass cannot capture by value a type with a destructor");
    setDrawFunction(drawCount, m_graph->m_arena.create<Function>(std::move(function)),
                    [](const void* closure, rhi::CommandList& commands, u32 begin, u32 end)
                    { (*static_cast<const Function*>(closure))(commands, begin, end); });
}

} // namespace kay::render

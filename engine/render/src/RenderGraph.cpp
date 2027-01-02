// SPDX-License-Identifier: MIT
// RenderGraph: declaring passes, computing their barriers (compile) and recording them (execute).
#include "kay/render/RenderGraph.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/render/TexturePool.h"

namespace kay::render
{
namespace
{

// True for the states whose uses can write the texture.
[[nodiscard]] bool isWritable(rhi::TextureState state)
{
    return state != rhi::TextureState::ShaderRead;
}

} // namespace

// PassBuilder

PassBuilder& PassBuilder::read(GraphTexture texture)
{
    m_graph->addUse(m_pass, texture, RenderGraph::Access::Read, rhi::LoadOp::Load);
    return *this;
}

PassBuilder& PassBuilder::write(GraphTexture texture)
{
    m_graph->addUse(m_pass, texture, RenderGraph::Access::Write, rhi::LoadOp::Load);
    return *this;
}

PassBuilder& PassBuilder::colorAttachment(GraphTexture texture, rhi::LoadOp load,
                                          std::array<f32, 4> clearColor)
{
    RenderGraph::Pass& pass = m_graph->m_passes[m_pass];
    KAY_ASSERT_MSG(pass.colorCount < rhi::kMaxColorTargets, "pass {}: more than {} color attachments",
                   pass.name, rhi::kMaxColorTargets);
    m_graph->addUse(m_pass, texture, RenderGraph::Access::ColorAttachment, load);
    pass.colors[pass.colorCount] = {texture, load, clearColor, {}};
    ++pass.colorCount;
    return *this;
}

PassBuilder& PassBuilder::depthAttachment(GraphTexture texture, rhi::LoadOp load, f32 clearDepth)
{
    RenderGraph::Pass& pass = m_graph->m_passes[m_pass];
    KAY_ASSERT_MSG(!pass.depth.texture.isValid(), "pass {}: a second depth attachment", pass.name);
    m_graph->addUse(m_pass, texture, RenderGraph::Access::DepthAttachment, load);
    pass.depth = {texture, load, clearDepth, {}};
    return *this;
}

PassBuilder& PassBuilder::resolve(GraphTexture attachment, GraphTexture destination)
{
    RenderGraph::Pass& pass = m_graph->m_passes[m_pass];
    GraphTexture* resolve = nullptr;
    for (u32 i = 0; i < pass.colorCount; ++i)
    {
        if (pass.colors[i].texture == attachment)
        {
            resolve = &pass.colors[i].resolve;
        }
    }
    const bool depth = pass.depth.texture.isValid() && pass.depth.texture == attachment;
    if (depth)
    {
        resolve = &pass.depth.resolve;
    }
    KAY_ASSERT_MSG(resolve != nullptr, "pass {}: resolve of a texture that is not one of its attachments",
                   pass.name);
    KAY_ASSERT_MSG(!resolve->isValid(), "pass {}: an attachment resolved twice", pass.name);
    const RenderGraph::TextureEntry& source = m_graph->entry(attachment);
    const RenderGraph::TextureEntry& target = m_graph->entry(destination);
    if (!source.imported.isValid() && !target.imported.isValid())
    {
        // Imported textures are rhi's to check, when the pass begins its rendering.
        KAY_ASSERT_MSG(source.samples > 1 && target.samples == 1 && source.format == target.format &&
                           source.width == target.width && source.height == target.height,
                       "pass {}: {} cannot be resolved into {}", pass.name, source.name, target.name);
    }
    // To the graph the destination is one more attachment, drawn over entirely.
    m_graph->addUse(m_pass, destination,
                    depth ? RenderGraph::Access::DepthAttachment : RenderGraph::Access::ColorAttachment,
                    rhi::LoadOp::DontCare);
    *resolve = destination;
    return *this;
}

void PassBuilder::setFunction(void* closure, void (*invoke)(void*, rhi::CommandList&))
{
    KAY_ASSERT_MSG(m_pass + 1 == m_graph->m_passes.size(), "PassBuilder used after another pass was added");
    RenderGraph::Pass& pass = m_graph->m_passes[m_pass];
    pass.closure = closure;
    pass.invoke = invoke;
}

void PassBuilder::setDrawFunction(u32 drawCount, const void* closure,
                                  void (*invoke)(const void*, rhi::CommandList&, u32, u32))
{
    KAY_ASSERT_MSG(m_pass + 1 == m_graph->m_passes.size(), "PassBuilder used after another pass was added");
    RenderGraph::Pass& pass = m_graph->m_passes[m_pass];
    KAY_ASSERT_MSG(pass.colorCount > 0 || pass.depth.texture.isValid(),
                   "pass {}: executeDraws comes after the attachments, and needs one", pass.name);
    pass.drawClosure = closure;
    pass.invokeDraws = invoke;
    pass.drawCount = drawCount;
}

// RenderGraph: declarations

GraphTexture RenderGraph::importTexture(rhi::TextureHandle texture, rhi::TextureState state,
                                        std::string_view name)
{
    KAY_ASSERT_MSG(texture.isValid(), "importTexture: invalid texture {}", name);
    // Two entries for one texture would each track its state on their own, and get the barriers wrong.
    for (const TextureEntry& other : m_textures)
    {
        KAY_ASSERT_MSG(other.imported != texture, "importTexture: {} is already imported as {}", name,
                       other.name);
    }
    TextureEntry& imported = m_textures.emplace_back();
    imported.name = m_arena.copy(name);
    imported.imported = texture;
    imported.importState = state;
    imported.physical = texture;
    m_compiled = false;
    return GraphTexture::fromParts(static_cast<u32>(m_textures.size() - 1), m_generation);
}

GraphTexture RenderGraph::createTexture(const TransientTextureDesc& desc)
{
    KAY_ASSERT_MSG(desc.width > 0 && desc.height > 0 && desc.format != rhi::Format::Undefined,
                   "createTexture: {} needs a size and a format", desc.debugName);
    TextureEntry& transient = m_textures.emplace_back();
    transient.name = m_arena.copy(desc.debugName);
    transient.width = desc.width;
    transient.height = desc.height;
    transient.reservedWidth = std::max(desc.width, desc.reservedWidth);
    transient.reservedHeight = std::max(desc.height, desc.reservedHeight);
    transient.format = desc.format;
    transient.samples = desc.samples;
    transient.extraUsage = desc.extraUsage;
    m_compiled = false;
    return GraphTexture::fromParts(static_cast<u32>(m_textures.size() - 1), m_generation);
}

platform::Extent2D RenderGraph::reservedSize(GraphTexture texture) const
{
    const TextureEntry& used = entry(texture);
    return {used.reservedWidth, used.reservedHeight};
}

std::array<f32, 2> RenderGraph::usedPart(GraphTexture texture) const
{
    const TextureEntry& used = entry(texture);
    if (used.imported.isValid())
    {
        return {1.0f, 1.0f};
    }
    return {static_cast<f32>(used.width) / static_cast<f32>(used.reservedWidth),
            static_cast<f32>(used.height) / static_cast<f32>(used.reservedHeight)};
}

PassBuilder RenderGraph::addPass(std::string_view name)
{
    Pass& pass = m_passes.emplace_back();
    pass.name = m_arena.copy(name);
    pass.firstUse = static_cast<u32>(m_uses.size());
    m_compiled = false;
    return PassBuilder(*this, static_cast<u32>(m_passes.size() - 1));
}

RenderGraph::TextureEntry& RenderGraph::entry(GraphTexture texture)
{
    KAY_ASSERT_MSG(texture.isValid() && texture.generation() == m_generation &&
                       texture.index() < m_textures.size(),
                   "invalid GraphTexture, or one from before the graph's last clear");
    return m_textures[texture.index()];
}

const RenderGraph::TextureEntry& RenderGraph::entry(GraphTexture texture) const
{
    KAY_ASSERT_MSG(texture.isValid() && texture.generation() == m_generation &&
                       texture.index() < m_textures.size(),
                   "invalid GraphTexture, or one from before the graph's last clear");
    return m_textures[texture.index()];
}

void RenderGraph::addUse(u32 pass, GraphTexture texture, Access access, rhi::LoadOp load)
{
    KAY_ASSERT_MSG(pass + 1 == m_passes.size(), "PassBuilder used after another pass was added");
    Pass& added = m_passes[pass];
    const TextureEntry& used = entry(texture);
    for (u32 i = added.firstUse; i < added.firstUse + added.useCount; ++i)
    {
        KAY_ASSERT_MSG(m_uses[i].texture != texture, "pass {} uses {} twice", added.name, used.name);
    }
    if (!used.imported.isValid())
    {
        // The format of an imported texture is rhi's to check, when the pass draws.
        KAY_ASSERT_MSG(access != Access::DepthAttachment || rhi::isDepthFormat(used.format),
                       "pass {}: {} is not a depth format", added.name, used.name);
        KAY_ASSERT_MSG(access != Access::ColorAttachment || !rhi::isDepthFormat(used.format),
                       "pass {}: {} has a depth format", added.name, used.name);
    }
    m_uses.push_back({texture, access, load});
    ++added.useCount;
    m_compiled = false;
}

void RenderGraph::clear()
{
    m_textures.clear();
    m_passes.clear();
    m_uses.clear();
    m_barriers.clear();
    m_arena.reset(); // after the textures and the passes, which point into it
    m_firstFinalBarrier = 0;
    m_generation = m_generation == GraphTexture::kMaxGeneration ? 1 : m_generation + 1;
    m_compiled = false;
}

// RenderGraph: barriers

void RenderGraph::compile()
{
    KAY_PROFILE_ZONE("Compile render graph");
    m_barriers.clear();
    m_tracked.assign(m_textures.size(), TrackedState{});
    for (usize i = 0; i < m_textures.size(); ++i)
    {
        TextureEntry& texture = m_textures[i];
        texture.usage = texture.extraUsage;
        texture.used = false;
        if (texture.imported.isValid())
        {
            // The work before the graph may have written a texture left in a writable state.
            m_tracked[i] = {texture.importState, isWritable(texture.importState)};
        }
    }

    for (Pass& pass : m_passes)
    {
        pass.firstBarrier = static_cast<u32>(m_barriers.size());
        for (u32 i = pass.firstUse; i < pass.firstUse + pass.useCount; ++i)
        {
            const TextureUse& use = m_uses[i];
            TextureEntry& texture = m_textures[use.texture.index()];
            TrackedState& tracked = m_tracked[use.texture.index()];
            const bool attachment =
                use.access == Access::ColorAttachment || use.access == Access::DepthAttachment;
            rhi::TextureState state = rhi::TextureState::ShaderRead;
            rhi::TextureUsage usage = rhi::TextureUsage::Sampled;
            switch (use.access)
            {
                case Access::Read:
                    break;
                case Access::Write:
                    state = rhi::TextureState::Storage;
                    usage = rhi::TextureUsage::Storage;
                    break;
                case Access::ColorAttachment:
                    state = rhi::TextureState::ColorAttachment;
                    usage = rhi::TextureUsage::ColorAttachment;
                    break;
                case Access::DepthAttachment:
                    state = rhi::TextureState::DepthAttachment;
                    usage = rhi::TextureUsage::DepthAttachment;
                    break;
            }
            texture.usage = texture.usage | usage;
            texture.used = true;
            const bool writes = use.access != Access::Read;

            if (!tracked.state.has_value())
            {
                KAY_ASSERT_MSG(use.access != Access::Read && !(attachment && use.load == rhi::LoadOp::Load),
                               "pass {} reads {} before any pass has written it", pass.name, texture.name);
            }
            // Only two reads in the same state need nothing between them; everything else waits for the use
            // before: a new state, a read after a write, a write after a read or after another write.
            const bool needed =
                !tracked.state.has_value() || *tracked.state != state || tracked.written || writes;
            if (needed)
            {
                const bool discard =
                    !tracked.state.has_value() || (attachment && use.load != rhi::LoadOp::Load);
                m_barriers.push_back({use.texture, state, discard});
            }
            tracked = {state, writes};
        }
        pass.barrierCount = static_cast<u32>(m_barriers.size()) - pass.firstBarrier;
    }

    m_firstFinalBarrier = static_cast<u32>(m_barriers.size());
    for (usize i = 0; i < m_textures.size(); ++i)
    {
        const TextureEntry& texture = m_textures[i];
        if (texture.imported.isValid() && m_tracked[i].state != texture.importState)
        {
            m_barriers.push_back(
                {GraphTexture::fromParts(static_cast<u32>(i), m_generation), texture.importState, false});
        }
    }
    m_compiled = true;
}

std::span<const GraphBarrier> RenderGraph::barriersBefore(u32 pass) const
{
    KAY_ASSERT_MSG(m_compiled, "barriersBefore: compile the graph first");
    KAY_ASSERT(pass < m_passes.size());
    return std::span(m_barriers).subspan(m_passes[pass].firstBarrier, m_passes[pass].barrierCount);
}

std::span<const GraphBarrier> RenderGraph::finalBarriers() const
{
    KAY_ASSERT_MSG(m_compiled, "finalBarriers: compile the graph first");
    return std::span(m_barriers).subspan(m_firstFinalBarrier);
}

rhi::TextureUsage RenderGraph::textureUsage(GraphTexture texture) const
{
    KAY_ASSERT_MSG(m_compiled, "textureUsage: compile the graph first");
    return entry(texture).usage;
}

// RenderGraph: execution

void RenderGraph::recordDraws(const Pass& pass, rhi::CommandList& commands, JobSystem* jobs)
{
    if (pass.parts == 1)
    {
        pass.invokeDraws(pass.drawClosure, commands, 0, pass.drawCount);
        return;
    }
    // One reference to capture: the std::function that parallelFor takes then allocates nothing.
    const struct
    {
        const Pass& pass;
        const rhi::CommandList& commands;
    } shared{pass, commands};
    jobs->parallelFor(pass.parts, 1,
                      [&shared](u32 begin, u32 end, u32 /*thread*/)
                      {
                          const Pass& drawn = shared.pass;
                          for (u32 part = begin; part < end; ++part)
                          {
                              KAY_PROFILE_ZONE_DYNAMIC(drawn.name);
                              rhi::CommandList list = shared.commands.beginPart(part);
                              const auto firstDraw = [&drawn](u32 number)
                              {
                                  return static_cast<u32>(u64{drawn.drawCount} * number / drawn.parts);
                              };
                              list.beginDebugLabel(drawn.name);
                              drawn.invokeDraws(drawn.drawClosure, list, firstDraw(part),
                                                firstDraw(part + 1));
                              list.endDebugLabel();
                              list.endPart();
                          }
                      });
}

bool RenderGraph::execute(TexturePool& pool, rhi::CommandList& commands, const GraphRecording& recording)
{
    KAY_PROFILE_ZONE("Execute render graph");
    if (!m_compiled)
    {
        compile();
    }
    for (Pass& pass : m_passes)
    {
        pass.cpuMilliseconds = 0.0;
        pass.parts = 1;
    }
    const u32 threads = recording.jobs != nullptr ? recording.jobs->threadCount() : 1;

    // An imported texture that has never been in a state, just created, goes into its import state before the
    // passes, with its contents undefined; any other must already be in it.
    m_recordBarriers.clear();
    for (const TextureEntry& texture : m_textures)
    {
        if (!texture.imported.isValid())
        {
            continue;
        }
        const std::optional<rhi::TextureState> state = commands.textureState(texture.imported);
        if (!state)
        {
            m_recordBarriers.push_back(rhi::TextureBarrier{texture.imported, texture.importState, true});
            continue;
        }
        KAY_ASSERT_MSG(*state == texture.importState, "{} is not in the state it was imported in",
                       texture.name);
    }
    // All the temporary textures first: when one is missing, nothing has been recorded yet.
    pool.beginExecution();
    for (TextureEntry& texture : m_textures)
    {
        if (texture.imported.isValid())
        {
            continue;
        }
        texture.physical = {};
        if (!texture.used)
        {
            continue;
        }
        texture.physical = pool.acquire(texture.reservedWidth, texture.reservedHeight, texture.format,
                                        texture.samples, texture.usage, texture.name);
        if (!texture.physical.isValid())
        {
            logError("RenderGraph: the temporary texture {} ({}x{}) cannot be created", texture.name,
                     texture.reservedWidth, texture.reservedHeight);
            pool.endExecution();
            return false;
        }
    }
    if (!m_recordBarriers.empty())
    {
        commands.barriers(m_recordBarriers);
    }

    for (Pass& pass : m_passes)
    {
        KAY_PROFILE_ZONE_DYNAMIC(pass.name); // the same name as the GPU timer
        const u64 passStart = monotonicNanoseconds();
        commands.beginDebugLabel(pass.name);
        commands.beginMarker(pass.name); // around the barriers too: they can hang as well
        commands.beginTimer(pass.name);
        recordBarriers(commands, std::span(m_barriers).subspan(pass.firstBarrier, pass.barrierCount));
        const bool rendering = pass.colorCount > 0 || pass.depth.texture.isValid();
        if (rendering)
        {
            rhi::RenderingDesc desc;
            // Of temporary textures larger than what the frame uses, the part it uses: the same for all the
            // attachments of a pass.
            const auto use = [&desc](const TextureEntry& target)
            {
                if (target.reservedWidth != target.width || target.reservedHeight != target.height)
                {
                    desc.width = target.width;
                    desc.height = target.height;
                }
            };
            for (u32 i = 0; i < pass.colorCount; ++i)
            {
                const ColorAttachmentUse& color = pass.colors[i];
                use(entry(color.texture));
                desc.colorTargets[i] = {entry(color.texture).physical, color.load, color.clearColor,
                                        color.resolve.isValid() ? entry(color.resolve).physical
                                                                : rhi::TextureHandle{}};
            }
            if (pass.depth.texture.isValid())
            {
                use(entry(pass.depth.texture));
                desc.depthTarget = {
                    entry(pass.depth.texture).physical, pass.depth.load, pass.depth.clearDepth,
                    pass.depth.resolve.isValid() ? entry(pass.depth.resolve).physical : rhi::TextureHandle{}};
            }
            if (pass.invokeDraws != nullptr && threads > 1)
            {
                pass.parts = std::clamp(pass.drawCount / std::max(recording.minDrawsPerPart, 1u), 1u,
                                        std::min(threads, rhi::kMaxRenderingParts));
                desc.parts = pass.parts > 1 ? pass.parts : 0;
            }
            commands.beginRendering(desc);
        }
        if (pass.invoke != nullptr)
        {
            pass.invoke(pass.closure, commands);
        }
        if (pass.invokeDraws != nullptr)
        {
            recordDraws(pass, commands, recording.jobs);
        }
        if (rendering)
        {
            commands.endRendering();
        }
        commands.endTimer();
        commands.endMarker();
        commands.endDebugLabel();
        pass.cpuMilliseconds = static_cast<f64>(monotonicNanoseconds() - passStart) / 1e6;
    }
    recordBarriers(commands, finalBarriers());
    pool.endExecution();
    return true;
}

void RenderGraph::recordBarriers(rhi::CommandList& commands, std::span<const GraphBarrier> barriers)
{
    if (barriers.empty())
    {
        return;
    }
    m_recordBarriers.clear();
    for (const GraphBarrier& barrier : barriers)
    {
        m_recordBarriers.push_back({entry(barrier.texture).physical, barrier.state, barrier.discard});
    }
    commands.barriers(m_recordBarriers);
}

u64 RenderGraph::systemMemoryBytes() const
{
    return m_arena.capacityBytes() + heapBytes(m_textures) + heapBytes(m_passes) + heapBytes(m_uses) +
           heapBytes(m_barriers) + heapBytes(m_tracked) + heapBytes(m_recordBarriers);
}

std::string_view RenderGraph::passName(u32 pass) const
{
    KAY_ASSERT_MSG(pass < m_passes.size(), "passName: pass {} of {}", pass, m_passes.size());
    return m_passes[pass].name;
}

f64 RenderGraph::passCpuMilliseconds(u32 pass) const
{
    KAY_ASSERT_MSG(pass < m_passes.size(), "passCpuMilliseconds: pass {} of {}", pass, m_passes.size());
    return m_passes[pass].cpuMilliseconds;
}

u32 RenderGraph::passParts(u32 pass) const
{
    KAY_ASSERT_MSG(pass < m_passes.size(), "passParts: pass {} of {}", pass, m_passes.size());
    return m_passes[pass].parts;
}

rhi::TextureHandle RenderGraph::texture(GraphTexture texture) const
{
    const TextureEntry& found = entry(texture);
    KAY_ASSERT_MSG(found.physical.isValid(),
                   "texture: the temporary texture {} has none before execute, or when no pass uses it",
                   found.name);
    return found.physical;
}

} // namespace kay::render

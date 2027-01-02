// SPDX-License-Identifier: MIT
// The barriers and usages RenderGraph::compile works out, without a GPU: compile is pure logic, so these
// tests import made-up texture handles and never execute the graph. RenderGraphGpuTests.cpp executes graphs.
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/render/RenderGraph.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Texture.h"

namespace
{

using kay::u32;
using kay::render::GraphBarrier;
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::render::TransientTextureDesc;
using kay::rhi::Format;
using kay::rhi::LoadOp;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;

[[nodiscard]] const char* stateName(TextureState state)
{
    switch (state)
    {
        case TextureState::ShaderRead:
            return "ShaderRead";
        case TextureState::ColorAttachment:
            return "ColorAttachment";
        case TextureState::DepthAttachment:
            return "DepthAttachment";
        case TextureState::Storage:
            return "Storage";
    }
    return "?";
}

// A graph that remembers the names of its textures, to describe barriers as readable text.
struct NamedGraph
{
    RenderGraph graph;
    std::vector<std::string> names; // indexed by GraphTexture::index

    [[nodiscard]] GraphTexture transient(std::string_view name, Format format = Format::Rgba16Float,
                                         TextureUsage extraUsage = TextureUsage::None, u32 samples = 1)
    {
        const GraphTexture texture =
            graph.createTexture(TransientTextureDesc{64, 64, format, extraUsage, name, samples});
        names.resize(texture.index() + 1);
        names[texture.index()] = name;
        return texture;
    }

    // An imported texture: compile never looks at the handle, so any valid one will do.
    [[nodiscard]] GraphTexture imported(std::string_view name, TextureState state)
    {
        const auto handle = TextureHandle::fromParts(static_cast<u32>(names.size()), 1);
        const GraphTexture texture = graph.importTexture(handle, state, name);
        names.resize(texture.index() + 1);
        names[texture.index()] = name;
        return texture;
    }

    // "Name State" for each barrier, with " discard" when it drops the contents, separated by "; ".
    [[nodiscard]] std::string describe(std::span<const GraphBarrier> barriers) const
    {
        std::string text;
        for (const GraphBarrier& barrier : barriers)
        {
            if (!text.empty())
            {
                text += "; ";
            }
            text += names[barrier.texture.index()];
            text += ' ';
            text += stateName(barrier.state);
            if (barrier.discard)
            {
                text += " discard";
            }
        }
        return text;
    }

    [[nodiscard]] std::string before(u32 pass) const { return describe(graph.barriersBefore(pass)); }
    [[nodiscard]] std::string atEnd() const { return describe(graph.finalBarriers()); }
};

} // namespace

TEST_CASE("render::RenderGraph: a read waits for the write before it, but not for another read")
{
    NamedGraph named;
    const GraphTexture color = named.transient("Color");
    named.graph.addPass("Draw").colorAttachment(color, LoadOp::Clear);
    named.graph.addPass("Blur").read(color);
    named.graph.addPass("Tonemap").read(color);
    named.graph.compile();

    // The first use of a temporary texture drops its undefined contents.
    CHECK(named.before(0) == "Color ColorAttachment discard");
    CHECK(named.before(1) == "Color ShaderRead");
    CHECK(named.before(2).empty());
    CHECK(named.atEnd().empty());
}

TEST_CASE("render::RenderGraph: a temporary texture may reserve more than it uses")
{
    RenderGraph graph;
    const GraphTexture whole =
        graph.createTexture(TransientTextureDesc{64, 32, Format::Rgba8Unorm, TextureUsage::None, "Whole", 1});
    CHECK(graph.reservedSize(whole).width == 64u);
    CHECK(graph.reservedSize(whole).height == 32u);
    CHECK((graph.usedPart(whole) == std::array<kay::f32, 2>{1.0f, 1.0f}));
    const GraphTexture part = graph.createTexture(
        TransientTextureDesc{64, 32, Format::Rgba8Unorm, TextureUsage::None, "Part", 1, 128, 128});
    CHECK(graph.reservedSize(part).width == 128u);
    CHECK((graph.usedPart(part) == std::array<kay::f32, 2>{0.5f, 0.25f}));
    const GraphTexture imported =
        graph.importTexture(TextureHandle::fromParts(3, 1), TextureState::ShaderRead, "Imported");
    CHECK((graph.usedPart(imported) == std::array<kay::f32, 2>{1.0f, 1.0f}));
}

TEST_CASE("render::RenderGraph: a write waits for the read and for the write before it")
{
    NamedGraph named;
    const GraphTexture color = named.transient("Color");
    named.graph.addPass("Draw").colorAttachment(color, LoadOp::Clear);
    named.graph.addPass("Read").read(color);
    named.graph.addPass("Draw over").colorAttachment(color, LoadOp::Load);
    named.graph.addPass("Draw again").colorAttachment(color, LoadOp::Load);
    named.graph.addPass("Start over").colorAttachment(color, LoadOp::Clear);
    named.graph.addPass("Cover").colorAttachment(color, LoadOp::DontCare);
    named.graph.compile();

    CHECK(named.before(1) == "Color ShaderRead");
    // Write after read: Load keeps the contents.
    CHECK(named.before(2) == "Color ColorAttachment");
    // Write after write, in the same state: still a barrier, so the draws do not overlap.
    CHECK(named.before(3) == "Color ColorAttachment");
    // Clear and DontCare do not need the contents: the barrier can drop them.
    CHECK(named.before(4) == "Color ColorAttachment discard");
    CHECK(named.before(5) == "Color ColorAttachment discard");
}

TEST_CASE("render::RenderGraph: storage textures and depth targets")
{
    NamedGraph named;
    const GraphTexture depth = named.transient("Depth", Format::D32Float);
    const GraphTexture light = named.transient("Light");
    named.graph.addPass("Depth prepass").depthAttachment(depth, LoadOp::Clear);
    named.graph.addPass("Draw").depthAttachment(depth, LoadOp::Load);
    named.graph.addPass("Cull lights").read(depth).write(light);
    named.graph.addPass("Refine lights").write(light);
    named.graph.addPass("Shade").read(light).read(depth);
    named.graph.compile();

    CHECK(named.before(0) == "Depth DepthAttachment discard");
    CHECK(named.before(1) == "Depth DepthAttachment");
    // Barriers come in the order the pass declared its textures.
    CHECK(named.before(2) == "Depth ShaderRead; Light Storage discard");
    CHECK(named.before(3) == "Light Storage");
    CHECK(named.before(4) == "Light ShaderRead");
}

TEST_CASE("render::RenderGraph: imported textures go back to their state at the end")
{
    NamedGraph named;
    const GraphTexture backbuffer = named.imported("Backbuffer", TextureState::ColorAttachment);
    const GraphTexture history = named.imported("History", TextureState::ShaderRead);
    const GraphTexture shadow = named.imported("Shadow", TextureState::DepthAttachment);
    const GraphTexture unused = named.imported("Unused", TextureState::Storage);
    static_cast<void>(unused);
    named.graph.addPass("Resolve").read(history).read(shadow).colorAttachment(backbuffer, LoadOp::Clear);
    named.graph.addPass("Save history").colorAttachment(history, LoadOp::Load);
    named.graph.compile();

    // History is only read in a read state, so the first pass needs no barrier for it. The work before the
    // graph may have written Backbuffer and Shadow, left in writable states.
    CHECK(named.before(0) == "Shadow ShaderRead; Backbuffer ColorAttachment discard");
    CHECK(named.before(1) == "History ColorAttachment");
    // Backbuffer ends in the state it came in; Unused was never touched.
    CHECK(named.atEnd() == "History ShaderRead; Shadow DepthAttachment");
}

TEST_CASE("render::RenderGraph: a temporary texture gets the usages of its passes")
{
    NamedGraph named;
    const GraphTexture color = named.transient("Color", Format::Rgba8Unorm, TextureUsage::CopySource);
    const GraphTexture depth = named.transient("Depth", Format::D32Float);
    const GraphTexture storage = named.transient("Storage");
    const GraphTexture idle = named.transient("Idle");
    named.graph.addPass("Draw").colorAttachment(color, LoadOp::Clear).depthAttachment(depth, LoadOp::Clear);
    named.graph.addPass("Compute").read(color).write(storage);
    named.graph.addPass("Read").read(storage);
    named.graph.compile();

    CHECK(named.graph.textureUsage(color) ==
          (TextureUsage::ColorAttachment | TextureUsage::Sampled | TextureUsage::CopySource));
    CHECK(named.graph.textureUsage(depth) == TextureUsage::DepthAttachment);
    CHECK(named.graph.textureUsage(storage) == (TextureUsage::Storage | TextureUsage::Sampled));
    CHECK(named.graph.textureUsage(idle) == TextureUsage::None);
}

TEST_CASE("render::RenderGraph: a pass that resolves its attachments writes their destinations")
{
    NamedGraph named;
    const GraphTexture color = named.transient("Color", Format::Rgba16Float, TextureUsage::None, 4);
    const GraphTexture depth = named.transient("Depth", Format::D32Float, TextureUsage::None, 4);
    const GraphTexture resolvedColor = named.transient("Resolved color");
    const GraphTexture resolvedDepth = named.transient("Resolved depth", Format::D32Float);
    named.graph.addPass("Draw")
        .colorAttachment(color, LoadOp::Clear)
        .depthAttachment(depth, LoadOp::Clear)
        .resolve(color, resolvedColor)
        .resolve(depth, resolvedDepth);
    named.graph.addPass("Shade").read(resolvedColor).read(resolvedDepth).read(color);
    named.graph.compile();

    // The destinations enter the states of the attachments, without their old contents, as the attachments
    // do when cleared.
    CHECK(named.before(0) == "Color ColorAttachment discard; Depth DepthAttachment discard; Resolved color "
                             "ColorAttachment discard; Resolved depth DepthAttachment discard");
    CHECK(named.before(1) == "Resolved color ShaderRead; Resolved depth ShaderRead; Color ShaderRead");
    CHECK(named.graph.textureUsage(resolvedColor) == (TextureUsage::ColorAttachment | TextureUsage::Sampled));
    CHECK(named.graph.textureUsage(resolvedDepth) == (TextureUsage::DepthAttachment | TextureUsage::Sampled));
    CHECK(named.graph.textureUsage(depth) == TextureUsage::DepthAttachment);
}

TEST_CASE("render::RenderGraph: compile again after a change, and clear")
{
    NamedGraph named;
    const GraphTexture color = named.transient("Color");
    named.graph.addPass("Draw").colorAttachment(color, LoadOp::Clear);
    named.graph.compile();
    CHECK(named.graph.passCount() == 1u);
    CHECK(named.before(0) == "Color ColorAttachment discard");

    named.graph.addPass("Read").read(color);
    named.graph.compile();
    CHECK(named.graph.passCount() == 2u);
    CHECK(named.before(1) == "Color ShaderRead");

    named.graph.clear();
    CHECK(named.graph.passCount() == 0u);
    CHECK(named.graph.textureCount() == 0u);
    // A texture of the cleared graph and the first one of the new graph share the index, not the handle.
    const GraphTexture next =
        named.graph.createTexture(TransientTextureDesc{8, 8, Format::Rgba8Unorm, {}, "Next", 1});
    CHECK(next.index() == color.index());
    CHECK(next != color);
    named.graph.compile();
    CHECK(named.graph.finalBarriers().empty());
}

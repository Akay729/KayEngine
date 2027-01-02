// SPDX-License-Identifier: MIT
// For the tests of the filters that smooth the edges of a finished image (FXAA, SMAA): images made by hand,
// what an infinite number of samples would show, and the run of a filter over them on the GPU.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "TonemapReference.h"
#include "kay/core/Types.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::tests::edges
{

constexpr u32 kSize = 128;

// A gray image: for each pixel its linear light, from 0 to 1.
using Gray = std::vector<f64>;

// How much of a pixel lies on the positive side of a line, a * x + b * y + c = 0 with a and b of length 1.
struct HalfPlane
{
    f64 a = 0.0;
    f64 b = 0.0;
    f64 c = 0.0;

    [[nodiscard]] f64 distance(f64 x, f64 y) const { return a * x + b * y + c; }
    [[nodiscard]] f64 coverage(u32 x, u32 y) const
    {
        constexpr u32 kSamples = 32;
        u32 inside = 0;
        for (u32 i = 0; i < kSamples * kSamples; ++i)
        {
            inside += distance(x + (i % kSamples + 0.5) / kSamples, y + (i / kSamples + 0.5) / kSamples) > 0.0
                          ? 1u
                          : 0u;
        }
        return static_cast<f64>(inside) / (kSamples * kSamples);
    }
};

// Across the middle of the image, `degrees` from the rows.
[[nodiscard]] inline HalfPlane edgeAt(f64 degrees)
{
    const f64 angle = degrees * 3.14159265358979 / 180.0;
    HalfPlane edge;
    edge.a = std::sin(angle);
    edge.b = std::cos(angle);
    edge.c = -(edge.a + edge.b) * 0.5 * kSize;
    return edge;
}

// The image of `value` for each pixel.
[[nodiscard]] inline Gray imageOf(const std::function<f64(u32 x, u32 y)>& value)
{
    Gray image;
    image.reserve(usize{kSize} * kSize);
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            image.push_back(value(x, y));
        }
    }
    return image;
}

// The mean of the squares: what the eye sees of a staircase are the few pixels far from their color, not the
// many that a filter moves a little.
[[nodiscard]] inline f64 squaredError(const Gray& image, const Gray& reference)
{
    f64 sum = 0.0;
    for (usize i = 0; i < image.size(); ++i)
    {
        const f64 error = image[i] - reference[i];
        sum += error * error;
    }
    return sum / static_cast<f64>(image.size());
}

// Adds the passes of a filter: from `source`, as "Tonemap" writes it, to `output`, both of kSize x kSize.
using AddPasses =
    std::function<void(render::RenderGraph& graph, render::GraphTexture source, render::GraphTexture output)>;

// The device and the image a filter draws into.
struct FilterFixture
{
    std::optional<rhi::Device> device;
    rhi::TextureHandle output;

    FilterFixture()
    {
        rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = rhi::Device::create(desc);
        REQUIRE(device.has_value());
        output = createTexture(rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySource);
    }

    [[nodiscard]] rhi::TextureHandle createTexture(rhi::TextureUsage usage)
    {
        rhi::TextureDesc desc;
        desc.width = kSize;
        desc.height = kSize;
        desc.format = rhi::Format::Rgba8Srgb;
        desc.usage = usage;
        desc.debugName = "test: image";
        const rhi::TextureHandle texture = device->createTexture(desc);
        REQUIRE(texture.isValid());
        return texture;
    }

    // The filter over `image`: what it writes, as linear light again. `changed` gets the pixels whose byte is
    // another; `read` can read the textures of the graph back before they go.
    [[nodiscard]] Gray run(const Gray& image, const AddPasses& addPasses,
                           std::vector<bool>* changed = nullptr,
                           const std::function<void(const render::RenderGraph& graph)>& read = {})
    {
        std::vector<std::byte> bytes;
        bytes.reserve(image.size() * 4);
        for (const f64 light : image)
        {
            const auto color = static_cast<std::byte>(std::lround(tonemap::srgbSteps(light)));
            // What "Tonemap" writes for a gray: its luma is the root of its light.
            const auto luma = static_cast<std::byte>(std::lround(std::sqrt(light) * 255.0));
            bytes.insert(bytes.end(), {color, color, color, luma});
        }
        const rhi::TextureHandle source = createTexture(rhi::TextureUsage::Sampled);
        REQUIRE(device->uploadTexture(source, 0, bytes));
        render::TexturePool pool(*device);
        render::RenderGraph graph;
        addPasses(graph, graph.importTexture(source, rhi::TextureState::ShaderRead, "test: source"),
                  graph.importTexture(output, rhi::TextureState::ColorAttachment, "test: output"));
        bool executed = false;
        REQUIRE(device->submitImmediate(
            [&](rhi::CommandList& commands)
            {
                commands.transition(output, rhi::TextureState::ColorAttachment);
                executed = graph.execute(pool, commands);
            }));
        REQUIRE(executed);
        if (read)
        {
            read(graph);
        }
        const std::optional<std::vector<std::byte>> result = device->readTexture(output, 0);
        REQUIRE(result.has_value());
        device->destroyTexture(source);
        Gray light(image.size());
        if (changed != nullptr)
        {
            changed->assign(image.size(), false);
        }
        for (usize i = 0; i < light.size(); ++i)
        {
            light[i] = tonemap::srgbToLinear(std::to_integer<u32>((*result)[i * 4]) / 255.0);
            if (changed != nullptr)
            {
                (*changed)[i] = (*result)[i * 4] != bytes[i * 4];
            }
        }
        return light;
    }
};

// A bright half plane on a dark one, cut by `edge`: what one sample in the middle of each pixel shows.
inline constexpr f64 kDark = 0.05;
inline constexpr f64 kBright = 0.7;
[[nodiscard]] inline Gray jaggedImage(const HalfPlane& edge)
{
    return imageOf([&edge](u32 x, u32 y) { return edge.distance(x + 0.5, y + 0.5) > 0.0 ? kBright : kDark; });
}
// And what it should show.
[[nodiscard]] inline Gray idealImage(const HalfPlane& edge)
{
    return imageOf([&edge](u32 x, u32 y) { return std::lerp(kDark, kBright, edge.coverage(x, y)); });
}

// What a filter has done to jaggedImage(edge).
struct EdgeCheck
{
    f64 jaggedError = 0.0; // squaredError from idealImage before, and after
    f64 error = 0.0;
    u32 farChanges = 0; // the pixels more than `reach` from the edge that are not what they were
    u32 between = 0;    // those with a color between the two sides
};
[[nodiscard]] inline EdgeCheck checkEdge(const HalfPlane& edge, const Gray& smooth,
                                         const std::vector<bool>& changed, f64 reach)
{
    EdgeCheck check;
    const Gray ideal = idealImage(edge);
    check.jaggedError = squaredError(jaggedImage(edge), ideal);
    check.error = squaredError(smooth, ideal);
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const usize i = usize{y} * kSize + x;
            check.farChanges += changed[i] && std::abs(edge.distance(x + 0.5, y + 0.5)) > reach ? 1u : 0u;
            check.between += smooth[i] > kDark + 0.1 && smooth[i] < kBright - 0.1 ? 1u : 0u;
        }
    }
    return check;
}

} // namespace kay::tests::edges

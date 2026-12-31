// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "kay/core/Handle.h"
#include "kay/core/Types.h"
#include "kay/rhi/Texture.h"

namespace kay::rhi
{

struct PipelineTag;
// A graphics or compute pipeline of a Device (see Device::createGraphicsPipeline). Every pipeline uses the
// engine's only pipeline layout: the bindless descriptor set and kPushConstantSize bytes of push constants
// (Bindless.h).
using PipelineHandle = Handle<PipelineTag>;

// Color targets of one rendering: the number every supported GPU allows (maxColorAttachments, 8 on all of
// them; Device skips a GPU with fewer). The G-buffer uses five with the velocity. Until M6.4 it was 4, the
// least Vulkan promises.
inline constexpr u32 kMaxColorTargets = 8;

enum class CompareOp : u8
{
    Never,
    Less,
    Equal,
    LessOrEqual,
    Greater,
    NotEqual,
    GreaterOrEqual,
    Always,
};

// Which triangles are not drawn. Front faces are the counter-clockwise ones on screen, with Y up: the
// convention of glTF (ARCHITECTURE.md §4).
enum class CullMode : u8
{
    None,
    Back,
    Front,
};

enum class Topology : u8
{
    TriangleList,
    TriangleStrip,
    LineList,
    PointList,
};

// How the color a fragment shader writes combines with the one already in the target. Blending happens in
// linear space, also on sRGB targets, which convert on read and on write.
enum class BlendMode : u8
{
    // The new color replaces the old one.
    Opaque,
    // Straight (not premultiplied) alpha, as Dear ImGui wants it:
    //   color = new * newAlpha + old * (1 - newAlpha)
    //   alpha = newAlpha + oldAlpha * (1 - newAlpha)
    Alpha,
    // Premultiplied alpha: the new color has already been multiplied by its alpha, so a surface can also add
    // light without hiding what is behind (alpha 0), and more surfaces can be blended together first:
    //   color = new + old * (1 - newAlpha)
    //   alpha = newAlpha + oldAlpha * (1 - newAlpha)
    Premultiplied,
    // The new color is added to the old one, alpha too, as light adds up (the lighting pass sums onto hdr):
    //   color = new + old
    //   alpha = newAlpha + oldAlpha
    // UNORM targets keep the sum at 1 at most; float targets keep it whole.
    Additive,
};

struct GraphicsPipelineDesc
{
    // A SPIR-V module with the entry points, as the build writes it (bin/shaders/<name>.spv). Copied by
    // createGraphicsPipeline: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` was read from. When set, Device::reloadShaders reads it again and, if the SPIR-V has
    // changed, rebuilds the pipeline from it (during development, after F5). Empty: never reloaded.
    std::filesystem::path shaderPath;
    // The module with the vertex shader, when `shader` has only the fragment shaders; empty: `shader` has
    // both. For the fragment shaders that use subgroup operations (WaveActiveAllEqual and the like), which
    // some GPUs have there and not in the vertex shaders: they refuse a module with both. Copied, like
    // `shader`.
    std::span<const std::byte> vertexShader;
    // The file of `vertexShader`: set when both it and shaderPath are, so that reloads read the two.
    std::filesystem::path vertexShaderPath;
    std::string vertexEntryPoint = "vsMain";
    // Empty for a pipeline that only writes depth.
    std::string fragmentEntryPoint = "psMain";
    // Formats of the color targets, in order, and of the depth target (Undefined: none). They must be those
    // of the targets passed to CommandList::beginRendering.
    std::vector<Format> colorFormats;
    Format depthFormat = Format::Undefined;
    // Samples per pixel of the targets (TextureDesc::samples): 1, 2, 4 or 8. The fragment shader runs once
    // per pixel and triangle, and its outputs go to the samples the triangle covers, unless it writes
    // SV_Coverage.
    u32 samples = 1;
    Topology topology = Topology::TriangleList;
    CullMode cullMode = CullMode::Back;
    BlendMode blend = BlendMode::Opaque; // for every color target
    // Bit i: the pipeline leaves color target i as it is, for a fragment shader that writes nothing there:
    // the target stays in the rendering, as the other pipelines of the same rendering need it.
    u32 keptColorTargets = 0;
    bool depthTest = false;
    bool depthWrite = false;
    // Nearer is greater with reversed Z, so the default keeps the nearest surface.
    CompareOp depthCompare = CompareOp::GreaterOrEqual;
    // Depth bias, for shadow maps: each fragment's depth, tested and written, moves by the amount that
    // CommandList::setDepthBias sets, so a pass can change it every frame without rebuilding the pipeline.
    // Draws with such a pipeline need a setDepthBias first.
    bool depthBias = false;
    std::string debugName; // shown by RenderDoc and in validation messages
};

struct ComputePipelineDesc
{
    // A SPIR-V module with the entry point; copied by createComputePipeline.
    std::span<const std::byte> shader;
    // As in GraphicsPipelineDesc: the file for Device::reloadShaders, or empty.
    std::filesystem::path shaderPath;
    std::string entryPoint = "csMain";
    std::string debugName;
};

} // namespace kay::rhi

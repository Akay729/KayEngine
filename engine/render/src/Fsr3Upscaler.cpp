// SPDX-License-Identifier: MIT
#include "kay/render/Fsr3Upscaler.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "FrameUploadBuffer.h"
#include "GpuTypes.h"
#include "HistoryFromClip.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/math/Math.h"
#include "kay/rhi/CommandList.h"

namespace kay::render
{

namespace
{

constexpr u32 kGroupSize = 8;         // of the threads of most passes, in pixels on a side
constexpr u32 kPyramidGroupSize = 64; // of those of AMD's downsampler
constexpr u32 kMaxMipCount = 12;      // what AMD's downsampler can make

// The passes, in the order of Fsr3Upscaler::kPassNames.
enum Pass : u32
{
    kClear,
    kInputs,
    kLuminance,
    kLightPyramid,
    kLightChange,
    kReactivity,
    kInstability,
    kAccumulate,
    kPassCount,
};
static_assert(kPassCount == Fsr3Upscaler::kPassNames.size());

// The shaders of the passes: the files of shaders/fsr3/, without "fsr3_" and the extension.
constexpr std::array<std::string_view, kPassCount> kShaders = {
    "clear",          "prepare_inputs",     "luma_pyramid",     "shading_change_pyramid",
    "shading_change", "prepare_reactivity", "luma_instability", "accumulate"};

constexpr std::array<std::string_view, kFsr3MipLevels> kPyramidNames = {
    "FSR pyramid 0", "FSR pyramid 1", "FSR pyramid 2", "FSR pyramid 3", "FSR pyramid 4", "FSR pyramid 5"};

// The textures of a frame, in the graph: what Fsr3PushConstants holds the indices of. Those that a frame does
// without are invalid.
struct FrameTextures
{
    GraphTexture color;
    GraphTexture depth;
    GraphTexture velocity;
    GraphTexture reactive;
    GraphTexture dilatedVelocity;
    GraphTexture dilatedDepth;
    GraphTexture reconstructedDepth;
    GraphTexture farthestDepth;
    GraphTexture farthestDepthHalf;
    GraphTexture luma;
    GraphTexture previousLuma;
    GraphTexture lumaHistory;
    GraphTexture previousLumaHistory;
    GraphTexture accumulation;
    GraphTexture previousAccumulation;
    GraphTexture shadingChange;
    GraphTexture newLocks;
    GraphTexture reactiveMasks;
    GraphTexture lumaInstability;
    GraphTexture frameInfo;
    GraphTexture counter;
    GraphTexture output;
    GraphTexture history;
    std::array<GraphTexture, kFsr3MipLevels> pyramid;
};

[[nodiscard]] Fsr3PushConstants pushConstantsOf(const rhi::Device& device, const RenderGraph& graph,
                                                const FrameTextures& textures, u64 constants)
{
    const auto index = [&](GraphTexture texture)
    {
        return texture.isValid() ? device.textureIndex(graph.texture(texture)) : kNoTexture;
    };
    Fsr3PushConstants result;
    result.constants = constants;
    result.color = index(textures.color);
    result.depth = index(textures.depth);
    result.velocity = index(textures.velocity);
    result.reactive = index(textures.reactive);
    result.dilatedVelocity = index(textures.dilatedVelocity);
    result.dilatedDepth = index(textures.dilatedDepth);
    result.reconstructedDepth = index(textures.reconstructedDepth);
    result.farthestDepth = index(textures.farthestDepth);
    result.farthestDepthHalf = index(textures.farthestDepthHalf);
    result.luma = index(textures.luma);
    result.previousLuma = index(textures.previousLuma);
    result.lumaHistory = index(textures.lumaHistory);
    result.previousLumaHistory = index(textures.previousLumaHistory);
    result.accumulation = index(textures.accumulation);
    result.previousAccumulation = index(textures.previousAccumulation);
    result.shadingChange = index(textures.shadingChange);
    result.newLocks = index(textures.newLocks);
    result.reactiveMasks = index(textures.reactiveMasks);
    result.lumaInstability = index(textures.lumaInstability);
    result.frameInfo = index(textures.frameInfo);
    result.counter = index(textures.counter);
    result.output = index(textures.output);
    result.history = index(textures.history);
    for (usize level = 0; level < kFsr3MipLevels; ++level)
    {
        result.pyramid[level] = index(textures.pyramid[level]);
    }
    return result;
}

[[nodiscard]] u32 groupCount(u32 pixels, u32 groupSize)
{
    return (pixels + groupSize - 1) / groupSize;
}

[[nodiscard]] std::array<i32, 2> toInts(platform::Extent2D size)
{
    return {static_cast<i32>(size.width), static_cast<i32>(size.height)};
}

// A level of the pyramid, and the images at half the size: 0 is half of `size` (pyramidSize in
// shaders/fsr3/callbacks.slang).
[[nodiscard]] platform::Extent2D halved(platform::Extent2D size, u32 level = 0)
{
    return {std::max((size.width / 2) >> level, 1u), std::max((size.height / 2) >> level, 1u)};
}

} // namespace

struct Fsr3Upscaler::Impl
{
    // Two images that swap at every frame: what the frame before wrote, and what this one writes.
    using Pair = std::array<rhi::TextureHandle, 2>;

    rhi::Device& device;
    rhi::TextureUsage extraUsage;
    std::array<rhi::PipelineHandle, kPassCount> pipelines{};
    rhi::PipelineHandle clearLocksPipeline;
    FrameUploadBuffer constants;

    Pair luma{};
    Pair lumaHistory{};
    Pair accumulation{};
    Pair color{};                         // as large as the output
    platform::Extent2D textureSize{0, 0}; // of the first three
    platform::Extent2D outputSize{0, 0};
    u32 read = 0;   // which image of each pair holds the frame before
    u32 frames = 0; // historyFrames; 0 until the next addPass starts the history over

    // Of the frame before.
    platform::Extent2D previousSize{0, 0};
    math::Vec2 previousJitter{0.0f};
    // AMD's jitterPhaseCount, which follows the real one by one step per frame: how long the locks last.
    f32 sequenceLength = 0.0f;

    Impl(rhi::Device& gpu, rhi::TextureUsage usage)
        : device(gpu), extraUsage(usage), constants(gpu, constantsDesc())
    {
    }
    ~Impl()
    {
        destroyPair(luma);
        destroyPair(lumaHistory);
        destroyPair(accumulation);
        destroyPair(color);
        for (const rhi::PipelineHandle pipeline : pipelines)
        {
            device.destroyPipeline(pipeline); // an invalid handle is ignored
        }
        device.destroyPipeline(clearLocksPipeline);
    }
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    [[nodiscard]] static rhi::BufferDesc constantsDesc()
    {
        rhi::BufferDesc desc;
        desc.size = sizeof(Fsr3Constants);
        desc.debugName = "FSR constants";
        return desc;
    }

    void destroyPair(Pair& pair)
    {
        for (rhi::TextureHandle& texture : pair)
        {
            device.destroyTexture(texture);
            texture = {};
        }
    }

    // Replaces the images of `pair`; false (logged) when they cannot be created.
    [[nodiscard]] bool createPair(Pair& pair, platform::Extent2D size, rhi::Format format,
                                  std::string_view name)
    {
        destroyPair(pair);
        rhi::TextureDesc desc;
        desc.width = size.width;
        desc.height = size.height;
        desc.format = format;
        desc.usage = rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled | extraUsage;
        for (usize i = 0; i < pair.size(); ++i)
        {
            desc.debugName = std::string(name) + " " + std::to_string(i);
            pair[i] = device.createTexture(desc);
            if (!pair[i])
            {
                logError("FSR: cannot create \"{}\", of {}x{} pixels", name, size.width, size.height);
                return false;
            }
        }
        return true;
    }

    // The images that stay between frames, for a 3D image in textures of `textures` pixels and an output of
    // `output`. Those of another size start the history over. false (logged) when they cannot be created.
    [[nodiscard]] bool prepareImages(platform::Extent2D textures, platform::Extent2D output)
    {
        if (textures != textureSize)
        {
            frames = 0;
            textureSize = {};
            if (!createPair(luma, textures, rhi::Format::R16Float, "FSR luminance") ||
                !createPair(lumaHistory, textures, rhi::Format::Rgba16Float, "FSR luminance history") ||
                !createPair(accumulation, textures, rhi::Format::R8Unorm, "FSR accumulation"))
            {
                return false;
            }
            textureSize = textures;
        }
        if (output != outputSize)
        {
            frames = 0;
            outputSize = {};
            if (!createPair(color, output, kHistoryFormat, "FSR history"))
            {
                return false;
            }
            outputSize = output;
        }
        return true;
    }

    // What the passes read of this frame; `textures` is the size of the textures with the 3D image.
    [[nodiscard]] Fsr3Constants frameConstants(const UpscalerParams& params, platform::Extent2D output) const;
};

Fsr3Constants Fsr3Upscaler::Impl::frameConstants(const UpscalerParams& params,
                                                 platform::Extent2D output) const
{
    const bool hasHistory = frames > 1;
    Fsr3Constants result;
    result.renderSize = toInts(params.size);
    result.previousRenderSize = toInts(hasHistory ? previousSize : params.size);
    result.upscaleSize = toInts(output);
    result.previousUpscaleSize = result.upscaleSize; // another size starts the history over
    result.maxRenderSize = toInts(textureSize);
    result.maxUpscaleSize = result.upscaleSize;
    // setupDeviceDepthToViewSpaceDepthParams of AMD's library, for a reversed Z with the far plane at
    // infinity.
    result.deviceToViewDepth = {-std::numeric_limits<f32>::epsilon(), params.nearPlane, params.tanHalfView.x,
                                params.tanHalfView.y};
    result.jitter = {params.jitter.x, params.jitter.y};
    result.previousJitter = result.jitter;
    if (hasHistory)
    {
        result.previousJitter = {previousJitter.x, previousJitter.y};
    }
    result.downscaleFactor = {static_cast<f32>(params.size.width) / static_cast<f32>(output.width),
                              static_cast<f32>(params.size.height) / static_cast<f32>(output.height)};
    result.tanHalfFov = params.tanHalfView.x;
    result.jitterSequenceLength = sequenceLength;
    result.deltaTime = std::clamp(params.deltaSeconds, 0.0f, 1.0f);
    result.frameIndex = static_cast<f32>(frames - 1);
    result.reactivenessScale = kReactiveness;
    result.exposure = params.exposure;
    // ffxSpdSetup of AMD's library.
    result.mipCount = std::min(
        static_cast<u32>(std::bit_width(std::max(params.size.width, params.size.height))) - 1, kMaxMipCount);
    result.workGroupCount =
        groupCount(params.size.width, kPyramidGroupSize) * groupCount(params.size.height, kPyramidGroupSize);
    if (params.previousClipFromClip)
    {
        result.historyFromClip = historyFromClip(*params.previousClipFromClip, params.jitter, params.size);
        result.cameraMoved = 1;
    }
    return result;
}

std::optional<Fsr3Upscaler> Fsr3Upscaler::create(rhi::Device& device, const Fsr3UpscalerDesc& desc)
{
    auto impl = std::make_unique<Impl>(device, desc.extraUsage);
    for (u32 pass = 0; pass < kPassCount; ++pass)
    {
        const std::filesystem::path path =
            desc.shaderFolder / ("fsr3_" + std::string(kShaders[pass]) + ".spv");
        const std::optional<std::vector<std::byte>> shader = readBinaryFile(path);
        if (!shader)
        {
            return std::nullopt; // already logged
        }
        rhi::ComputePipelineDesc pipelineDesc;
        pipelineDesc.shader = *shader;
        pipelineDesc.shaderPath = path;
        pipelineDesc.debugName = kPassNames[pass];
        impl->pipelines[pass] = device.createComputePipeline(pipelineDesc);
        bool created = impl->pipelines[pass].isValid();
        if (pass == kClear)
        {
            pipelineDesc.entryPoint = "csLocks";
            pipelineDesc.debugName = "FSR clear, locks";
            impl->clearLocksPipeline = device.createComputePipeline(pipelineDesc);
            created = created && impl->clearLocksPipeline.isValid();
        }
        if (!created)
        {
            return std::nullopt; // the device has logged why
        }
    }
    return Fsr3Upscaler(std::move(impl));
}

Fsr3Upscaler::Fsr3Upscaler(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
Fsr3Upscaler::~Fsr3Upscaler() = default;
Fsr3Upscaler::Fsr3Upscaler(Fsr3Upscaler&& other) noexcept = default;
Fsr3Upscaler& Fsr3Upscaler::operator=(Fsr3Upscaler&& other) noexcept = default;

void Fsr3Upscaler::reset()
{
    m_impl->frames = 0;
}

u32 Fsr3Upscaler::historyFrames() const
{
    return m_impl->frames;
}

u64 Fsr3Upscaler::memoryBytes() const
{
    const platform::Extent2D textures = m_impl->textureSize;
    const platform::Extent2D output = m_impl->outputSize;
    return 2 * (rhi::formatImageBytes(rhi::Format::R16Float, textures.width, textures.height) +
                rhi::formatImageBytes(rhi::Format::Rgba16Float, textures.width, textures.height) +
                rhi::formatImageBytes(rhi::Format::R8Unorm, textures.width, textures.height) +
                rhi::formatImageBytes(kHistoryFormat, output.width, output.height));
}

GraphTexture Fsr3Upscaler::addPass(RenderGraph& graph, const UpscalerParams& params)
{
    KAY_ASSERT_MSG(m_impl, "Fsr3Upscaler::addPass on a moved-from upscaler");
    KAY_ASSERT_MSG(params.current.isValid() && params.velocity.isValid() && params.depth.isValid(),
                   "Fsr3Upscaler::addPass needs hdr, the velocity and the depth");
    Impl& impl = *m_impl;
    const platform::Extent2D output =
        params.outputSize == platform::Extent2D{} ? params.size : params.outputSize;
    KAY_ASSERT_MSG(output.width >= params.size.width && output.height >= params.size.height,
                   "Fsr3Upscaler::addPass from {}x{} pixels to fewer, {}x{}", params.size.width,
                   params.size.height, output.width, output.height);
    // The textures of the 3D image can be larger than it (RenderSettings::dynamicResolution): so are ours,
    // and none is created when the image changes size.
    platform::Extent2D textures = graph.reservedSize(params.current);
    if (textures == platform::Extent2D{})
    {
        textures = params.size; // an imported texture
    }
    if (!impl.prepareImages(textures, output))
    {
        return {};
    }
    if (params.resetHistory)
    {
        impl.frames = 0;
    }
    impl.frames = std::min(impl.frames + 1, std::numeric_limits<u32>::max() - 1);
    const bool hasHistory = impl.frames > 1;
    const f32 sequenceLength = static_cast<f32>(std::max(params.jitterSampleCount, 1u));
    impl.sequenceLength =
        hasHistory ? impl.sequenceLength + std::clamp(sequenceLength - impl.sequenceLength, -1.0f, 1.0f)
                   : sequenceLength;

    const rhi::BufferHandle buffer = impl.constants.take(sizeof(Fsr3Constants));
    if (!buffer)
    {
        impl.frames = 0;
        return {}; // already logged
    }
    const Fsr3Constants constants = impl.frameConstants(params, output);
    std::memcpy(impl.device.mappedMemory(buffer).data(), &constants, sizeof(constants));
    const u64 address = impl.device.bufferAddress(buffer);

    // The images between the passes, and those between the frames.
    const auto transient =
        [&](platform::Extent2D size, platform::Extent2D reserved, rhi::Format format, std::string_view name)
    {
        TransientTextureDesc desc;
        desc.width = size.width;
        desc.height = size.height;
        desc.reservedWidth = reserved.width;
        desc.reservedHeight = reserved.height;
        desc.format = format;
        desc.debugName = name;
        return graph.createTexture(desc);
    };
    const u32 written = impl.read ^ 1u;
    const auto kept = [&](const Impl::Pair& pair, u32 image, std::string_view name)
    {
        return graph.importTexture(pair[image], rhi::TextureState::ShaderRead, name);
    };
    const platform::Extent2D size = params.size;
    const platform::Extent2D one{1, 1};
    FrameTextures frame;
    frame.color = params.current;
    frame.depth = params.depth;
    frame.velocity = params.velocity;
    frame.reactive = params.reactive;
    frame.dilatedVelocity = transient(size, textures, rhi::Format::Rg16Float, "FSR dilated velocity");
    frame.dilatedDepth = transient(size, textures, rhi::Format::R32Float, "FSR dilated depth");
    frame.reconstructedDepth = transient(size, textures, rhi::Format::R32Uint, "FSR reconstructed depth");
    frame.farthestDepth = transient(size, textures, rhi::Format::R16Float, "FSR farthest depth");
    frame.farthestDepthHalf =
        transient(halved(size), halved(textures), rhi::Format::R16Float, "FSR farthest depth, half");
    frame.shadingChange = transient(halved(size), halved(textures), rhi::Format::R8Unorm, "FSR light change");
    frame.newLocks = transient(output, output, rhi::Format::R8Unorm, "FSR new locks");
    frame.reactiveMasks = transient(size, textures, rhi::Format::Rgba8Unorm, "FSR reactive masks");
    frame.lumaInstability = transient(size, textures, rhi::Format::R16Float, "FSR instability");
    frame.frameInfo = transient(one, one, rhi::Format::Rgba16Float, "FSR frame info");
    frame.counter = transient(one, one, rhi::Format::R32Uint, "FSR counter");
    for (u32 level = 0; level < kFsr3MipLevels; ++level)
    {
        frame.pyramid[level] = transient(halved(size, level), halved(textures, level), rhi::Format::Rg16Float,
                                         kPyramidNames[level]);
    }
    frame.luma = kept(impl.luma, written, "FSR luminance");
    frame.lumaHistory = kept(impl.lumaHistory, written, "FSR luminance history");
    frame.accumulation = kept(impl.accumulation, written, "FSR accumulation");
    frame.output = kept(impl.color, written, "FSR image");
    // The images of the frame before are not in a state yet when there was none; the shaders do not read
    // them.
    if (hasHistory)
    {
        frame.previousLuma = kept(impl.luma, impl.read, "FSR previous luminance");
        frame.previousLumaHistory = kept(impl.lumaHistory, impl.read, "FSR previous luminance history");
        frame.previousAccumulation = kept(impl.accumulation, impl.read, "FSR previous accumulation");
        frame.history = kept(impl.color, impl.read, "FSR history");
    }

    // Adds a pass that reads and writes those textures, except the invalid ones, over `threads` pixels
    // in groups of `groupSize` on a side.
    const auto add = [&](Pass pass, std::initializer_list<GraphTexture> read,
                         std::initializer_list<GraphTexture> write, platform::Extent2D threads, u32 groupSize)
    {
        PassBuilder builder = graph.addPass(kPassNames[pass]);
        for (const GraphTexture texture : read)
        {
            if (texture.isValid())
            {
                builder.read(texture);
            }
        }
        for (const GraphTexture texture : write)
        {
            builder.write(texture);
        }
        builder.execute(
            [device = &impl.device, &graph, frame, address, pipeline = impl.pipelines[pass],
             locksPipeline = pass == kClear ? impl.clearLocksPipeline : rhi::PipelineHandle{}, output,
             groupsX = groupCount(threads.width, groupSize),
             groupsY = groupCount(threads.height, groupSize)](rhi::CommandList& commands)
            {
                commands.bindPipeline(pipeline);
                commands.pushConstants(pushConstantsOf(*device, graph, frame, address));
                commands.dispatch(groupsX, groupsY);
                if (locksPipeline)
                {
                    commands.bindPipeline(locksPipeline);
                    commands.dispatch(groupCount(output.width, kGroupSize),
                                      groupCount(output.height, kGroupSize));
                }
            });
    };
    add(kClear, {}, {frame.reconstructedDepth, frame.counter, frame.newLocks}, size, kGroupSize);
    add(kInputs, {frame.color, frame.depth, frame.velocity},
        {frame.dilatedVelocity, frame.dilatedDepth, frame.reconstructedDepth, frame.farthestDepth,
         frame.luma},
        size, kGroupSize);
    add(kLuminance, {frame.luma, frame.farthestDepth},
        {frame.counter, frame.frameInfo, frame.pyramid[5], frame.farthestDepthHalf}, size, kPyramidGroupSize);
    add(kLightPyramid, {frame.luma, frame.previousLuma, frame.dilatedVelocity},
        {frame.counter, frame.pyramid[0], frame.pyramid[1], frame.pyramid[2], frame.pyramid[3],
         frame.pyramid[4], frame.pyramid[5]},
        size, kPyramidGroupSize);
    add(kLightChange, {frame.pyramid[0], frame.pyramid[1], frame.pyramid[2]}, {frame.shadingChange},
        halved(size), kGroupSize);
    add(kReactivity,
        {frame.dilatedVelocity, frame.dilatedDepth, frame.reactive, frame.previousAccumulation,
         frame.shadingChange, frame.luma},
        {frame.reconstructedDepth, frame.reactiveMasks, frame.newLocks, frame.accumulation}, size,
        kGroupSize);
    add(kInstability,
        {frame.reactiveMasks, frame.dilatedVelocity, frame.frameInfo, frame.previousLumaHistory,
         frame.farthestDepthHalf, frame.luma},
        {frame.lumaHistory, frame.lumaInstability}, size, kGroupSize);
    add(kAccumulate,
        {frame.reactiveMasks, frame.dilatedVelocity, frame.history, frame.farthestDepthHalf, frame.luma,
         frame.lumaInstability, frame.color},
        {frame.output, frame.newLocks}, output, kGroupSize);

    impl.read = written;
    impl.previousSize = size;
    impl.previousJitter = params.jitter;
    return frame.output;
}

} // namespace kay::render

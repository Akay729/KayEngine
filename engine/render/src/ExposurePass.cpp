// SPDX-License-Identifier: MIT
#include "kay/render/ExposurePass.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// The average needs some pixels between the two percentiles.
constexpr f32 kMinPercentileRange = 0.01f;

// The part of the way still to go after `seconds` at `speed`.
[[nodiscard]] f32 remainingPart(f32 speed, f32 seconds)
{
    return std::exp(-std::clamp(speed, 0.0f, ExposureSettings::kMaxSpeed) * std::max(0.0f, seconds));
}

// The settings within their ranges, as shaders/exposure.slang reads them.
[[nodiscard]] ExposurePushConstants gpuSettings(const ExposureSettings& settings, f32 deltaSeconds)
{
    ExposurePushConstants constants;
    constants.minEv100 =
        std::clamp(settings.minEv100, ExposureSettings::kMinEv100, ExposureSettings::kMaxEv100);
    constants.maxEv100 = std::clamp(settings.maxEv100, constants.minEv100, ExposureSettings::kMaxEv100);
    constants.lowPercentile = std::clamp(settings.lowPercentile, 0.0f, 1.0f - kMinPercentileRange);
    constants.highPercentile =
        std::clamp(settings.highPercentile, constants.lowPercentile + kMinPercentileRange, 1.0f);
    constants.toLight = remainingPart(settings.speedToLight, deltaSeconds);
    constants.toDark = remainingPart(settings.speedToDark, deltaSeconds);
    return constants;
}

} // namespace

f32 exposureFromEv100(f32 ev100)
{
    return std::exp2(-ev100) / 1.2f;
}

f32 ev100FromLuminance(f32 luminance)
{
    return std::log2(luminance / (1.2f * kMiddleGray));
}

struct ExposurePass::Impl
{
    rhi::Device* device = nullptr;
    rhi::PipelineHandle histogramPipeline;
    rhi::PipelineHandle adaptPipeline;
    // GpuExposure: the histogram, empty between one frame and the next, and the exposure in use. One for all
    // the frames: each one starts from the exposure of the one before.
    rhi::BufferHandle state;
    // The copies of the exposure for the CPU, one for each frame in flight: addPass reads the one of the
    // frame that finished kFramesInFlight frames ago, then gives it to this frame.
    struct Readback
    {
        rhi::BufferHandle buffer;
        bool written = false; // a frame has been recorded with it
    };
    std::array<Readback, rhi::kFramesInFlight> readbacks{};
    u32 nextReadback = 0;
    bool startOver = true; // see reset
    std::optional<ExposureReading> reading;

    void destroy()
    {
        device->destroyPipeline(histogramPipeline); // invalid handles are ignored
        device->destroyPipeline(adaptPipeline);
        device->destroyBuffer(state);
        histogramPipeline = {};
        adaptPipeline = {};
        state = {};
        for (Readback& readback : readbacks)
        {
            device->destroyBuffer(readback.buffer);
            readback = Readback{};
        }
    }
};

std::optional<ExposurePass> ExposurePass::create(rhi::Device& device, const ExposurePassDesc& desc)
{
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.entryPoint = "csHistogram";
    pipelineDesc.debugName = "Exposure, histogram";
    impl->histogramPipeline = device.createComputePipeline(pipelineDesc);
    pipelineDesc.entryPoint = "csAdapt";
    pipelineDesc.debugName = "Exposure, adaptation";
    impl->adaptPipeline = device.createComputePipeline(pipelineDesc);
    rhi::BufferDesc stateDesc;
    stateDesc.size = sizeof(GpuExposure);
    stateDesc.debugName = "Exposure";
    impl->state = device.createBuffer(stateDesc);
    bool complete = impl->histogramPipeline && impl->adaptPipeline && impl->state;
    for (Impl::Readback& readback : impl->readbacks)
    {
        rhi::BufferDesc readbackDesc;
        readbackDesc.size = sizeof(GpuExposureState);
        readbackDesc.memory = rhi::MemoryType::Readback;
        readbackDesc.debugName = "Exposure, for the CPU";
        readback.buffer = device.createBuffer(readbackDesc);
        complete = complete && readback.buffer;
    }
    // The first histogram counts from zero; after that, each frame leaves it empty for the next.
    const GpuExposure empty;
    if (!complete || !device.uploadBuffer(impl->state, 0, std::as_bytes(std::span(&empty, 1))))
    {
        impl->destroy();
        return std::nullopt; // the device has logged why
    }
    return ExposurePass(std::move(impl));
}

ExposurePass::ExposurePass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

ExposurePass::~ExposurePass()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

ExposurePass::ExposurePass(ExposurePass&& other) noexcept = default;

ExposurePass& ExposurePass::operator=(ExposurePass&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            m_impl->destroy();
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

u64 ExposurePass::addPass(RenderGraph& graph, GraphTexture hdr, platform::Extent2D size,
                          const ExposureSettings& settings, f32 deltaSeconds)
{
    KAY_ASSERT_MSG(m_impl != nullptr, "ExposurePass::addPass on a moved-from pass");
    Impl& impl = *m_impl;
    Impl::Readback& readback = impl.readbacks[impl.nextReadback];
    impl.nextReadback = (impl.nextReadback + 1) % rhi::kFramesInFlight;
    if (readback.written)
    {
        GpuExposureState state;
        std::memcpy(&state, impl.device->mappedMemory(readback.buffer).data(), sizeof(state));
        impl.reading = ExposureReading{state.ev100, state.meteredEv100, state.pixelCount};
    }
    readback.written = true;

    const u64 address = impl.device->bufferAddress(impl.state);
    ExposurePushConstants constants = gpuSettings(settings, deltaSeconds);
    constants.exposure = address;
    constants.readback = impl.device->bufferAddress(readback.buffer);
    constants.size = {size.width, size.height};
    constants.reset = impl.startOver ? 1 : 0;
    impl.startOver = false;
    graph.addPass(kName).read(hdr).execute(
        [device = impl.device, &graph, hdr, constants, histogram = impl.histogramPipeline,
         adapt = impl.adaptPipeline, state = impl.state,
         copy = readback.buffer](rhi::CommandList& commands) mutable
        {
            const auto groups = [](u32 pixels)
            {
                return (pixels + kExposureTileSize - 1) / kExposureTileSize;
            };
            constants.hdr = device->textureIndex(graph.texture(hdr));
            commands.bindPipeline(histogram);
            commands.pushConstants(constants);
            commands.dispatch(groups(constants.size[0]), groups(constants.size[1]));
            // The graph knows textures only: the barriers of the buffers are recorded here. This one also
            // makes the adaptation wait for the pass "Tonemap" of the frame before, which reads the exposure.
            commands.bufferBarriers(std::array{state});
            commands.bindPipeline(adapt);
            commands.dispatch(1);
            // For the pass "Tonemap" of this frame, the histogram of the next one and the CPU.
            commands.bufferBarriers(std::array{state, copy});
        });
    return address + offsetof(GpuExposure, state);
}

void ExposurePass::reset()
{
    KAY_ASSERT(m_impl != nullptr);
    m_impl->startOver = true;
}

std::optional<ExposureReading> ExposurePass::reading() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->reading;
}

} // namespace kay::render

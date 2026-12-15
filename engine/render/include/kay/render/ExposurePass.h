// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

// The factor that brings the luminances of hdr, in cd/m², to the image, where 1 is white, for the exposure
// value `ev100`: 1 / (1.2 × 2^EV100) (Lagarde and de Rousiers, "Moving Frostbite to PBR", 2014). It is 1 at
// -0.263 EV.
[[nodiscard]] f32 exposureFromEv100(f32 ev100);
// What the automatic exposure makes of the average of the image: the middle gray, 18% of white. The light
// meter of a camera aims at 10% and leaves a room with pale walls dark.
inline constexpr f32 kMiddleGray = 0.18f;
// The EV100 at which an image whose average luminance is `luminance`, in cd/m², becomes kMiddleGray on
// average.
[[nodiscard]] f32 ev100FromLuminance(f32 luminance);

struct ExposurePassDesc
{
    // SPIR-V of shaders/exposure.slang (bin/shaders/exposure.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipelines when it changes (F5).
    std::filesystem::path shaderPath;
};

// What the automatic exposure did in a frame, as the GPU wrote it.
struct ExposureReading
{
    // The exposure value in use, on its way to the other one.
    f32 ev100 = 0.0f;
    // The one the image asked for, within the limits of the settings.
    f32 meteredEv100 = 0.0f;
    // The pixels measured: one in four, every other one of every other row.
    u32 pixelCount = 0;

    friend bool operator==(const ExposureReading&, const ExposureReading&) = default;
};

// The pass "Exposure", the automatic exposure (ExposureMode::Automatic): a histogram of the luminance of hdr,
// on a logarithmic scale, whose average without the darkest and the brightest pixels says the exposure value
// the image asks for, the one that makes it the middle gray; the one in use moves toward it, at the speeds of
// the settings. Two compute shaders, shaders/exposure.slang. The result stays in a buffer of the GPU, from
// frame to frame: the pass "Tonemap" reads it there in the same frame, without waiting for the CPU, which
// gets a copy some frames later for the debug panel. Created after the Device and destroyed before it.
class ExposurePass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "Exposure";

    // Creates the pipelines and the buffers; nullopt (logged) when they cannot be created.
    [[nodiscard]] static std::optional<ExposurePass> create(rhi::Device& device,
                                                            const ExposurePassDesc& desc);
    // Destroys the pipelines and the buffers; the device lets them go once the GPU has finished with them.
    ~ExposurePass();
    ExposurePass(ExposurePass&& other) noexcept;
    ExposurePass& operator=(ExposurePass&& other) noexcept;
    ExposurePass(const ExposurePass&) = delete;
    ExposurePass& operator=(const ExposurePass&) = delete;

    // Adds the pass to `graph`, after the last one that draws into `hdr`, an image of `size` pixels with
    // linear colors in cd/m². The exposure moves by `deltaSeconds`, the time since the frame before: the
    // first time, and after reset, it goes straight to what the image asks for. Returns the GPU address of
    // the exposure, for TonemapParams::automaticExposure of a pass that comes after in the same graph. The
    // compensation of the settings is not part of it: TonemapParams::exposure takes it. Call it once per
    // frame, before executing the graph, and only for graphs that are executed; `graph` must live until then.
    [[nodiscard]] u64 addPass(RenderGraph& graph, GraphTexture hdr, platform::Extent2D size,
                              const ExposureSettings& settings, f32 deltaSeconds);
    // The next addPass starts over, without adapting: after a cut to another camera or another scene, or
    // after frames without the pass.
    void reset();

    // What the pass did in the last frame the GPU has finished, rhi::kFramesInFlight calls of addPass ago;
    // nullopt until there is one.
    [[nodiscard]] std::optional<ExposureReading> reading() const;

private:
    struct Impl;
    explicit ExposurePass(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render

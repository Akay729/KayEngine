// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/Upscaler.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

struct Fsr3UpscalerDesc
{
    // The folder of the compiled shaders, with those of shaders/fsr3/ (fsr3_*.spv).
    std::filesystem::path shaderFolder;
    // Added to the usages of the images of the history, for example CopySource to read them back in a test.
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
};

// AMD FidelityFX Super Resolution 3.1, the upscaler (AntiAliasing::Fsr3): from half the pixels of the output
// on a side it rebuilds more detail than TaaPass does, for more work. It runs AMD's shaders as they are
// (shaders/thirdparty/fsr3/) in seven compute passes of the graph, each with its time in the panel, and one
// that clears what they fill only in part; the host code of AMD's library, which would call Vulkan on its
// own, is not used. Without AMD's sharpening: that of the pass "Tonemap" does it. Besides the history, two
// images as large as the output, it keeps six as large as the 3D image between frames: see memoryBytes. They
// come with the first addPass. Created after the Device and destroyed before it.
class Fsr3Upscaler final : public Upscaler
{
public:
    // The names of the passes in the graph, in the debug panel and in the statistics, in their order.
    static constexpr std::array<std::string_view, 8> kPassNames = {
        "FSR clear",        "FSR inputs",     "FSR luminance",   "FSR light pyramid",
        "FSR light change", "FSR reactivity", "FSR instability", "FSR accumulate"};
    static constexpr rhi::Format kHistoryFormat = rhi::Format::Rgba16Float;
    // How much a transparent surface that covers the whole pixel takes away from the history, from 0 to 1.
    static constexpr f32 kReactiveness = 0.5f;

    // Reads the shaders and creates the pipelines; nullopt (logged) when it cannot.
    [[nodiscard]] static std::optional<Fsr3Upscaler> create(rhi::Device& device,
                                                            const Fsr3UpscalerDesc& desc);
    // Destroys the pipelines and the images; the device lets them go once the GPU has finished with them.
    ~Fsr3Upscaler() override;
    Fsr3Upscaler(Fsr3Upscaler&& other) noexcept;
    Fsr3Upscaler& operator=(Fsr3Upscaler&& other) noexcept;
    Fsr3Upscaler(const Fsr3Upscaler&) = delete;
    Fsr3Upscaler& operator=(const Fsr3Upscaler&) = delete;

    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, const UpscalerParams& params) override;
    void reset() override;
    [[nodiscard]] u32 historyFrames() const override;
    // The bytes of the images that stay between frames, 0 before the first addPass.
    [[nodiscard]] u64 memoryBytes() const;

private:
    struct Impl;
    explicit Fsr3Upscaler(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl; // nullptr once moved from
};

} // namespace kay::render

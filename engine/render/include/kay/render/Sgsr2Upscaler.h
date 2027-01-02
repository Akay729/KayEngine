// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/Upscaler.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

struct Sgsr2UpscalerDesc
{
    // SPIR-V of shaders/sgsr2.slang (bin/shaders/sgsr2.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipelines when it changes (F5).
    std::filesystem::path shaderPath;
    // Added to the usages of the two images of the history, for example CopySource to read them back in a
    // test.
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
};

// Snapdragon Game Super Resolution 2, the upscaler for the weak GPUs (AntiAliasing::Sgsr2): made for those of
// phones, it does in two compute passes, shaders/sgsr2.slang, a simpler version of what Fsr3Upscaler does in
// seven. Between frames it keeps only its history, two images as large as the output, as TaaPass does.
// Created after the Device and destroyed before it.
class Sgsr2Upscaler final : public Upscaler
{
public:
    // The names of the passes in the graph, in the debug panel and in the statistics, in their order.
    static constexpr std::array<std::string_view, 2> kPassNames = {"SGSR convert", "SGSR upscale"};
    static constexpr rhi::Format kHistoryFormat = rhi::Format::Rgba16Float;
    // The side of the groups of pixels of the shaders.
    static constexpr u32 kGroupSize = 8;

    // Creates the pipelines; nullopt (logged) when they cannot be created. The images of the history come
    // with the first addPass.
    [[nodiscard]] static std::optional<Sgsr2Upscaler> create(rhi::Device& device,
                                                             const Sgsr2UpscalerDesc& desc);
    // Destroys the pipelines and the history; the device lets them go once the GPU has finished with them.
    ~Sgsr2Upscaler() override;
    Sgsr2Upscaler(Sgsr2Upscaler&& other) noexcept;
    Sgsr2Upscaler& operator=(Sgsr2Upscaler&& other) noexcept;
    Sgsr2Upscaler(const Sgsr2Upscaler&) = delete;
    Sgsr2Upscaler& operator=(const Sgsr2Upscaler&) = delete;

    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, const UpscalerParams& params) override;
    void reset() override;
    [[nodiscard]] u32 historyFrames() const override;

private:
    explicit Sgsr2Upscaler(rhi::Device& device) : m_device(&device) {}
    // Replaces the images of the history with two of `size` pixels; false (logged) when they cannot be made.
    [[nodiscard]] bool createHistory(platform::Extent2D size);
    void destroyHistory();
    void destroy();

    rhi::Device* m_device = nullptr;
    rhi::PipelineHandle m_convertPipeline;
    rhi::PipelineHandle m_upscalePipeline;
    rhi::TextureUsage m_extraUsage = rhi::TextureUsage::None;
    std::array<rhi::TextureHandle, 2> m_history{};
    platform::Extent2D m_size{0, 0};
    u32 m_read = 0;   // which image of m_history holds the history: the other one is written
    u32 m_frames = 0; // historyFrames; 0 until the next addPass starts the history over
};

} // namespace kay::render

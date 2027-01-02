// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/render/ExposurePass.h"
#include "kay/render/FrameHistory.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/TimingAverages.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

class RenderGraph;

// How much of the memory of the process a system of the program holds, as the system itself declares it
// (systemMemoryBytes of assets, Scene, Renderer...).
struct SystemMemoryPart
{
    const char* name = ""; // a literal: the panel keeps the pointer
    u64 bytes = 0;
};

// The engine's debug panel, an ImGui window. It shows the frame rate on screen and the one the machine could
// reach; graphs of the last frames, where a stutter shows; the CPU and GPU time of the frame and of each
// pass; the memory, of the system and of the GPU; and the GPU and its driver. Its controls change a
// RenderSettings: vsync, the frame-rate limit, anisotropy, the resolution of the 3D image, what the frame
// shows (its image or a target of the G-buffer), the antialiasing (with the MSAA's samples and the memory of
// its G-buffer), the exposure and the tonemapping, the emitted and the ambient light with its occlusion, and
// the passes that can be turned off. The figures are averages over one second, except those of the graphs,
// which are about the frames in them. Every iteration of the frame loop:
//
//     applyDeviceSettings(device, settings);
//     const bool drawing = device.beginFrame(window.pixelSize());
//     if (drawing)
//     {
//         imgui.beginFrame(input, frameInput);
//         panel.draw(device, settings, renderer.exposure());
//         // build the graph with the settings, add imgui.addPass, execute it, endFrame
//     }
//     if (panel.update(device, drawing ? &graph : nullptr))
//     {
//         // new figures (panel.figures()), once a second: for example for the window title
//     }
class DebugPanel
{
public:
    // Title of the panel's window. A program adds lines of its own by opening a window with the same title
    // (ImGui::Begin(DebugPanel::kWindowName)) after draw: ImGui appends them to the panel.
    static constexpr const char* kWindowName = "KayEngine";

    // Takes in the times of this iteration: those of the frame the device finished last, and the CPU times
    // of the passes of `drawnGraph`, the graph executed in this iteration (nullptr when no frame was drawn).
    // Once a second it computes new figures and reads the memory statistics again; then it returns true.
    bool update(const rhi::Device& device, const RenderGraph* drawnGraph);
    // The figures of the last whole second; all zero during the first.
    [[nodiscard]] const FrameFigures& figures() const { return m_figures; }
    // The last finished frames one by one, those of the graphs.
    [[nodiscard]] const FrameHistory& history() const { return m_history; }
    // The parts of the memory of the process that the program knows, shown under its total: render does not
    // know the scene, so it cannot ask. Call it when update has returned true, so that total and parts are of
    // the same moment. Without parts the panel shows the total alone.
    void setSystemMemory(std::span<const SystemMemoryPart> parts);
    // Draws the panel, after ImGuiRenderer::beginFrame and before addPass. Its controls write `settings`:
    // the code that builds the frame reads them, and applyDeviceSettings passes vsync and anisotropy on.
    // `exposure` is the exposure value in use, shown next to its settings: Renderer::exposure. `imageSize` is
    // the size of the 3D image (Renderer::imageSize), which the dynamic resolution changes; without it, the
    // one that the settings ask for.
    void draw(const rhi::Device& device, RenderSettings& settings,
              const std::optional<ExposureReading>& exposure = std::nullopt,
              platform::Extent2D imageSize = {});

private:
    void drawFrameFigures();
    void drawFrameHistory();
    void drawPasses(RenderSettings& settings);
    void drawSettings(const rhi::Device& device, RenderSettings& settings, platform::Extent2D imageSize);
    void drawResolution(const rhi::Device& device, RenderSettings& settings, platform::Extent2D imageSize);
    void drawExposure(RenderSettings& settings, const std::optional<ExposureReading>& exposure);
    void drawMemory();
    void drawGpu(const rhi::Device& device);
    // One line of text, formatted into m_text.
    template <typename... Args>
    void text(std::format_string<Args...> format, Args&&... args);

    // The figures written over the graphs, computed once a second like the averages, to be readable.
    struct HistoryFigures
    {
        std::array<FrameTimeFigures, kFrameTimes.size()> times; // in the order of kFrameTimes
        u32 lateFor60Fps = 0;
        u32 lateFor30Fps = 0;
    };

    // The height of the 3D image in the last frames drawn, in percent of the output's: a ring.
    static constexpr u32 kScaleHistory = 240;
    std::array<f32, kScaleHistory> m_scales{};
    u32 m_nextScale = 0;

    TimingAverages m_averages;
    FrameFigures m_figures;
    FrameHistory m_history;
    HistoryFigures m_historyFigures;
    rhi::MemoryStats m_memory;
    std::optional<u64> m_processMemory;           // processMemoryBytes, read with m_memory
    std::vector<SystemMemoryPart> m_systemMemory; // the last setSystemMemory
    bool m_started = false;                       // update has run: m_interval and m_memory hold something
    Stopwatch m_interval;                         // since the figures were last computed
    std::vector<PassCpuTime> m_passTimes;         // update's working memory
    std::string m_text;                           // text's working memory
    bool m_demoShown = false;                     // ImGui's demo window, opened from the panel
};

} // namespace kay::render

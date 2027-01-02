// SPDX-License-Identifier: MIT
#include "kay/render/DebugPanel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <imgui.h>

#include "kay/core/Assert.h"
#include "kay/core/Memory.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/ShadowPass.h"

namespace kay::render
{
namespace
{

// The figures are averages over this interval.
constexpr f64 kRefreshSeconds = 1.0;
constexpr f64 kBytesPerMiB = 1024.0 * 1024.0;

[[nodiscard]] f64 mebibytes(u64 bytes)
{
    return static_cast<f64>(bytes) / kBytesPerMiB;
}

// "Off" for anisotropy 1, "8x" for 8.
[[nodiscard]] std::string anisotropyLabel(u32 anisotropy)
{
    return anisotropy <= 1 ? std::string("Off") : std::format("{}x", anisotropy);
}

// The frame rates offered as limits besides the display's.
constexpr std::array<u32, 4> kFrameRateChoices = {30, 60, 120, 240};

// "Off", "Display" or "60 fps".
[[nodiscard]] std::string frameRateLimitLabel(FrameRateLimit limit, u32 framesPerSecond)
{
    switch (limit)
    {
        case FrameRateLimit::Off:
            return "Off";
        case FrameRateLimit::Display:
            return "Display";
        case FrameRateLimit::Custom:
            return std::format("{} fps", framesPerSecond);
    }
    KAY_UNREACHABLE();
    return {};
}

// The frame budgets drawn as lines over the graphs of the last frames: 60 and 30 frames per second.
constexpr f64 kBudget60Fps = 1000.0 / 60.0;
constexpr f64 kBudget30Fps = 1000.0 / 30.0;
// A frame is late when it goes over a budget by more than this factor. With vsync at 60 Hz the intervals
// waver around 16.7 ms (up to 18.7 measured without a stutter): counting from the budget itself would call
// half of the frames late. A missed refresh, at least 1.25 times the budget up to 240 Hz, still counts.
constexpr f64 kLateFactor = 1.2;
// The graphs share a scale that never changes, so that heights can be compared; a longer time fills its
// column, and its value is in the text.
constexpr f32 kGraphMilliseconds = 50.0f;
// One pixel wide each.
constexpr u32 kGraphColumns = FrameHistory::kFrameCount / 2;
constexpr f32 kGraphHeight = 54.0f;

// A menu with one of `qualities`, an array of an enum that toString names.
template <typename Qualities, typename Quality>
void chooseQuality(const char* label, const Qualities& qualities, Quality& current)
{
    if (!ImGui::BeginCombo(label, toString(current).data()))
    {
        return;
    }
    for (const Quality quality : qualities)
    {
        const bool selected = quality == current;
        if (ImGui::Selectable(toString(quality).data(), selected))
        {
            current = quality;
        }
        if (selected)
        {
            ImGui::SetItemDefaultFocus();
        }
    }
    ImGui::EndCombo();
}

} // namespace

bool DebugPanel::update(const rhi::Device& device, const RenderGraph* drawnGraph)
{
    if (!m_started)
    {
        // The first interval starts here, not when the panel was created: loading does not count.
        m_started = true;
        m_interval.reset();
        m_memory = device.memoryStats();
        m_processMemory = processMemoryBytes();
    }
    m_averages.addFrameTimings(device.frameTimings());
    m_history.addFrameTimings(device.frameTimings());
    if (drawnGraph != nullptr)
    {
        m_passTimes.clear();
        for (u32 pass = 0; pass < drawnGraph->passCount(); ++pass)
        {
            m_passTimes.push_back({drawnGraph->passName(pass), drawnGraph->passCpuMilliseconds(pass)});
        }
        m_averages.addPassCpuTimes(m_passTimes);
        m_averages.addDrawnFrame();
    }

    const f64 elapsed = m_interval.elapsedSeconds();
    if (elapsed < kRefreshSeconds)
    {
        return false;
    }
    m_figures = m_averages.takeAverages(elapsed);
    for (const FrameTime time : kFrameTimes)
    {
        m_historyFigures.times[static_cast<usize>(time)] = m_history.figures(time);
    }
    m_historyFigures.lateFor60Fps = m_history.framesOver(FrameTime::Interval, kLateFactor * kBudget60Fps);
    m_historyFigures.lateFor30Fps = m_history.framesOver(FrameTime::Interval, kLateFactor * kBudget30Fps);
    // Reading the memory statistics walks the allocator's blocks: once a second is enough.
    m_memory = device.memoryStats();
    m_processMemory = processMemoryBytes();
    m_interval.reset();
    return true;
}

void DebugPanel::setSystemMemory(std::span<const SystemMemoryPart> parts)
{
    m_systemMemory.assign(parts.begin(), parts.end());
}

void DebugPanel::draw(const rhi::Device& device, RenderSettings& settings,
                      const std::optional<ExposureReading>& exposure, platform::Extent2D imageSize)
{
    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_FirstUseEver);
    // Begin returns false while the window is collapsed; End goes with it either way.
    if (ImGui::Begin(kWindowName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        drawFrameFigures();
        drawFrameHistory();
        drawPasses(settings);
        drawSettings(device, settings, imageSize);
        drawExposure(settings, exposure);
        drawMemory();
        drawGpu(device);
        ImGui::Separator();
        ImGui::Checkbox("ImGui demo", &m_demoShown);
    }
    ImGui::End();
    if (m_demoShown)
    {
        ImGui::ShowDemoWindow(&m_demoShown);
    }
}

template <typename... Args>
void DebugPanel::text(std::format_string<Args...> format, Args&&... args)
{
    m_text.clear();
    std::format_to(std::back_inserter(m_text), format, std::forward<Args>(args)...);
    ImGui::TextUnformatted(m_text.data(), m_text.data() + m_text.size());
}

void DebugPanel::drawFrameFigures()
{
    const FrameFigures& figures = m_figures;
    if (figures.timedFrames == 0)
    {
        text("{:.0f} fps", figures.framesPerSecond);
        ImGui::TextDisabled("Waiting for the first measurements");
        return;
    }
    text("{:.0f} fps, {:.0f} possible (limited by the {})", figures.framesPerSecond,
         figures.possibleFramesPerSecond, figures.limitedByGpu ? "GPU" : "CPU");
    if (figures.hasGpuTime)
    {
        text("CPU {:.3f} ms, GPU {:.3f} ms per frame", figures.cpuMilliseconds, figures.gpuMilliseconds);
    }
    else
    {
        text("CPU {:.3f} ms per frame, GPU time not available", figures.cpuMilliseconds);
    }
    if (figures.hasLatency)
    {
        text("{:.1f} ms from the input to the screen", figures.latencyMilliseconds);
    }
}

void DebugPanel::drawFrameHistory()
{
    if (!ImGui::CollapsingHeader("Last frames", ImGuiTreeNodeFlags_DefaultOpen))
    {
        return;
    }
    const auto graph = [this](FrameTime time, const char* name)
    {
        const FrameTimeFigures& figures = m_historyFigures.times[static_cast<usize>(time)];
        if (figures.frames > 0)
        {
            text("{}: median {:.2f}, p99 {:.2f}, max {:.2f} ms", name, figures.medianMilliseconds,
                 figures.p99Milliseconds, figures.maxMilliseconds);
        }
        else
        {
            text("{}: -", name);
        }

        std::array<f32, kGraphColumns> columns{};
        m_history.columnMaxima(time, columns);
        const ImVec2 padding = ImGui::GetStyle().FramePadding;
        ImGui::PushID(name);
        ImGui::PlotHistogram("##graph", columns.data(), static_cast<int>(columns.size()), 0, nullptr, 0.0f,
                             kGraphMilliseconds,
                             ImVec2(static_cast<f32>(kGraphColumns) + 2.0f * padding.x, kGraphHeight));
        ImGui::PopID();

        // The budgets: a line over the columns, and its value beside the graph.
        const ImVec2 low = ImGui::GetItemRectMin();
        const ImVec2 high = ImGui::GetItemRectMax();
        const ImU32 color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        const f32 bottom = high.y - padding.y;
        const f32 height = bottom - (low.y + padding.y);
        for (const f64 budget : {kBudget60Fps, kBudget30Fps})
        {
            const f32 y = bottom - height * static_cast<f32>(budget) / kGraphMilliseconds;
            ImGui::GetWindowDrawList()->AddLine(ImVec2(low.x, y), ImVec2(high.x, y), color);
            m_text.clear();
            std::format_to(std::back_inserter(m_text), "{:.1f}", budget);
            ImGui::GetWindowDrawList()->AddText(
                ImVec2(high.x + padding.x, y - 0.5f * ImGui::GetTextLineHeight()), color, m_text.data(),
                m_text.data() + m_text.size());
        }
    };
    graph(FrameTime::Interval, "Interval");
    const HistoryFigures& figures = m_historyFigures;
    text("Late for 60 fps: {}, for 30 fps: {}, of {} frames", figures.lateFor60Fps, figures.lateFor30Fps,
         figures.times[static_cast<usize>(FrameTime::Interval)].frames);
    graph(FrameTime::Cpu, "CPU");
    graph(FrameTime::Gpu, "GPU");
}

void DebugPanel::drawPasses(RenderSettings& settings)
{
    constexpr ImGuiTableFlags kFlags =
        ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV;
    if (!ImGui::BeginTable("Passes", 4, kFlags))
    {
        return;
    }
    ImGui::TableSetupColumn("Pass");
    ImGui::TableSetupColumn("GPU ms");
    ImGui::TableSetupColumn("CPU ms");
    ImGui::TableSetupColumn("On");
    ImGui::TableHeadersRow();

    // One row per pass: the name, the times and, for a pass declared in the settings, its switch.
    const auto row = [this, &settings](std::string_view name, u32 depth, std::optional<f64> gpuMilliseconds,
                                       std::optional<f64> cpuMilliseconds)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        text("{:{}}{}", "", 2 * depth, name); // nested timers are indented
        ImGui::TableNextColumn();
        if (gpuMilliseconds)
        {
            text("{:.3f}", *gpuMilliseconds);
        }
        else
        {
            ImGui::TextDisabled("-");
        }
        ImGui::TableNextColumn();
        if (cpuMilliseconds)
        {
            text("{:.3f}", *cpuMilliseconds);
        }
        else
        {
            ImGui::TextDisabled("-");
        }
        ImGui::TableNextColumn();
        const auto passSwitch = std::find_if(settings.passes.begin(), settings.passes.end(),
                                             [name](const PassSwitch& pass) { return pass.name == name; });
        if (passSwitch != settings.passes.end())
        {
            ImGui::PushID(passSwitch->name.c_str());
            ImGui::Checkbox("##enabled", &passSwitch->enabled);
            ImGui::PopID();
        }
    };

    for (const PassFigures& pass : m_figures.passes)
    {
        row(pass.name, pass.depth, pass.hasGpuTime ? std::optional(pass.gpuMilliseconds) : std::nullopt,
            pass.hasCpuTime ? std::optional(pass.cpuMilliseconds) : std::nullopt);
    }
    // Declared passes that have not been timed yet: they still need their switch.
    for (const PassSwitch& pass : settings.passes)
    {
        const bool timed =
            std::any_of(m_figures.passes.begin(), m_figures.passes.end(),
                        [&pass](const PassFigures& figures) { return figures.name == pass.name; });
        if (!timed)
        {
            row(pass.name, 0, std::nullopt, std::nullopt);
        }
    }
    ImGui::EndTable();
}

void DebugPanel::drawResolution(const rhi::Device& device, RenderSettings& settings,
                                platform::Extent2D imageSize)
{
    int percent = static_cast<int>(std::lround(settings.resolutionScale * 100.0f));
    const int minPercent = static_cast<int>(std::lround(RenderSettings::kMinResolutionScale * 100.0f));
    const int maxPercent = static_cast<int>(std::lround(RenderSettings::kMaxResolutionScale * 100.0f));
    if (ImGui::SliderInt("Resolution", &percent, minPercent, maxPercent, "%d%%",
                         ImGuiSliderFlags_AlwaysClamp))
    {
        settings.resolutionScale = static_cast<f32>(percent) / 100.0f;
    }
    // Supersampling by its usual names: how many pixels of the 3D image make one of the output.
    if (ImGui::SmallButton("100%"))
    {
        settings.resolutionScale = 1.0f;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("SSAA 2x"))
    {
        settings.resolutionScale = 1.41f;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("SSAA 4x"))
    {
        settings.resolutionScale = 2.0f;
    }
    ImGui::Checkbox("Dynamic resolution", &settings.dynamicResolution.enabled);
    if (settings.dynamicResolution.enabled && !settings.hasDynamicResolution())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("(off above 100%% and for the views)");
    }
    const platform::Extent2D output = device.backbufferSize();
    const platform::Extent2D scene =
        imageSize == platform::Extent2D{} ? settings.sceneExtent(output) : imageSize;
    const f32 scale = 100.0f * static_cast<f32>(scene.height) / static_cast<f32>(std::max(output.height, 1u));
    if (settings.hasDynamicResolution())
    {
        ImGui::SliderFloat("Target", &settings.dynamicResolution.targetFrameRate,
                           DynamicResolutionSettings::kMinFrameRate, DynamicResolutionSettings::kMaxFrameRate,
                           "%.0f fps", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        int minimum = static_cast<int>(std::lround(settings.dynamicResolution.minScale * 100.0f));
        constexpr int kMinimum = static_cast<int>(DynamicResolutionSettings::kMinScale * 100.0f);
        if (ImGui::SliderInt("Minimum", &minimum, kMinimum, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp))
        {
            settings.dynamicResolution.minScale = static_cast<f32>(minimum) / 100.0f;
        }
        m_scales[m_nextScale] = scale;
        m_nextScale = (m_nextScale + 1) % kScaleHistory;
        m_text.clear();
        std::format_to(std::back_inserter(m_text), "{:.0f}%", scale);
        ImGui::PlotLines("Scale", m_scales.data(), static_cast<int>(kScaleHistory),
                         static_cast<int>(m_nextScale), m_text.c_str(), 0.0f, 100.0f,
                         ImVec2(0.0f, kGraphHeight));
    }
    text("3D image {}x{}, output {}x{}", scene.width, scene.height, output.width, output.height);
}

void DebugPanel::drawSettings(const rhi::Device& device, RenderSettings& settings,
                              platform::Extent2D imageSize)
{
    if (!ImGui::CollapsingHeader("Settings", ImGuiTreeNodeFlags_DefaultOpen))
    {
        return;
    }

    ImGui::Checkbox("Vsync", &settings.vsync);
    ImGui::SameLine();
    const std::optional<rhi::PresentMode> presentMode = device.presentMode();
    text("(present mode: {})", presentMode ? rhi::toString(*presentMode) : std::string_view("none"));
    ImGui::Checkbox("Low latency", &settings.lowLatency);
    ImGui::SetItemTooltip("%s", device.presentWaitSupported()
                                    ? "Waits for the GPU and the screen before reading the input, not after"
                                    : "Waits for the GPU before reading the input, not after. This driver "
                                      "does not tell when a frame is on the screen");

    // Off, the display's refresh rate or a few common rates; a rate chosen elsewhere (the sandbox's
    // --fps-limit) shows in the preview. Beside it, the limit the device uses, which applyDeviceSettings sets
    // at the next iteration.
    const u32 customRate =
        std::clamp(settings.customFrameRate, RenderSettings::kMinFrameRate, RenderSettings::kMaxFrameRate);
    if (ImGui::BeginCombo("Frame limit", frameRateLimitLabel(settings.frameRateLimit, customRate).c_str()))
    {
        const auto choice = [&settings, customRate](FrameRateLimit limit, u32 framesPerSecond)
        {
            const bool selected = settings.frameRateLimit == limit &&
                                  (limit != FrameRateLimit::Custom || customRate == framesPerSecond);
            if (ImGui::Selectable(frameRateLimitLabel(limit, framesPerSecond).c_str(), selected))
            {
                settings.frameRateLimit = limit;
                if (limit == FrameRateLimit::Custom)
                {
                    settings.customFrameRate = framesPerSecond;
                }
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        };
        choice(FrameRateLimit::Off, 0);
        choice(FrameRateLimit::Display, 0);
        for (const u32 framesPerSecond : kFrameRateChoices)
        {
            choice(FrameRateLimit::Custom, framesPerSecond);
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    const f64 deviceLimit = device.frameRateLimit();
    if (deviceLimit > 0.0)
    {
        text("({:.0f} fps)", deviceLimit);
    }
    else if (settings.frameRateLimit == FrameRateLimit::Display)
    {
        text("(display rate unknown: no limit)");
    }
    else
    {
        text("(no limit)");
    }

    // The values the device uses, powers of two up to its limit (and the limit itself, should it be another
    // number). The combo shows the anisotropy in use, which applyDeviceSettings sets at the next iteration.
    const u32 maxAnisotropy = device.maxAnisotropy();
    const u32 currentAnisotropy = device.anisotropy();
    if (ImGui::BeginCombo("Anisotropy", anisotropyLabel(currentAnisotropy).c_str()))
    {
        for (u32 value = 1;; value = std::min(2 * value, maxAnisotropy))
        {
            const bool selected = value == currentAnisotropy;
            if (ImGui::Selectable(anisotropyLabel(value).c_str(), selected))
            {
                settings.anisotropy = value;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
            if (value >= maxAnisotropy)
            {
                break;
            }
        }
        ImGui::EndCombo();
    }

    drawResolution(device, settings, imageSize);
    // The final image, a target of the G-buffer or the ambient occlusion (GBufferViewPass), or the lightmaps'
    // layout (LightmapViewPass); the depth shows up to a range.
    if (ImGui::BeginCombo("View", toString(settings.gbufferView).data()))
    {
        for (const GBufferView view : kGBufferViews)
        {
            const bool selected = view == settings.gbufferView;
            if (ImGui::Selectable(toString(view).data(), selected))
            {
                settings.gbufferView = view;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if (settings.gbufferView == GBufferView::Depth)
    {
        ImGui::SliderFloat("Depth range", &settings.depthViewRange, RenderSettings::kMinDepthViewRange,
                           RenderSettings::kMaxDepthViewRange, "%.1f m",
                           ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    }

    // How the frame smooths the jagged edges; the TAA's sharpening.
    if (ImGui::BeginCombo("Antialiasing", toString(settings.antiAliasing).data()))
    {
        for (const AntiAliasing antiAliasing : kAntiAliasings)
        {
            const bool selected = antiAliasing == settings.antiAliasing;
            if (ImGui::Selectable(toString(antiAliasing).data(), selected))
            {
                settings.antiAliasing = antiAliasing;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if (isTemporal(settings.antiAliasing))
    {
        ImGui::SliderFloat("Sharpness", &settings.taa.sharpness, 0.0f, TaaSettings::kMaxSharpness, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
    }
    if (settings.antiAliasing == AntiAliasing::Fxaa)
    {
        chooseQuality("Quality##fxaa", kFxaaQualities, settings.fxaa.quality);
    }
    if (settings.antiAliasing == AntiAliasing::Smaa)
    {
        chooseQuality("Quality##smaa", kSmaaQualities, settings.smaa.quality);
    }
    if (settings.antiAliasing == AntiAliasing::Msaa)
    {
        // Only the counts that every target of the G-buffer supports on this GPU; the preview shows the one
        // the renderer uses. Beside them, the memory of the G-buffer, which grows with the samples.
        const u32 supported = msaaSampleCounts(device);
        const u32 samples = nearestSampleCount(supported, settings.msaa.samples);
        if (ImGui::BeginCombo("Samples", std::format("{}x", samples).c_str()))
        {
            for (const u32 count : MsaaSettings::kSampleCounts)
            {
                if ((supported & count) == 0)
                {
                    continue;
                }
                const bool selected = count == samples;
                if (ImGui::Selectable(std::format("{}x", count).c_str(), selected))
                {
                    settings.msaa.samples = count;
                }
                if (selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::Checkbox("Every sample", &settings.msaa.everySample);
        const bool velocity = settings.gbufferView == GBufferView::Velocity;
        constexpr f64 kMebibyte = 1024.0 * 1024.0;
        // With the dynamic resolution the images are as large as they may ever be.
        const platform::Extent2D scene = settings.sceneExtent(device.backbufferSize());
        text("G-buffer {:.1f} MiB, {:.1f} with one sample",
             static_cast<f64>(gbufferBytes(scene, velocity, samples)) / kMebibyte,
             static_cast<f64>(gbufferBytes(scene, velocity, 1)) / kMebibyte);
    }

    // What the pass "GBuffer" leaves out because the camera does not see it.
    ImGui::Checkbox("Frustum culling", &settings.frustumCulling);
    ImGui::SameLine();
    ImGui::BeginDisabled(!settings.frustumCulling);
    ImGui::Checkbox("Freeze its view", &settings.freezeCulling);
    ImGui::EndDisabled();
    // The simpler versions of the meshes, and how far from the full ones they may be.
    ImGui::Checkbox("Levels of detail", &settings.levelsOfDetail);
    ImGui::BeginDisabled(!settings.levelsOfDetail);
    ImGui::SliderFloat("Largest error", &settings.maxDetailError, RenderSettings::kMinDetailError,
                       RenderSettings::kMaxDetailError, "%.2g pixels",
                       ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();

    // The uniform ambient light of the pass "Lighting", from none to a bright sky, and the factor of the
    // light the materials emit.
    ImGui::SliderFloat("Ambient", &settings.ambientLuminance, 0.0f, RenderSettings::kMaxAmbientLuminance,
                       "%.3g cd/m2", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    ImGui::Checkbox("Lightmaps", &settings.lightmaps);
    ImGui::SameLine();
    ImGui::BeginDisabled(!settings.lightmaps);
    ImGui::Checkbox("Light probes", &settings.lightProbes);
    ImGui::SameLine();
    ImGui::Checkbox("Reflection probes", &settings.reflectionProbes);
    ImGui::EndDisabled();
    ImGui::SliderFloat("Emissive", &settings.emissiveScale, 0.0f, RenderSettings::kMaxEmissiveScale, "x %.3g",
                       ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);

    // The ambient occlusion; its switch is in the table of the passes. The bounces also count for the
    // occlusion of the materials' maps, so they stay available without it.
    AmbientOcclusionSettings& occlusion = settings.ambientOcclusion;
    ImGui::SeparatorText("Ambient occlusion");
    ImGui::BeginDisabled(!settings.isPassEnabled(AmbientOcclusionPass::kName));
    if (ImGui::BeginCombo("Quality", toString(occlusion.quality).data()))
    {
        for (const AmbientOcclusionQuality quality : kAmbientOcclusionQualities)
        {
            const bool selected = quality == occlusion.quality;
            if (ImGui::Selectable(toString(quality).data(), selected))
            {
                occlusion.quality = quality;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SliderFloat("Radius", &occlusion.radius, AmbientOcclusionSettings::kMinRadius,
                       AmbientOcclusionSettings::kMaxRadius, "%.2f m",
                       ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Intensity", &occlusion.intensity, 0.0f, AmbientOcclusionSettings::kMaxIntensity,
                       "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::Checkbox("Half resolution", &occlusion.halfResolution);
    ImGui::EndDisabled();
    ImGui::Checkbox("Multiple bounces", &occlusion.multipleBounces);

    // The shadow of the spot light chosen to cast it; its switch is in the table of the passes.
    ShadowSettings& shadow = settings.shadow;
    ImGui::SeparatorText("Shadow");
    ImGui::BeginDisabled(!settings.isPassEnabled(ShadowPass::kName));
    const std::string side = std::format("{0} x {0}", shadow.side());
    if (ImGui::BeginCombo("Resolution##shadow", side.c_str()))
    {
        for (const u32 resolution : ShadowSettings::kResolutions)
        {
            const bool selected = resolution == shadow.side();
            if (ImGui::Selectable(std::format("{0} x {0}", resolution).c_str(), selected))
            {
                shadow.resolution = resolution;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::BeginCombo("Filter", toString(shadow.filter).data()))
    {
        for (const ShadowFilter filter : kShadowFilters)
        {
            const bool selected = filter == shadow.filter;
            if (ImGui::Selectable(toString(filter).data(), selected))
            {
                shadow.filter = filter;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SliderFloat("Depth bias", &shadow.depthBias, 0.0f, ShadowSettings::kMaxDepthBias, "%.0f",
                       ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Slope bias", &shadow.slopeBias, 0.0f, ShadowSettings::kMaxSlopeBias, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Normal offset", &shadow.normalOffset, 0.0f, ShadowSettings::kMaxNormalOffset,
                       "%.2f texels", ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
}

void DebugPanel::drawExposure(RenderSettings& settings, const std::optional<ExposureReading>& exposure)
{
    if (!ImGui::CollapsingHeader("Exposure", ImGuiTreeNodeFlags_DefaultOpen))
    {
        return;
    }
    ExposureSettings& values = settings.exposure;
    if (ImGui::BeginCombo("Mode", toString(values.mode).data()))
    {
        for (const ExposureMode mode : kExposureModes)
        {
            const bool selected = mode == values.mode;
            if (ImGui::Selectable(toString(mode).data(), selected))
            {
                values.mode = mode;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    // What the frame used, some frames ago for Automatic; nothing for a view of the G-buffer.
    if (!exposure)
    {
        ImGui::TextDisabled("EV100 -");
    }
    else if (exposure->pixelCount > 0)
    {
        text("EV100 {:.2f}, the image asks for {:.2f}", exposure->ev100, exposure->meteredEv100);
    }
    else
    {
        text("EV100 {:.2f}", exposure->ev100);
    }
    ImGui::SliderFloat("Compensation", &values.compensation, -ExposureSettings::kMaxCompensation,
                       ExposureSettings::kMaxCompensation, "%+.1f EV", ImGuiSliderFlags_AlwaysClamp);
    if (values.mode == ExposureMode::Manual)
    {
        ImGui::SliderFloat("EV100", &values.ev100, ExposureSettings::kMinEv100, ExposureSettings::kMaxEv100,
                           "%.1f", ImGuiSliderFlags_AlwaysClamp);
    }
    else if (values.mode == ExposureMode::Automatic)
    {
        ImGui::DragFloatRange2("EV100 limits", &values.minEv100, &values.maxEv100, 0.05f,
                               ExposureSettings::kMinEv100, ExposureSettings::kMaxEv100, "min %.1f",
                               "max %.1f", ImGuiSliderFlags_AlwaysClamp);
        // The percentiles as percents of the pixels.
        f32 low = values.lowPercentile * 100.0f;
        f32 high = values.highPercentile * 100.0f;
        if (ImGui::DragFloatRange2("Pixels counted", &low, &high, 0.2f, 0.0f, 100.0f, "from %.0f%%",
                                   "to %.0f%%", ImGuiSliderFlags_AlwaysClamp))
        {
            values.lowPercentile = low / 100.0f;
            values.highPercentile = high / 100.0f;
        }
        ImGui::SliderFloat("Speed to light", &values.speedToLight, 0.0f, ExposureSettings::kMaxSpeed,
                           "%.1f /s", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Speed to dark", &values.speedToDark, 0.0f, ExposureSettings::kMaxSpeed, "%.1f /s",
                           ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    }
    if (ImGui::BeginCombo("Tonemapper", toString(settings.tonemapper).data()))
    {
        for (const Tonemapper tonemapper : kTonemappers)
        {
            const bool selected = tonemapper == settings.tonemapper;
            if (ImGui::Selectable(toString(tonemapper).data(), selected))
            {
                settings.tonemapper = tonemapper;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::Checkbox("Dithering", &settings.dithering);
}

void DebugPanel::drawMemory()
{
    if (!ImGui::CollapsingHeader("Memory", ImGuiTreeNodeFlags_DefaultOpen))
    {
        return;
    }
    if (m_processMemory)
    {
        text("System memory: {:.1f} MiB", mebibytes(*m_processMemory));
        u64 declared = 0;
        for (const SystemMemoryPart& part : m_systemMemory)
        {
            text("  {:.2f} MiB of {}", mebibytes(part.bytes), part.name);
            declared += part.bytes;
        }
        // The parts can be more than the total: what they reserve and never write is not in RAM.
        if (!m_systemMemory.empty() && declared < *m_processMemory)
        {
            text("  {:.1f} MiB of libraries, driver and the rest", mebibytes(*m_processMemory - declared));
        }
    }
    const rhi::MemoryStats& memory = m_memory;
    text("Video memory: {:.1f} MiB used, {:.1f} MiB reserved", mebibytes(memory.videoMemoryUsed),
         mebibytes(memory.videoMemoryReserved));
    for (usize i = 0; i < memory.videoMemoryByCategory.size(); ++i)
    {
        text("  {:.1f} MiB of {}", mebibytes(memory.videoMemoryByCategory[i]),
             rhi::toString(rhi::kMemoryCategories[i]));
    }
    text("Budget: {:.0f} MiB{}", mebibytes(memory.videoMemoryBudget),
         memory.budgetSimulated ? " (simulated with KAY_VRAM_BUDGET_MB)" : "");
    text("{} buffers, {} textures, {} objects waiting for the GPU", memory.liveBuffers, memory.liveTextures,
         memory.pendingDestructions);
}

void DebugPanel::drawGpu(const rhi::Device& device)
{
    if (!ImGui::CollapsingHeader("GPU"))
    {
        return;
    }
    const rhi::GpuInfo& gpu = device.gpuInfo();
    text("{} ({})", gpu.name, rhi::toString(gpu.type));
    text("Driver: {}", gpu.driver);
    text("Vulkan {}.{}.{}, {:.0f} MiB of video memory", gpu.apiVersionMajor, gpu.apiVersionMinor,
         gpu.apiVersionPatch, mebibytes(gpu.deviceLocalMemory));
    text("Validation: {}", device.isValidationEnabled() ? "on" : "off");
}

} // namespace kay::render

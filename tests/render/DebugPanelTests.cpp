// SPDX-License-Identifier: MIT
// The debug panel (kay::render::DebugPanel), drawn without a window into a texture read back afterwards. They
// need a Vulkan 1.3 driver; a software one (Mesa's llvmpipe) is enough. The shader is the engine's
// shaders/imgui.slang. The averages it shows are tested on their own in TimingAveragesTests.cpp, the last
// frames in FrameHistoryTests.cpp.
#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "kay/core/Config.h"
#include "kay/core/File.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/platform/Input.h"
#include "kay/render/DebugPanel.h"
#include "kay/render/FrameHistory.h"
#include "kay/render/ImGuiRenderer.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "rhi/PresentFixture.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::u8;
using kay::usize;
using kay::platform::Input;
using kay::render::DebugPanel;
using kay::render::ExposureMode;
using kay::render::ExposureReading;
using kay::render::FrameFigures;
using kay::render::FrameHistory;
using kay::render::FrameTime;
using kay::render::GraphTexture;
using kay::render::ImGuiFrameDesc;
using kay::render::ImGuiRenderer;
using kay::render::ImGuiRendererDesc;
using kay::render::RenderGraph;
using kay::render::RenderSettings;
using kay::render::TexturePool;
using kay::render::TransientTextureDesc;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::LoadOp;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;

constexpr u32 kSize = 128;

[[nodiscard]] std::optional<Device> createTestDevice()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

// ImGui without a renderer, with the panel open: nothing displays its frames, and its controls are pressed by
// their ID, as the mouse would.
class PanelFixture
{
public:
    explicit PanelFixture(const Device& device) : m_device(device)
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        // Tall enough for the whole panel: ImGui ignores the controls scrolled out of view.
        io.DisplaySize = ImVec2(1280.0f, 2160.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
        frame();
        frame();
    }
    ~PanelFixture() { ImGui::DestroyContext(); }
    PanelFixture(const PanelFixture&) = delete;
    PanelFixture& operator=(const PanelFixture&) = delete;

    // Presses a box of the panel.
    void press(const char* control)
    {
        ImGui::ActivateItemByID(window()->GetID(control));
        frame();
        frame();
    }

    // Opens a list of the panel and picks one of its lines, as the mouse would.
    void choose(const char* combo, const char* line)
    {
        ImGui::ActivateItemByID(window()->GetID(combo));
        frame();
        // The list is a popup window of its own, named after its depth.
        ImGuiWindow* const popup = ImGui::FindWindowByName("##Combo_00");
        REQUIRE(popup != nullptr);
        REQUIRE(popup->Active);
        ImGui::ActivateItemByID(popup->GetID(line));
        frame();
        frame();
    }

    RenderSettings settings;

private:
    [[nodiscard]] static ImGuiWindow* window()
    {
        ImGuiWindow* const panel = ImGui::FindWindowByName(DebugPanel::kWindowName);
        REQUIRE(panel != nullptr);
        return panel;
    }

    void frame()
    {
        ImGui::NewFrame();
        m_panel.draw(m_device, settings);
        ImGui::EndFrame();
    }

    const Device& m_device;
    DebugPanel m_panel;
};

// The text that `panel` writes in a frame, through ImGui's log. For a PanelFixture's ImGui.
[[nodiscard]] std::string panelText(const Device& device, DebugPanel& panel, RenderSettings& settings)
{
    ImGui::NewFrame();
    ImGui::LogToBuffer();
    panel.draw(device, settings);
    std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::EndFrame();
    return text;
}

} // namespace

TEST_CASE("render::DebugPanel: the panel draws its window and leaves the settings alone without input")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "imgui.spv");
    REQUIRE(shader.has_value());
    ImGuiRendererDesc imguiDesc;
    imguiDesc.shader = *shader;
    imguiDesc.targetFormat = Format::Rgba8Srgb;
    std::optional<ImGuiRenderer> imgui = ImGuiRenderer::create(*device, imguiDesc);
    REQUIRE(imgui.has_value());
    TextureDesc targetDesc;
    targetDesc.width = kSize;
    targetDesc.height = kSize;
    targetDesc.format = Format::Rgba8Srgb;
    targetDesc.usage = TextureUsage::ColorAttachment | TextureUsage::CopySource;
    targetDesc.debugName = "test: panel target";
    const TextureHandle target = device->createTexture(targetDesc);
    REQUIRE(target.isValid());
    TexturePool pool(*device);
    RenderGraph graph;

    // A window background whose 8-bit sRGB values are exact.
    ImGui::GetStyle().Colors[ImGuiCol_WindowBg] = ImVec4(0.8f, 0.2f, 0.4f, 1.0f);
    RenderSettings settings;
    settings.vsync = false;
    settings.anisotropy = 4;
    settings.resolutionScale = 0.5f;
    settings.frameRateLimit = kay::render::FrameRateLimit::Custom;
    settings.customFrameRate = 72;
    settings.exposure.minEv100 = -1.5f;
    settings.exposure.maxEv100 = 12.5f;
    settings.exposure.lowPercentile = 0.35f;
    settings.exposure.highPercentile = 0.85f;
    settings.tonemapper = kay::render::Tonemapper::Aces;
    settings.freezeCulling = true;
    settings.declarePass("Cube");
    DebugPanel panel;
    Input input;
    std::optional<std::vector<std::byte>> pixels;
    // An auto-resizing window shows from its second frame, once ImGui knows its size. One frame for each mode
    // of the exposure, each with its own controls; with and without an exposure in use.
    for (u32 frame = 0; frame < 3; ++frame)
    {
        CAPTURE(frame);
        settings.exposure.mode = kay::render::kExposureModes[frame];
        const std::optional<ExposureReading> exposure =
            frame == 0   ? std::optional(ExposureReading{5.5f, 6.0f, 100})
            : frame == 1 ? std::optional(ExposureReading{5.9f, 5.9f, 0})
                         : std::nullopt;
        imgui->beginFrame(input, ImGuiFrameDesc{{kSize, kSize}, {kSize, kSize}, 1.0f / 60.0f, true});
        panel.draw(*device, settings, exposure);
        // A program's own lines go into the panel's window.
        if (ImGui::Begin(DebugPanel::kWindowName))
        {
            ImGui::TextUnformatted("A line of the program");
        }
        ImGui::End();

        graph.clear();
        const GraphTexture output = graph.importTexture(target, TextureState::ColorAttachment, "Target");
        graph.addPass("Clear").colorAttachment(output, LoadOp::Clear, {0.0f, 0.0f, 0.0f, 1.0f});
        imgui->addPass(graph, output);
        bool executed = false;
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(target, TextureState::ColorAttachment);
                executed = graph.execute(pool, commands);
            }));
        REQUIRE(executed);
        // The first second has not passed: no figures yet.
        CHECK_FALSE(panel.update(*device, &graph));
        pixels = device->readTexture(target, 0);
        REQUIRE(pixels.has_value());
    }

    // The window starts 12 pixels from the top-left corner. Left of its text, below its title bar, there is
    // only its background.
    const usize offset = (usize{40} * kSize + 14) * 4;
    CHECK(std::to_integer<u8>((*pixels)[offset]) == 204);
    CHECK(std::to_integer<u8>((*pixels)[offset + 1]) == 51);
    CHECK(std::to_integer<u8>((*pixels)[offset + 2]) == 102);

    CHECK_FALSE(settings.vsync);
    CHECK(settings.anisotropy == 4u);
    CHECK(settings.resolutionScale == 0.5f);
    CHECK((settings.frameRateLimit == kay::render::FrameRateLimit::Custom));
    CHECK(settings.customFrameRate == 72u);
    CHECK((settings.exposure.mode == ExposureMode::Manual));
    CHECK(settings.exposure.minEv100 == -1.5f);
    CHECK(settings.exposure.maxEv100 == 12.5f);
    CHECK(settings.exposure.lowPercentile == 0.35f);
    CHECK(settings.exposure.highPercentile == 0.85f);
    CHECK(settings.exposure.compensation == 0.0f);
    CHECK((settings.tonemapper == kay::render::Tonemapper::Aces));
    CHECK(settings.dithering);
    CHECK(settings.frustumCulling);
    CHECK(settings.freezeCulling);
    CHECK(settings.emissiveScale == 1.0f);
    CHECK(settings.isPassEnabled("Cube"));
    CHECK(panel.figures().timedFrames == 0u);
    checkNoMessages(*device);
}

TEST_CASE("render::DebugPanel: its boxes and lists change the settings they name, and only those")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    PanelFixture panel(*device);
    RenderSettings& settings = panel.settings;
    REQUIRE(settings.frustumCulling);
    REQUIRE_FALSE(settings.freezeCulling);
    REQUIRE((settings.antiAliasing == kay::render::AntiAliasing::Taa));

    SUBCASE("the frustum culling, and its frozen view")
    {
        panel.press("Freeze its view");
        CHECK(settings.freezeCulling);
        CHECK(settings.frustumCulling);
        panel.press("Frustum culling");
        CHECK_FALSE(settings.frustumCulling);
        // Without culling there is no view to freeze: the box is off, and keeps what it had.
        panel.press("Freeze its view");
        CHECK(settings.freezeCulling);
        panel.press("Frustum culling");
        CHECK(settings.frustumCulling);
        panel.press("Freeze its view");
        CHECK_FALSE(settings.freezeCulling);
    }
    SUBCASE("the levels of detail")
    {
        REQUIRE(settings.levelsOfDetail);
        panel.press("Levels of detail");
        CHECK_FALSE(settings.levelsOfDetail);
        panel.press("Levels of detail");
        CHECK(settings.levelsOfDetail);
        CHECK(settings.maxDetailError == 1.0f);
    }
    SUBCASE("the antialiasing")
    {
        panel.choose("Antialiasing", "None");
        CHECK((settings.antiAliasing == kay::render::AntiAliasing::None));
        panel.choose("Antialiasing", "FXAA");
        CHECK((settings.antiAliasing == kay::render::AntiAliasing::Fxaa));
        panel.choose("Quality##fxaa", "Low");
        CHECK((settings.fxaa.quality == kay::render::FxaaQuality::Low));
        panel.choose("Antialiasing", "SMAA");
        CHECK((settings.antiAliasing == kay::render::AntiAliasing::Smaa));
        panel.choose("Quality##smaa", "Ultra");
        CHECK((settings.smaa.quality == kay::render::SmaaQuality::Ultra));
        panel.choose("Antialiasing", "TAA");
        CHECK((settings.antiAliasing == kay::render::AntiAliasing::Taa));
    }
    SUBCASE("the resolution and the filter of the shadow")
    {
        REQUIRE(settings.shadow.side() == 2048u);
        REQUIRE((settings.shadow.filter == kay::render::ShadowFilter::Pcf3x3));
        panel.choose("Resolution##shadow", "1024 x 1024");
        CHECK(settings.shadow.side() == 1024u);
        panel.choose("Filter", "Single");
        CHECK((settings.shadow.filter == kay::render::ShadowFilter::Single));
        panel.choose("Resolution##shadow", "512 x 512");
        CHECK(settings.shadow.side() == 512u);
        panel.choose("Filter", "PCF 3x3");
        CHECK((settings.shadow.filter == kay::render::ShadowFilter::Pcf3x3));
        // The other settings stay as they were.
        CHECK(settings.frustumCulling);
        CHECK((settings.antiAliasing == kay::render::AntiAliasing::Taa));
    }
    checkNoMessages(*device);
}

TEST_CASE("render::DebugPanel: update averages the CPU times of the graph's passes once a second")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    TexturePool pool(*device);
    RenderGraph graph;
    DebugPanel panel;

    // A graph with one pass, executed without a window: a headless device finishes no frames, so only the
    // CPU times of the pass and the count of drawn frames reach the panel.
    const auto execute = [&]
    {
        graph.clear();
        const GraphTexture texture =
            graph.createTexture(TransientTextureDesc{16, 16, Format::Rgba8Unorm, {}, "Texture", 1});
        graph.addPass("Pass").colorAttachment(texture, LoadOp::Clear);
        bool executed = false;
        REQUIRE(device->submitImmediate([&](CommandList& commands)
                                        { executed = graph.execute(pool, commands); }));
        REQUIRE(executed);
    };

    execute();
    // The first interval starts with the first update.
    CHECK_FALSE(panel.update(*device, &graph));
    kay::Stopwatch clock;
    bool updated = false;
    while (!updated && clock.elapsedSeconds() < 5.0)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        execute();
        updated = panel.update(*device, &graph);
    }
    REQUIRE(updated);
    const FrameFigures& figures = panel.figures();
    CHECK(figures.framesPerSecond > 0.0);
    CHECK(figures.timedFrames == 0u);
    REQUIRE(figures.passes.size() == 1);
    CHECK(figures.passes[0].name == "Pass");
    CHECK(figures.passes[0].hasCpuTime);
    CHECK(figures.passes[0].cpuMilliseconds > 0.0);
    CHECK_FALSE(figures.passes[0].hasGpuTime);
    // A new interval has begun.
    CHECK_FALSE(panel.update(*device, nullptr));
    checkNoMessages(*device);
}

TEST_CASE("render::DebugPanel: update keeps the times of the frames the device has finished")
{
    kay::tests::PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    Device& device = *fixture.device;
    DebugPanel panel;
    constexpr u32 kFrames = 6;
    for (u32 frame = 0; frame < kFrames; ++frame)
    {
        REQUIRE(fixture.renderFrame(0.5f));
        // Twice, as after a skipped frame: the same frame does not count again.
        static_cast<void>(panel.update(device, nullptr));
        static_cast<void>(panel.update(device, nullptr));
    }
    const FrameHistory& history = panel.history();
    REQUIRE(device.frameTimings().frameNumber > 1);
    REQUIRE(history.frameCount() == device.frameTimings().frameNumber);
    CHECK_FALSE(history.milliseconds(FrameTime::Interval, 0).has_value());
    CHECK(history.milliseconds(FrameTime::Gpu, 0).has_value() == device.gpuTimersSupported());
    device.waitIdle();
    checkNoMessages(device);
}

TEST_CASE("render::DebugPanel: the memory of the process, and the parts of it that the program declares")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    PanelFixture fixture(*device);
    DebugPanel panel;
    CHECK_FALSE(panel.update(*device, nullptr)); // the first one reads the memory

    std::string text = panelText(*device, panel, fixture.settings);
    CAPTURE(text);
    CHECK(text.find("Video memory: ") != std::string::npos);
#if KAY_PLATFORM_LINUX
    CHECK(text.find("System memory: ") != std::string::npos);
    CHECK(text.find("the rest") == std::string::npos); // of nothing

    constexpr kay::u64 kMebibyte = 1024 * 1024;
    const std::array parts = {kay::render::SystemMemoryPart{"scene", 3 * kMebibyte / 2},
                              kay::render::SystemMemoryPart{"render", 2 * kMebibyte}};
    panel.setSystemMemory(parts);
    text = panelText(*device, panel, fixture.settings);
    CHECK(text.find("1.50 MiB of scene") != std::string::npos);
    CHECK(text.find("2.00 MiB of render") != std::string::npos);
    CHECK(text.find("MiB of libraries, driver and the rest") != std::string::npos);

    // More than there is in RAM, reserved and never written: there is no rest to show.
    const std::array tooMuch = {kay::render::SystemMemoryPart{"scene", kay::u64{1} << 50}};
    panel.setSystemMemory(tooMuch);
    text = panelText(*device, panel, fixture.settings);
    CHECK(text.find("MiB of render") == std::string::npos);
    CHECK(text.find("the rest") == std::string::npos);
#endif
    checkNoMessages(*device);
}

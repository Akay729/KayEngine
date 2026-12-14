// SPDX-License-Identifier: MIT
// Dear ImGui drawn by kay::render::ImGuiRenderer: without a window into a texture read back afterwards
// (Device::submitImmediate), and in frames with the window of PresentFixture.h. The input tests feed
// platform::Input directly, as Platform::pumpEvents would. They need a Vulkan 1.3 driver; a software one
// (Mesa's llvmpipe) is enough. The shader is the engine's shaders/imgui.slang.
#include <array>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>

#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/platform/Input.h"
#include "kay/render/ImGuiRenderer.h"
#include "kay/render/RenderGraph.h"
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
using kay::platform::Key;
using kay::platform::MouseButton;
using kay::render::GraphTexture;
using kay::render::ImGuiFrameDesc;
using kay::render::ImGuiRenderer;
using kay::render::ImGuiRendererDesc;
using kay::render::RenderGraph;
using kay::render::TexturePool;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::LoadOp;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;
using kay::tests::PresentFixture;

constexpr u32 kSize = 128;
constexpr f32 kFrameSeconds = 1.0f / 60.0f;

struct Rgba8
{
    u8 r = 0;
    u8 g = 0;
    u8 b = 0;
    u8 a = 0;
};

// Equal within one step per channel: the sRGB conversions of the GPU may round differently from ImGui's.
[[nodiscard]] bool near(Rgba8 actual, Rgba8 expected)
{
    const auto close = [](u8 a, u8 b)
    {
        return std::abs(int{a} - int{b}) <= 1;
    };
    return close(actual.r, expected.r) && close(actual.g, expected.g) && close(actual.b, expected.b) &&
           close(actual.a, expected.a);
}

[[nodiscard]] Rgba8 pixelAt(const std::vector<std::byte>& pixels, u32 x, u32 y)
{
    const usize offset = (usize{y} * kSize + x) * 4;
    return {std::to_integer<u8>(pixels[offset]), std::to_integer<u8>(pixels[offset + 1]),
            std::to_integer<u8>(pixels[offset + 2]), std::to_integer<u8>(pixels[offset + 3])};
}

// Counts the pixels of a kSize x kSize readback that are not near what `expected(x, y)` says, and remembers
// the first one.
template <typename Expected>
[[nodiscard]] u32 countWrongPixels(const std::vector<std::byte>& pixels, Expected expected,
                                   std::string& first)
{
    u32 wrong = 0;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            if (!near(pixelAt(pixels, x, y), expected(x, y)))
            {
                if (wrong == 0)
                {
                    const Rgba8 actual = pixelAt(pixels, x, y);
                    first = std::to_string(x) + "," + std::to_string(y) + " is (" + std::to_string(actual.r) +
                            ", " + std::to_string(actual.g) + ", " + std::to_string(actual.b) + ", " +
                            std::to_string(actual.a) + ")";
                }
                ++wrong;
            }
        }
    }
    return wrong;
}

[[nodiscard]] bool inside(u32 x, u32 y, u32 left, u32 top, u32 right, u32 bottom)
{
    return x >= left && x < right && y >= top && y < bottom;
}

[[nodiscard]] std::optional<Device> createTestDevice()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

[[nodiscard]] std::vector<std::byte> readImGuiShader()
{
    std::optional<std::vector<std::byte>> bytes =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "imgui.spv");
    return bytes.value_or(std::vector<std::byte>{});
}

// The desc of a renderer that draws into targets of `format`, without a settings file.
[[nodiscard]] ImGuiRendererDesc rendererDesc(std::span<const std::byte> shader, Format format,
                                             const std::filesystem::path& shaderPath = {})
{
    ImGuiRendererDesc desc;
    desc.shader = shader;
    desc.shaderPath = shaderPath;
    desc.targetFormat = format;
    return desc;
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

// A frame of the kSize x kSize display, with the mouse where `input` says.
[[nodiscard]] ImGuiFrameDesc frameDesc(bool mouseAvailable = true)
{
    return ImGuiFrameDesc{{kSize, kSize}, {kSize, kSize}, kFrameSeconds, mouseAvailable};
}

// An ImGui window at a fixed place, with nothing around its contents: no title bar, border, padding or
// rounding, so its pixels are exactly its rectangle.
void beginPlainWindow(const char* name, ImVec2 position, ImVec2 size, ImGuiWindowFlags extraFlags = 0)
{
    ImGui::SetNextWindowPos(position);
    ImGui::SetNextWindowSize(size);
    ImGui::Begin(name, nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | extraFlags);
}

void usePlainStyle()
{
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowBorderSize = 0.0f;
    style.WindowRounding = 0.0f;
    style.WindowPadding = ImVec2(0.0f, 0.0f);
    style.ImageBorderSize = 0.0f;
}

// Draws the ImGui frame begun by the caller over a target cleared to black, and reads it back.
struct OffscreenTarget
{
    explicit OffscreenTarget(Device& targetDevice) : device(targetDevice), pool(targetDevice)
    {
        TextureDesc desc;
        desc.width = kSize;
        desc.height = kSize;
        desc.format = Format::Rgba8Srgb;
        desc.usage = TextureUsage::ColorAttachment | TextureUsage::CopySource;
        desc.debugName = "test: ImGui target";
        texture = targetDevice.createTexture(desc);
    }

    [[nodiscard]] std::optional<std::vector<std::byte>> draw(ImGuiRenderer& imgui)
    {
        graph.clear();
        const GraphTexture target = graph.importTexture(texture, TextureState::ColorAttachment, "Target");
        graph.addPass("Clear").colorAttachment(target, LoadOp::Clear, {0.0f, 0.0f, 0.0f, 1.0f});
        // Outside submitImmediate: addPass may upload ImGui's textures, which submitImmediate does not allow.
        imgui.addPass(graph, target);
        bool executed = false;
        const bool submitted = device.submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(texture, TextureState::ColorAttachment);
                executed = graph.execute(pool, commands);
            });
        if (!submitted || !executed)
        {
            return std::nullopt;
        }
        return device.readTexture(texture, 0);
    }

    Device& device;
    TexturePool pool;
    RenderGraph graph;
    TextureHandle texture;
};

// Starts a frame of `input` the way Platform::pumpEvents does: the edges of the previous frame go first.
void nextInputFrame(Input& input)
{
    input.beginFrame();
}

} // namespace

TEST_CASE("render::ImGuiRenderer: a window covers its rectangle with its background color")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readImGuiShader();
    REQUIRE_FALSE(shader.empty());
    std::optional<ImGuiRenderer> imgui =
        ImGuiRenderer::create(*device, rendererDesc(shader, Format::Rgba8Srgb));
    REQUIRE(imgui.has_value());
    OffscreenTarget target(*device);
    REQUIRE(target.texture.isValid());

    usePlainStyle();
    // An sRGB color whose 8-bit values are exact; the window is drawn with the white pixel of the font atlas,
    // so the atlas must have reached the GPU.
    ImGui::GetStyle().Colors[ImGuiCol_WindowBg] = ImVec4(0.8f, 0.2f, 0.4f, 1.0f);
    const Rgba8 windowPixel{204, 51, 102, 255};
    const Rgba8 blackPixel{0, 0, 0, 255};

    Input input;
    imgui->beginFrame(input, frameDesc());
    beginPlainWindow("Window", ImVec2(16.0f, 16.0f), ImVec2(64.0f, 48.0f));
    ImGui::End();
    const std::optional<std::vector<std::byte>> pixels = target.draw(*imgui);
    REQUIRE(pixels.has_value());

    std::string firstWrong;
    const u32 wrong = countWrongPixels(
        *pixels, [&](u32 x, u32 y) { return inside(x, y, 16, 16, 80, 64) ? windowPixel : blackPixel; },
        firstWrong);
    CAPTURE(firstWrong);
    CHECK(wrong == 0u);
    checkNoMessages(*device);
}

TEST_CASE("render::ImGuiRenderer: with the shader's path, Device::reloadShaders checks ImGui's pipeline")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readImGuiShader();
    REQUIRE_FALSE(shader.empty());
    {
        std::optional<ImGuiRenderer> imgui =
            ImGuiRenderer::create(*device, rendererDesc(shader, Format::Rgba8Srgb));
        REQUIRE(imgui.has_value());
        CHECK(device->reloadShaders().checked == 0u); // without a path the pipeline is never reloaded
    }

    std::optional<ImGuiRenderer> imgui =
        ImGuiRenderer::create(*device, rendererDesc(shader, Format::Rgba8Srgb,
                                                    std::filesystem::path(KAY_SHADER_DIR) / "imgui.spv"));
    REQUIRE(imgui.has_value());
    const kay::rhi::ShaderReloadResult result = device->reloadShaders();
    CHECK(result.checked == 1u);
    CHECK(result.reloaded == 0u); // the file is the one the pipeline came from
    CHECK(result.failed == 0u);
    checkNoMessages(*device);
}

TEST_CASE("render::ImGuiRenderer: ImGui::Image draws a texture of the device")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readImGuiShader();
    REQUIRE_FALSE(shader.empty());
    std::optional<ImGuiRenderer> imgui =
        ImGuiRenderer::create(*device, rendererDesc(shader, Format::Rgba8Srgb));
    REQUIRE(imgui.has_value());
    OffscreenTarget target(*device);
    REQUIRE(target.texture.isValid());

    // A texture of one color, sRGB like ImGui's: the color comes back unchanged.
    TextureDesc desc;
    desc.width = 2;
    desc.height = 2;
    desc.format = Format::Rgba8Srgb;
    desc.usage = TextureUsage::Sampled;
    desc.debugName = "test: image";
    const TextureHandle image = device->createTexture(desc);
    REQUIRE(image.isValid());
    const Rgba8 imagePixel{10, 200, 30, 255};
    std::array<u8, 16> texels{};
    for (usize i = 0; i < texels.size(); i += 4)
    {
        texels[i] = imagePixel.r;
        texels[i + 1] = imagePixel.g;
        texels[i + 2] = imagePixel.b;
        texels[i + 3] = imagePixel.a;
    }
    REQUIRE(device->uploadTexture(image, 0, std::as_bytes(std::span(texels))));
    device->flushUploads();

    usePlainStyle();
    Input input;
    imgui->beginFrame(input, frameDesc());
    beginPlainWindow("Image", ImVec2(8.0f, 8.0f), ImVec2(64.0f, 64.0f), ImGuiWindowFlags_NoBackground);
    ImGui::Image(ImTextureRef(kay::render::imguiTextureId(image)), ImVec2(32.0f, 32.0f));
    ImGui::End();
    const std::optional<std::vector<std::byte>> pixels = target.draw(*imgui);
    REQUIRE(pixels.has_value());

    std::string firstWrong;
    const u32 wrong = countWrongPixels(
        *pixels, [&](u32 x, u32 y) { return inside(x, y, 8, 8, 40, 40) ? imagePixel : Rgba8{0, 0, 0, 255}; },
        firstWrong);
    CAPTURE(firstWrong);
    CHECK(wrong == 0u);
    checkNoMessages(*device);
}

TEST_CASE("render::ImGuiRenderer: a list with more than 65536 vertices, in a buffer that grows")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readImGuiShader();
    REQUIRE_FALSE(shader.empty());
    std::optional<ImGuiRenderer> imgui =
        ImGuiRenderer::create(*device, rendererDesc(shader, Format::Rgba8Srgb));
    REQUIRE(imgui.has_value());
    OffscreenTarget target(*device);
    REQUIRE(target.texture.isValid());

    // Each rectangle has 4 vertices: past 65536 vertices ImGui starts a new command with a vertex offset,
    // since the indices have 16 bits. The last rectangle, the only green one, lies beyond that offset. The
    // vertices take 1.4 MB, more than the buffer has at first.
    constexpr u32 kRectangles = 17'000;
    Input input;
    for (u32 frame = 0; frame < 3; ++frame)
    {
        imgui->beginFrame(input, frameDesc());
        ImDrawList& list = *ImGui::GetBackgroundDrawList();
        for (u32 i = 0; i + 1 < kRectangles; ++i)
        {
            list.AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(8.0f, 8.0f), IM_COL32(255, 0, 0, 255));
        }
        list.AddRectFilled(ImVec2(100.0f, 100.0f), ImVec2(108.0f, 108.0f), IM_COL32(0, 255, 0, 255));
        // Every frame in flight gets its own buffer: three frames use both and reuse the first.
        const std::optional<std::vector<std::byte>> pixels = target.draw(*imgui);
        REQUIRE(pixels.has_value());
        CHECK(near(pixelAt(*pixels, 4, 4), Rgba8{255, 0, 0, 255}));
        CHECK(near(pixelAt(*pixels, 104, 104), Rgba8{0, 255, 0, 255}));
        CHECK(near(pixelAt(*pixels, 50, 50), Rgba8{0, 0, 0, 255}));
    }
    checkNoMessages(*device);
}

TEST_CASE("render::ImGuiRenderer: mouse and keyboard reach ImGui's widgets")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readImGuiShader();
    REQUIRE_FALSE(shader.empty());
    std::optional<ImGuiRenderer> imgui =
        ImGuiRenderer::create(*device, rendererDesc(shader, Format::Rgba8Srgb));
    REQUIRE(imgui.has_value());

    // A window over the left half of the display, with a button at (8, 8)-(48, 28) and a text field below it.
    // The frames are not drawn: beginFrame ends the previous one.
    Input input;
    std::array<char, 32> text{};
    u32 clicks = 0;
    bool focusText = false;
    const auto runFrame = [&](bool mouseAvailable = true)
    {
        imgui->beginFrame(input, frameDesc(mouseAvailable));
        beginPlainWindow("Widgets", ImVec2(0.0f, 0.0f), ImVec2(64.0f, kSize));
        ImGui::SetCursorPos(ImVec2(8.0f, 8.0f));
        if (ImGui::Button("Press", ImVec2(40.0f, 20.0f)))
        {
            ++clicks;
        }
        if (focusText)
        {
            ImGui::SetKeyboardFocusHere();
            focusText = false;
        }
        ImGui::InputText("##text", text.data(), text.size());
        ImGui::End();
        nextInputFrame(input);
    };
    const auto runFrames = [&](u32 count, bool mouseAvailable = true)
    {
        for (u32 frame = 0; frame < count; ++frame)
        {
            runFrame(mouseAvailable);
        }
    };
    // A new window takes input like the others from its third frame: ImGui decides who gets the mouse at the
    // start of a frame, from the windows of the previous one, and in the frame after a window appears it
    // moves keyboard navigation to the window's first item, which turns a click on that item into a keyboard
    // activation that the release does not complete.
    constexpr u32 kSettleFrames = 2;
    // ImGui takes a press and a release of the same frame in two frames; the third shows the result.
    constexpr u32 kTapFrames = 3;

    SUBCASE("a press and a release in the same frame click the button once")
    {
        input.onMouseMove(20.0f, 15.0f, 0.0f, 0.0f);
        runFrames(kSettleFrames);
        CHECK(imgui->wantsMouse()); // over the window
        input.onMouseButton(MouseButton::Left, true);
        input.onMouseButton(MouseButton::Left, false);
        runFrames(kTapFrames);
        CHECK(clicks == 1u);

        // Outside every window the mouse is the program's.
        input.onMouseMove(100.0f, 100.0f, 80.0f, 85.0f);
        runFrame();
        CHECK_FALSE(imgui->wantsMouse());
    }

    SUBCASE("while the mouse is not available ImGui sees no cursor and no button")
    {
        input.onMouseMove(20.0f, 15.0f, 0.0f, 0.0f);
        runFrames(kSettleFrames, false);
        CHECK_FALSE(imgui->wantsMouse());
        input.onMouseButton(MouseButton::Left, true);
        input.onMouseButton(MouseButton::Left, false);
        runFrames(kTapFrames, false);
        CHECK(clicks == 0u);
        CHECK_FALSE(imgui->wantsMouse());
    }

    SUBCASE("a button held while the mouse comes or goes does not click")
    {
        input.onMouseMove(20.0f, 15.0f, 0.0f, 0.0f);
        runFrames(kSettleFrames);

        // Pressed on the button, released after the mouse went away: ImGui sees the release without a cursor.
        input.onMouseButton(MouseButton::Left, true);
        runFrame();
        runFrames(2, false);
        input.onMouseButton(MouseButton::Left, false);
        runFrames(kTapFrames);
        CHECK(clicks == 0u);

        // Pressed while the mouse was away, released after it came back: ImGui sees neither.
        input.onMouseButton(MouseButton::Left, true);
        runFrames(2, false);
        runFrames(2);
        input.onMouseButton(MouseButton::Left, false);
        runFrames(kTapFrames);
        CHECK(clicks == 0u);

        // The next press is ImGui's again.
        input.onMouseButton(MouseButton::Left, true);
        input.onMouseButton(MouseButton::Left, false);
        runFrames(kTapFrames);
        CHECK(clicks == 1u);
    }

    SUBCASE("typed text reaches the focused text field, and Backspace deletes")
    {
        runFrames(kSettleFrames);
        CHECK_FALSE(imgui->wantsKeyboard());
        // ImGui moves the focus and activates the field over the next frames, and says so at the start of
        // the one after.
        focusText = true;
        for (u32 frame = 0; frame < 8 && !imgui->wantsTextInput(); ++frame)
        {
            runFrame();
        }
        CHECK(imgui->wantsKeyboard());
        CHECK(imgui->wantsTextInput());

        input.onText("abc");
        runFrame();
        CHECK(std::string(text.data()) == "abc");
        input.onKey(Key::Backspace, true);
        input.onKey(Key::Backspace, false);
        runFrames(kTapFrames);
        CHECK(std::string(text.data()) == "ab");

        // Escape leaves the field: the keyboard is the program's again.
        input.onKey(Key::Escape, true);
        input.onKey(Key::Escape, false);
        runFrames(kTapFrames);
        CHECK_FALSE(imgui->wantsKeyboard());
        CHECK_FALSE(imgui->wantsTextInput());
    }

    checkNoMessages(*device);
}

TEST_CASE("render::ImGuiRenderer: in frames, the demo window draws in a pass with its GPU timer")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(false));
    Device& device = *fixture.device;
    const std::vector<std::byte> shader = readImGuiShader();
    REQUIRE_FALSE(shader.empty());
    std::optional<ImGuiRenderer> imgui =
        ImGuiRenderer::create(device, rendererDesc(shader, device.backbufferFormat()));
    REQUIRE(imgui.has_value());
    TexturePool pool(device);
    RenderGraph graph;

    // Text at new sizes makes ImGui add glyphs to the atlas of the fonts, which the renderer then updates.
    // The times of a frame arrive a few frames later: render until a frame with the ImGui pass is timed.
    bool timed = false;
    u32 drawn = 0;
    for (u32 attempt = 0; attempt < 200 && (!timed || drawn < 10); ++attempt)
    {
        if (!fixture.beginFrame())
        {
            continue;
        }
        const kay::platform::Extent2D size = fixture.window->size();
        imgui->beginFrame(fixture.input, {size, fixture.window->pixelSize(), kFrameSeconds, true});
        ImGui::ShowDemoWindow();
        ImGui::Begin("Sizes");
        ImGui::PushFont(nullptr, 13.0f + static_cast<f32>(drawn % 8) * 4.0f);
        ImGui::Text("Frame %u", drawn);
        ImGui::PopFont();
        ImGui::End();

        graph.clear();
        const GraphTexture backbuffer =
            graph.importTexture(device.backbuffer(), TextureState::ColorAttachment, "Backbuffer");
        graph.addPass("Clear").colorAttachment(backbuffer, LoadOp::Clear, {0.1f, 0.2f, 0.3f, 1.0f});
        imgui->addPass(graph, backbuffer);
        CommandList commands = device.commandList();
        const bool executed = graph.execute(pool, commands);
        device.endFrame();
        REQUIRE(executed);
        ++drawn;

        const kay::rhi::FrameTimings& timings = device.frameTimings();
        if (timings.gpuTimesAvailable && timings.frameNumber > 0)
        {
            REQUIRE(timings.timers.size() == 2);
            CHECK(timings.timers[0].name == "Clear");
            CHECK(timings.timers[1].name == "ImGui");
            timed = true;
        }
    }
    CHECK(drawn >= 10u);
    CHECK(timed == device.gpuTimersSupported());
    device.waitIdle();
    checkNoMessages(device);
}

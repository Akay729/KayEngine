// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>

#include "kay/core/Types.h"
#include "kay/platform/Input.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderGraph.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

struct ImGuiRendererDesc
{
    // SPIR-V of shaders/imgui.slang, as the build writes it (bin/shaders/imgui.spv). Copied: it can be freed
    // afterwards.
    std::span<const std::byte> shader;
    // The file `shader` was read from, so that Device::reloadShaders rebuilds ImGui's pipeline too when the
    // file changes (rhi::GraphicsPipelineDesc::shaderPath). Empty: never reloaded.
    std::filesystem::path shaderPath;
    // Format of the targets ImGui draws into, for example Device::backbufferFormat.
    rhi::Format targetFormat = rhi::Format::Undefined;
    // File where ImGui keeps the position and size of its windows between runs (imgui.ini), for example in
    // Platform::userDataPath. Empty: no file, the windows start from their defaults every time.
    std::filesystem::path settingsPath;
};

// What ImGui needs to know about a frame (ImGuiRenderer::beginFrame).
struct ImGuiFrameDesc
{
    // The area ImGui covers, in window coordinates: those of the mouse (Window::size).
    platform::Extent2D displaySize;
    // The same area in pixels of the target (Window::pixelSize): larger than displaySize on a HiDPI display.
    platform::Extent2D pixelSize;
    // Seconds since the previous frame; ImGui animates and repeats held keys by it.
    f32 deltaSeconds = 0.0f;
    // False while the program uses the mouse itself, for example to turn the camera in relative mode: ImGui
    // then sees no cursor and no button held, and a button still held when the mouse comes back stays the
    // program's until it is released.
    bool mouseAvailable = true;
};

// The value ImGui uses to name a texture of the device: pass it to ImGui::Image, as an ImTextureID. The
// texture must be Sampled, and in the ShaderRead state when the ImGui pass runs: one that the same graph has
// drawn gets there when addPass knows about it.
[[nodiscard]] constexpr u64 imguiTextureId(rhi::TextureHandle texture)
{
    return texture.bits();
}

// Dear ImGui, drawn through rhi into a texture of the render graph, usually the backbuffer, with the input
// of platform::Input. Every frame:
//
//     imgui.beginFrame(input, {window.size(), window.pixelSize(), deltaSeconds, !cameraHasMouse});
//     ImGui::Begin("Stats"); ImGui::Text("..."); ImGui::End(); // any ImGui call, until addPass
//     imgui.addPass(graph, backbuffer); // after the passes ImGui draws over
//     window.setTextInput(imgui.wantsTextInput());
//
// ImGui keeps its current context in a global variable of its own: one ImGuiRenderer at a time per process,
// created after the Device and destroyed before it. The textures ImGui needs, such as the atlas of the
// fonts, are created and updated by the renderer; updating one stops the CPU until the GPU has finished the
// previous frame, which happens only when new glyphs appear.
class ImGuiRenderer
{
public:
    // Creates the ImGui context and the pipeline. nullopt (logged) when the pipeline cannot be created.
    [[nodiscard]] static std::optional<ImGuiRenderer> create(rhi::Device& device,
                                                             const ImGuiRendererDesc& desc);
    // Destroys the textures, the buffers and the pipeline (the GPU lets them go once it has finished with
    // them), then the ImGui context, which saves the settings file.
    ~ImGuiRenderer();
    ImGuiRenderer(ImGuiRenderer&& other) noexcept;
    ImGuiRenderer& operator=(ImGuiRenderer&& other) noexcept;
    ImGuiRenderer(const ImGuiRenderer&) = delete;
    ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;

    // Hands the frame's input to ImGui and starts an ImGui frame (ImGui::NewFrame). A frame begun and never
    // drawn, for example while the window is minimized, is ended here.
    void beginFrame(const platform::Input& input, const ImGuiFrameDesc& frame);
    // Ends the ImGui frame (ImGui::Render) and adds the "ImGui" pass, which draws it over `target`: a color
    // attachment of the format given to create. It also creates and updates ImGui's textures, and writes the
    // vertices into a buffer of this frame. At most once per frame, and only after beginFrame: the buffers
    // rotate over rhi::kFramesInFlight frames. Nothing is added when ImGui has nothing to draw. `images` are
    // the textures of the graph that the windows show (ImGui::Image), such as the 3D view of an editor: the
    // pass reads them, each only once in the list.
    void addPass(RenderGraph& graph, GraphTexture target, std::span<const GraphTexture> images = {});

    // What ImGui wants for itself, as of the last beginFrame: the program should not react to the mouse, to
    // the keyboard, or should turn text input on (Window::setTextInput).
    [[nodiscard]] bool wantsMouse() const;
    [[nodiscard]] bool wantsKeyboard() const;
    [[nodiscard]] bool wantsTextInput() const;

private:
    struct Impl;
    explicit ImGuiRenderer(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render

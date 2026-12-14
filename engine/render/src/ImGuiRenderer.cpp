// SPDX-License-Identifier: MIT
// Dear ImGui through rhi: the input of platform::Input translated into ImGui's events, the textures ImGui
// asks for (ImGuiBackendFlags_RendererHasTextures), and a pass of the render graph that draws ImGui's lists
// with shaders/imgui.slang. The instructions for a renderer like this one are in ImGui's docs/BACKENDS.md.
#include "kay/render/ImGuiRenderer.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cstddef>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Types.h"
#include "kay/platform/Input.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{
namespace
{

using platform::Key;
using platform::MouseButton;

static_assert(sizeof(ImDrawIdx) == 2, "the index buffer holds 16-bit indices (rhi::IndexType::U16)");
static_assert(sizeof(ImDrawVert) == 20, "shaders/imgui.slang reads 20-byte vertices");

// Mirror of the push constants of shaders/imgui.slang: 32 bytes, scalar layout.
struct ImGuiPushConstants
{
    std::array<f32, 2> scale{};
    std::array<f32, 2> translate{};
    u64 vertices = 0; // GPU address of the draw's first vertex
    u32 texture = 0;  // Device::textureIndex
    u32 padding = 0;
};
static_assert(sizeof(ImGuiPushConstants) == 32, "must match PushConstants in shaders/imgui.slang");
static_assert(offsetof(ImGuiPushConstants, vertices) == 16,
              "must match PushConstants in shaders/imgui.slang");

// The vertices and indices of a frame share one Upload buffer, which starts at this size and doubles when a
// frame needs more. The demo window of ImGui takes about 300 KiB.
constexpr u64 kMinBufferSize = 256 * 1024;
// The largest texture ImGui may ask for: every Vulkan GPU supports 4096 pixels per side.
constexpr int kMaxTextureSize = 4096;
// ImGui wants a positive time step.
constexpr f32 kMinDeltaSeconds = 1.0e-5f;

struct KeyMapping
{
    Key key;
    ImGuiKey imguiKey;
};

[[nodiscard]] constexpr Key keyAfter(Key first, u32 offset)
{
    return static_cast<Key>(static_cast<u32>(first) + offset);
}

[[nodiscard]] constexpr ImGuiKey imguiKeyAfter(ImGuiKey first, u32 offset)
{
    return static_cast<ImGuiKey>(static_cast<int>(first) + static_cast<int>(offset));
}

// The keys ImGui knows, by position: platform::Key is a scancode. ImGui's shortcuts (Ctrl+A, C, V, X, Z) thus
// follow the position of the keys, which on QWERTY layouts, the Italian one included, is the letter's.
consteval std::array<KeyMapping, 105> makeKeyMappings()
{
    std::array<KeyMapping, 105> mappings{};
    usize count = 0;
    const auto add = [&mappings, &count](Key key, ImGuiKey imguiKey)
    {
        mappings[count++] = {key, imguiKey};
    };
    for (u32 i = 0; i < 26; ++i)
    {
        add(keyAfter(Key::A, i), imguiKeyAfter(ImGuiKey_A, i));
    }
    // The digits go 1 to 9 and then 0 on the keyboard, 0 to 9 in ImGui.
    for (u32 i = 0; i < 9; ++i)
    {
        add(keyAfter(Key::Num1, i), imguiKeyAfter(ImGuiKey_1, i));
        add(keyAfter(Key::Keypad1, i), imguiKeyAfter(ImGuiKey_Keypad1, i));
    }
    add(Key::Num0, ImGuiKey_0);
    add(Key::Keypad0, ImGuiKey_Keypad0);
    for (u32 i = 0; i < 12; ++i)
    {
        add(keyAfter(Key::F1, i), imguiKeyAfter(ImGuiKey_F1, i));
    }
    add(Key::Tab, ImGuiKey_Tab);
    add(Key::Left, ImGuiKey_LeftArrow);
    add(Key::Right, ImGuiKey_RightArrow);
    add(Key::Up, ImGuiKey_UpArrow);
    add(Key::Down, ImGuiKey_DownArrow);
    add(Key::PageUp, ImGuiKey_PageUp);
    add(Key::PageDown, ImGuiKey_PageDown);
    add(Key::Home, ImGuiKey_Home);
    add(Key::End, ImGuiKey_End);
    add(Key::Insert, ImGuiKey_Insert);
    add(Key::Delete, ImGuiKey_Delete);
    add(Key::Backspace, ImGuiKey_Backspace);
    add(Key::Space, ImGuiKey_Space);
    add(Key::Enter, ImGuiKey_Enter);
    add(Key::Escape, ImGuiKey_Escape);
    add(Key::LeftCtrl, ImGuiKey_LeftCtrl);
    add(Key::LeftShift, ImGuiKey_LeftShift);
    add(Key::LeftAlt, ImGuiKey_LeftAlt);
    add(Key::LeftSuper, ImGuiKey_LeftSuper);
    add(Key::RightCtrl, ImGuiKey_RightCtrl);
    add(Key::RightShift, ImGuiKey_RightShift);
    add(Key::RightAlt, ImGuiKey_RightAlt);
    add(Key::RightSuper, ImGuiKey_RightSuper);
    add(Key::Menu, ImGuiKey_Menu);
    add(Key::Apostrophe, ImGuiKey_Apostrophe);
    add(Key::Comma, ImGuiKey_Comma);
    add(Key::Minus, ImGuiKey_Minus);
    add(Key::Period, ImGuiKey_Period);
    add(Key::Slash, ImGuiKey_Slash);
    add(Key::Semicolon, ImGuiKey_Semicolon);
    add(Key::Equals, ImGuiKey_Equal);
    add(Key::LeftBracket, ImGuiKey_LeftBracket);
    add(Key::Backslash, ImGuiKey_Backslash);
    add(Key::RightBracket, ImGuiKey_RightBracket);
    add(Key::Grave, ImGuiKey_GraveAccent);
    add(Key::NonUsBackslash, ImGuiKey_Oem102);
    add(Key::CapsLock, ImGuiKey_CapsLock);
    add(Key::ScrollLock, ImGuiKey_ScrollLock);
    add(Key::NumLock, ImGuiKey_NumLock);
    add(Key::PrintScreen, ImGuiKey_PrintScreen);
    add(Key::Pause, ImGuiKey_Pause);
    add(Key::KeypadPeriod, ImGuiKey_KeypadDecimal);
    add(Key::KeypadDivide, ImGuiKey_KeypadDivide);
    add(Key::KeypadMultiply, ImGuiKey_KeypadMultiply);
    add(Key::KeypadMinus, ImGuiKey_KeypadSubtract);
    add(Key::KeypadPlus, ImGuiKey_KeypadAdd);
    add(Key::KeypadEnter, ImGuiKey_KeypadEnter);
    return mappings;
}

constexpr std::array<KeyMapping, 105> kKeyMappings = makeKeyMappings();
// A shorter list would leave entries of Key::Unknown at the end; a longer one does not compile.
static_assert(kKeyMappings.back().imguiKey != ImGuiKey_None, "kKeyMappings has unused entries");

// ImGui numbers the mouse buttons left, right, middle, then the extra ones.
constexpr std::array<std::pair<MouseButton, int>, platform::kMouseButtonCount> kMouseButtons = {{
    {MouseButton::Left, ImGuiMouseButton_Left},
    {MouseButton::Right, ImGuiMouseButton_Right},
    {MouseButton::Middle, ImGuiMouseButton_Middle},
    {MouseButton::X1, 3},
    {MouseButton::X2, 4},
}};

// Sends ImGui the changes of one key or button during the frame, so that ImGui ends with `down`. `sent` is
// the state ImGui knows, updated here. A press and a release in the same frame, a quick tap, arrive as two
// events in their order: ImGui spreads them over two frames, so the tap is not lost.
template <typename Send>
void sendTransitions(bool& sent, bool down, bool pressed, bool released, Send send)
{
    if (pressed && released)
    {
        if (down)
        {
            // Released, then pressed again.
            if (sent)
            {
                send(false);
            }
            send(true);
        }
        else
        {
            // Pressed, then released.
            if (!sent)
            {
                send(true);
            }
            send(false);
        }
    }
    else if (down != sent)
    {
        send(down);
    }
    sent = down;
}

// A draw of the ImGui pass: one ImDrawCmd, with its rectangle in pixels and its texture resolved.
struct DrawCommand
{
    u32 scissorX = 0;
    u32 scissorY = 0;
    u32 scissorWidth = 0;
    u32 scissorHeight = 0;
    u32 textureIndex = 0;
    u32 indexCount = 0;
    u32 firstIndex = 0;
    u64 vertexAddress = 0; // the draw's first vertex
};

} // namespace

// Everything the renderer owns. It never moves (ImGuiRenderer holds it through a pointer): ImGui keeps a
// pointer to settingsPath, and the pass function a pointer to the Impl.
struct ImGuiRenderer::Impl
{
    Impl() = default;
    ~Impl();
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;

    // Makes this renderer's context the current one: every ImGui call works on the current context.
    void makeCurrent() const { ImGui::SetCurrentContext(context); }
    // Translates the frame's input into ImGui's events.
    void sendInput(ImGuiIO& io, const platform::Input& input, bool mouseAvailable);
    // Carries out what ImGui asks for a texture: create, update or destroy it.
    void updateTexture(ImTextureData& texture);
    // Copies the vertices and indices of `data` into the buffer of this frame. False (logged) when the buffer
    // cannot grow.
    [[nodiscard]] bool writeGeometry(const ImDrawData& data);
    // Turns ImGui's commands into drawCommands, and computes the projection.
    void buildDrawCommands(const ImDrawData& data);
    // The pass function: records drawCommands.
    void record(rhi::CommandList& commands) const;

    rhi::Device* device = nullptr;
    ImGuiContext* context = nullptr;
    rhi::PipelineHandle pipeline;
    std::string settingsPath; // UTF-8; ImGui keeps a pointer to it (io.IniFilename)
    bool frameOpen = false;   // beginFrame has started an ImGui frame that addPass has not ended

    // Input state that ImGui knows.
    std::array<bool, kKeyMappings.size()> keysSent{};
    std::array<bool, platform::kMouseButtonCount> buttonsSent{};
    // Buttons held since a frame without the mouse: ImGui sees them up until they are released.
    std::array<bool, platform::kMouseButtonCount> buttonsIgnored{};
    std::string text; // the frame's text, NUL-terminated for ImGui

    // The buffers of the frames in flight, used in turn, and their sizes.
    struct FrameBuffer
    {
        rhi::BufferHandle buffer;
        u64 size = 0;
    };
    std::array<FrameBuffer, rhi::kFramesInFlight> buffers{};
    u32 nextBuffer = 0;

    // What the pass of the current frame draws.
    std::vector<DrawCommand> drawCommands;
    rhi::BufferHandle passBuffer;
    u64 passVertexAddress = 0; // GPU address of the buffer's first vertex
    u64 passIndexOffset = 0;   // bytes from the start of the buffer to the first index
    std::array<f32, 2> projectionScale{};
    std::array<f32, 2> projectionTranslate{};
};

ImGuiRenderer::Impl::~Impl()
{
    if (context == nullptr)
    {
        return;
    }
    makeCurrent();
    // Every texture created for ImGui goes, as a renderer's shutdown should: ImGui then sees them as
    // destroyed, and the context can be destroyed after them.
    for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
    {
        if (texture->RefCount == 1 && texture->TexID != ImTextureID_Invalid)
        {
            device->destroyTexture(rhi::TextureHandle::fromBits(static_cast<u32>(texture->TexID)));
            texture->SetTexID(ImTextureID_Invalid);
            texture->SetStatus(ImTextureStatus_Destroyed);
        }
    }
    for (const FrameBuffer& frame : buffers)
    {
        device->destroyBuffer(frame.buffer);
    }
    device->destroyPipeline(pipeline);
    ImGui::DestroyContext(context);
}

void ImGuiRenderer::Impl::sendInput(ImGuiIO& io, const platform::Input& input, bool mouseAvailable)
{
    // ImGui handles its queue of events in order, and moves to the next frame what comes after certain
    // changes: the cursor after a key, a button or text; text after the cursor; a key after a button; the
    // wheel after the cursor or a button. Input keeps no order between devices, so the events go in the order
    // that splits the least: text, cursor, modifiers and keys, buttons, wheel. ImGui ignores an event that
    // repeats the state it knows.
    if (!input.text().empty())
    {
        text.assign(input.text());
        io.AddInputCharactersUTF8(text.c_str());
    }

    io.AddMousePosEvent(mouseAvailable ? input.mouseX() : -FLT_MAX,
                        mouseAvailable ? input.mouseY() : -FLT_MAX);

    // Modifiers before the keys: a key pressed with Ctrl in the same frame already sees Ctrl.
    const auto eitherDown = [&input](Key left, Key right)
    {
        return input.isKeyDown(left) || input.isKeyDown(right);
    };
    io.AddKeyEvent(ImGuiMod_Ctrl, eitherDown(Key::LeftCtrl, Key::RightCtrl));
    io.AddKeyEvent(ImGuiMod_Shift, eitherDown(Key::LeftShift, Key::RightShift));
    io.AddKeyEvent(ImGuiMod_Alt, eitherDown(Key::LeftAlt, Key::RightAlt));
    io.AddKeyEvent(ImGuiMod_Super, eitherDown(Key::LeftSuper, Key::RightSuper));
    for (usize i = 0; i < kKeyMappings.size(); ++i)
    {
        const KeyMapping& mapping = kKeyMappings[i];
        sendTransitions(keysSent[i], input.isKeyDown(mapping.key), input.wasKeyPressed(mapping.key),
                        input.wasKeyReleased(mapping.key),
                        [&io, &mapping](bool down) { io.AddKeyEvent(mapping.imguiKey, down); });
    }

    for (usize i = 0; i < kMouseButtons.size(); ++i)
    {
        const auto [button, imguiButton] = kMouseButtons[i];
        const bool down = input.isMouseButtonDown(button);
        const bool released = input.wasMouseButtonReleased(button);
        if (!mouseAvailable)
        {
            // Without the cursor, every button ImGui believes held is released, and those held now stay
            // the program's: ImGui must not see them pressed when the mouse comes back.
            if (buttonsSent[i])
            {
                io.AddMouseButtonEvent(imguiButton, false);
                buttonsSent[i] = false;
            }
            buttonsIgnored[i] = down;
            continue;
        }
        if (buttonsIgnored[i])
        {
            if (down && !released)
            {
                continue;
            }
            // Released this frame: a press that follows in the same frame is ImGui's.
            buttonsIgnored[i] = false;
        }
        sendTransitions(buttonsSent[i], down, input.wasMouseButtonPressed(button), released,
                        [&io, imguiButton](bool isDown) { io.AddMouseButtonEvent(imguiButton, isDown); });
    }

    if (mouseAvailable && input.wheelDelta() != 0.0f)
    {
        io.AddMouseWheelEvent(0.0f, input.wheelDelta());
    }
}

void ImGuiRenderer::Impl::updateTexture(ImTextureData& texture)
{
    const auto pixels = [&texture]
    {
        return std::as_bytes(std::span(static_cast<const unsigned char*>(texture.GetPixels()),
                                       static_cast<usize>(texture.GetSizeInBytes())));
    };
    switch (texture.Status)
    {
        case ImTextureStatus_WantCreate:
        {
            KAY_ASSERT_MSG(
                texture.Format == ImTextureFormat_RGBA32,
                "ImGui asked for a texture that is not RGBA32, which the renderer does not support");
            rhi::TextureDesc desc;
            desc.width = static_cast<u32>(texture.Width);
            desc.height = static_cast<u32>(texture.Height);
            desc.format = rhi::Format::Rgba8Srgb;
            desc.usage = rhi::TextureUsage::Sampled;
            desc.debugName = std::format("ImGui texture {}", texture.UniqueID);
            const rhi::TextureHandle handle = device->createTexture(desc);
            if (!handle)
            {
                return; // createTexture has logged why; ImGui asks again at the next frame
            }
            if (!device->uploadTexture(handle, 0, pixels()))
            {
                device->destroyTexture(handle);
                return;
            }
            texture.SetTexID(static_cast<ImTextureID>(handle.bits()));
            texture.SetStatus(ImTextureStatus_OK);
            break;
        }
        case ImTextureStatus_WantUpdates:
        {
            // ImGui lists the rectangles that changed; uploading the whole texture is simpler, and it happens
            // only when new glyphs appear.
            const auto handle = rhi::TextureHandle::fromBits(static_cast<u32>(texture.TexID));
            if (device->uploadTexture(handle, 0, pixels()))
            {
                texture.SetStatus(ImTextureStatus_OK);
            }
            break;
        }
        case ImTextureStatus_WantDestroy:
            // The frames in flight may still sample it: rhi destroys it once the GPU has finished them. Only
            // a texture the current frame does not use can go now.
            if (texture.UnusedFrames > 0)
            {
                device->destroyTexture(rhi::TextureHandle::fromBits(static_cast<u32>(texture.TexID)));
                texture.SetTexID(ImTextureID_Invalid);
                texture.SetStatus(ImTextureStatus_Destroyed);
            }
            break;
        case ImTextureStatus_OK:
        case ImTextureStatus_Destroyed:
            break;
    }
}

bool ImGuiRenderer::Impl::writeGeometry(const ImDrawData& data)
{
    const u64 vertexBytes = static_cast<u64>(data.TotalVtxCount) * sizeof(ImDrawVert);
    const u64 indexBytes = static_cast<u64>(data.TotalIdxCount) * sizeof(ImDrawIdx);
    // Each frame in flight has its buffer: beginFrame has waited for the GPU to finish the frame that used
    // this one before, kFramesInFlight frames ago.
    FrameBuffer& frame = buffers[nextBuffer];
    nextBuffer = (nextBuffer + 1) % rhi::kFramesInFlight;
    if (frame.size < vertexBytes + indexBytes)
    {
        device->destroyBuffer(frame.buffer);
        frame = FrameBuffer{};
        rhi::BufferDesc desc;
        desc.size = std::max(kMinBufferSize, std::bit_ceil(vertexBytes + indexBytes));
        desc.memory = rhi::MemoryType::Upload;
        desc.indexData = true;
        desc.debugName = "ImGui vertices and indices";
        frame.buffer = device->createBuffer(desc);
        if (!frame.buffer)
        {
            return false; // createBuffer has logged why
        }
        frame.size = desc.size;
    }

    // The vertices of every list, then their indices: 20 bytes per vertex keep the indices 2-byte aligned.
    const std::span<std::byte> memory = device->mappedMemory(frame.buffer);
    usize vertexOffset = 0;
    auto indexOffset = static_cast<usize>(vertexBytes);
    for (const ImDrawList* list : data.CmdLists)
    {
        const auto listVertexBytes = static_cast<usize>(list->VtxBuffer.size_in_bytes());
        const auto listIndexBytes = static_cast<usize>(list->IdxBuffer.size_in_bytes());
        std::memcpy(memory.data() + vertexOffset, list->VtxBuffer.Data, listVertexBytes);
        std::memcpy(memory.data() + indexOffset, list->IdxBuffer.Data, listIndexBytes);
        vertexOffset += listVertexBytes;
        indexOffset += listIndexBytes;
    }
    passBuffer = frame.buffer;
    passVertexAddress = device->bufferAddress(frame.buffer);
    passIndexOffset = vertexBytes;
    return true;
}

void ImGuiRenderer::Impl::buildDrawCommands(const ImDrawData& data)
{
    drawCommands.clear();
    // From ImGui's coordinates (the display, Y down) to normalized device coordinates (Y up).
    projectionScale = {2.0f / data.DisplaySize.x, -2.0f / data.DisplaySize.y};
    projectionTranslate = {-1.0f - data.DisplayPos.x * projectionScale[0],
                           1.0f - data.DisplayPos.y * projectionScale[1]};

    // Clip rectangles are in ImGui's coordinates: the scissor wants pixels of the target.
    const ImVec2 origin = data.DisplayPos;
    const ImVec2 scale = data.FramebufferScale;
    constexpr f32 kMaxPixel = 65536.0f; // beyond any target; rhi clips the scissor to the target anyway
    const ImDrawCallback resetRenderState = ImGui::GetPlatformIO().DrawCallback_ResetRenderState;
    u32 listFirstVertex = 0;
    u32 listFirstIndex = 0;
    for (const ImDrawList* list : data.CmdLists)
    {
        for (const ImDrawCmd& command : list->CmdBuffer)
        {
            if (command.UserCallback != nullptr)
            {
                // The render state never changes between draws, so resetting it needs nothing. Other
                // callbacks would need the command list, which ImGui knows nothing about.
                KAY_ASSERT_MSG(command.UserCallback == resetRenderState,
                               "ImGui draw callbacks are not supported");
                continue;
            }
            const f32 left = std::clamp((command.ClipRect.x - origin.x) * scale.x, 0.0f, kMaxPixel);
            const f32 top = std::clamp((command.ClipRect.y - origin.y) * scale.y, 0.0f, kMaxPixel);
            const f32 right = std::clamp((command.ClipRect.z - origin.x) * scale.x, 0.0f, kMaxPixel);
            const f32 bottom = std::clamp((command.ClipRect.w - origin.y) * scale.y, 0.0f, kMaxPixel);
            const ImTextureID textureId = command.GetTexID();
            if (right <= left || bottom <= top || command.ElemCount == 0 || textureId == ImTextureID_Invalid)
            {
                continue; // nothing visible, or a texture that could not be created
            }
            KAY_ASSERT_MSG(textureId <= std::numeric_limits<u32>::max(),
                           "an ImTextureID must come from imguiTextureId (the bits of a TextureHandle)");

            DrawCommand& draw = drawCommands.emplace_back();
            draw.scissorX = static_cast<u32>(left);
            draw.scissorY = static_cast<u32>(top);
            draw.scissorWidth = static_cast<u32>(right) - draw.scissorX;
            draw.scissorHeight = static_cast<u32>(bottom) - draw.scissorY;
            draw.textureIndex =
                device->textureIndex(rhi::TextureHandle::fromBits(static_cast<u32>(textureId)));
            draw.indexCount = command.ElemCount;
            draw.firstIndex = listFirstIndex + command.IdxOffset;
            // The vertex offset goes into the address: in Slang SV_VertexID does not include the base vertex
            // of drawIndexed.
            draw.vertexAddress = passVertexAddress +
                                 static_cast<u64>(listFirstVertex + command.VtxOffset) * sizeof(ImDrawVert);
        }
        listFirstVertex += static_cast<u32>(list->VtxBuffer.Size);
        listFirstIndex += static_cast<u32>(list->IdxBuffer.Size);
    }
}

void ImGuiRenderer::Impl::record(rhi::CommandList& commands) const
{
    commands.bindPipeline(pipeline);
    commands.bindIndexBuffer(passBuffer, rhi::IndexType::U16, passIndexOffset);
    ImGuiPushConstants constants;
    constants.scale = projectionScale;
    constants.translate = projectionTranslate;
    for (const DrawCommand& draw : drawCommands)
    {
        commands.setScissor(draw.scissorX, draw.scissorY, draw.scissorWidth, draw.scissorHeight);
        constants.vertices = draw.vertexAddress;
        constants.texture = draw.textureIndex;
        commands.pushConstants(constants);
        commands.drawIndexed(draw.indexCount, 1, draw.firstIndex);
    }
}

std::optional<ImGuiRenderer> ImGuiRenderer::create(rhi::Device& device, const ImGuiRendererDesc& desc)
{
    KAY_ASSERT_MSG(ImGui::GetCurrentContext() == nullptr,
                   "one ImGuiRenderer at a time: ImGui keeps its current context in a global variable");
    KAY_ASSERT_MSG(desc.targetFormat != rhi::Format::Undefined,
                   "ImGuiRenderer needs the format of its targets");
    IMGUI_CHECKVERSION();

    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.colorFormats = {desc.targetFormat};
    pipelineDesc.cullMode = rhi::CullMode::None; // ImGui does not keep a winding order
    pipelineDesc.blend = rhi::BlendMode::Alpha;
    pipelineDesc.debugName = "ImGui";
    impl->pipeline = device.createGraphicsPipeline(pipelineDesc);
    if (!impl->pipeline)
    {
        return std::nullopt; // createGraphicsPipeline has logged why
    }

    impl->context = ImGui::CreateContext();
    ImGui::SetCurrentContext(impl->context);
    ImGuiIO& io = ImGui::GetIO();
    io.BackendPlatformName = "kay::platform";
    io.BackendRendererName = "kay::render::ImGuiRenderer";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    impl->settingsPath = desc.settingsPath.empty() ? std::string() : toUtf8String(desc.settingsPath);
    io.IniFilename = impl->settingsPath.empty() ? nullptr : impl->settingsPath.c_str();
    io.LogFilename = nullptr; // ImGui's logging to a file stays off
    ImGuiPlatformIO& platformIo = ImGui::GetPlatformIO();
    platformIo.Renderer_TextureMaxWidth = kMaxTextureSize;
    platformIo.Renderer_TextureMaxHeight = kMaxTextureSize;
    ImGui::StyleColorsDark();
    return ImGuiRenderer(std::move(impl));
}

ImGuiRenderer::ImGuiRenderer(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

ImGuiRenderer::~ImGuiRenderer() = default;
ImGuiRenderer::ImGuiRenderer(ImGuiRenderer&& other) noexcept = default;
ImGuiRenderer& ImGuiRenderer::operator=(ImGuiRenderer&& other) noexcept = default;

void ImGuiRenderer::beginFrame(const platform::Input& input, const ImGuiFrameDesc& frame)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    impl.makeCurrent();
    if (impl.frameOpen)
    {
        ImGui::EndFrame(); // begun and never drawn
    }
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize =
        ImVec2(static_cast<f32>(frame.displaySize.width), static_cast<f32>(frame.displaySize.height));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    if (frame.displaySize.width > 0 && frame.displaySize.height > 0 && frame.pixelSize.width > 0 &&
        frame.pixelSize.height > 0)
    {
        io.DisplayFramebufferScale =
            ImVec2(static_cast<f32>(frame.pixelSize.width) / static_cast<f32>(frame.displaySize.width),
                   static_cast<f32>(frame.pixelSize.height) / static_cast<f32>(frame.displaySize.height));
    }
    io.DeltaTime = std::max(frame.deltaSeconds, kMinDeltaSeconds);
    impl.sendInput(io, input, frame.mouseAvailable);
    ImGui::NewFrame();
    impl.frameOpen = true;
}

void ImGuiRenderer::addPass(RenderGraph& graph, GraphTexture target)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(impl.frameOpen, "ImGuiRenderer::addPass without beginFrame");
    impl.makeCurrent();
    ImGui::Render();
    impl.frameOpen = false;
    const ImDrawData& data = *ImGui::GetDrawData();

    // Textures first: the draws below need their indices. A texture ImGui no longer uses can go even when
    // there is nothing to draw.
    if (data.Textures != nullptr)
    {
        for (ImTextureData* texture : *data.Textures)
        {
            if (texture->Status != ImTextureStatus_OK)
            {
                impl.updateTexture(*texture);
            }
        }
    }
    if (data.TotalVtxCount == 0 || data.DisplaySize.x <= 0.0f || data.DisplaySize.y <= 0.0f ||
        !impl.writeGeometry(data))
    {
        return;
    }
    impl.buildDrawCommands(data);
    if (impl.drawCommands.empty())
    {
        return;
    }
    const Impl* const state = &impl;
    graph.addPass("ImGui")
        .colorAttachment(target, rhi::LoadOp::Load)
        .execute([state](rhi::CommandList& commands) { state->record(commands); });
}

bool ImGuiRenderer::wantsMouse() const
{
    KAY_ASSERT(m_impl != nullptr);
    m_impl->makeCurrent();
    return ImGui::GetIO().WantCaptureMouse;
}

bool ImGuiRenderer::wantsKeyboard() const
{
    KAY_ASSERT(m_impl != nullptr);
    m_impl->makeCurrent();
    return ImGui::GetIO().WantCaptureKeyboard;
}

bool ImGuiRenderer::wantsTextInput() const
{
    KAY_ASSERT(m_impl != nullptr);
    m_impl->makeCurrent();
    return ImGui::GetIO().WantTextInput;
}

} // namespace kay::render

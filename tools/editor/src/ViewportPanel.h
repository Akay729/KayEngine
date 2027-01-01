// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::editor
{

// The window of the 3D view: an image as large as the window, which the Renderer draws in the same frame.
class ViewportPanel
{
public:
    static constexpr const char* kWindowName = "Viewport";

    // The device must outlive the panel.
    explicit ViewportPanel(rhi::Device& device) : m_device(device) {}
    ~ViewportPanel();
    ViewportPanel(const ViewportPanel&) = delete;
    ViewportPanel& operator=(const ViewportPanel&) = delete;
    ViewportPanel(ViewportPanel&&) = delete;
    ViewportPanel& operator=(ViewportPanel&&) = delete;

    // Opens the ImGui window and puts the image in it, after making another one if the window has changed its
    // size. Between begin and end, which always go together, what the program draws in the window is over the
    // image.
    void begin();
    void end();

    // Whether there is an image to draw in this frame: not while the window is behind another, or folded.
    [[nodiscard]] bool isVisible() const { return m_visible; }
    // The image, of imageSize pixels, in Device::backbufferFormat.
    [[nodiscard]] rhi::TextureHandle texture() const { return m_texture; }
    [[nodiscard]] platform::Extent2D imageSize() const { return m_imageSize; }
    // Where the image is, in ImGui's coordinates: those of the pointer.
    [[nodiscard]] math::Vec2 origin() const { return m_origin; }
    [[nodiscard]] math::Vec2 size() const { return m_size; }
    // Whether the pointer is over the image, and over nothing that lies on it.
    [[nodiscard]] bool isHovered() const { return m_hovered; }

private:
    // False (logged) when the image cannot be made.
    [[nodiscard]] bool resize(platform::Extent2D size);

    rhi::Device& m_device;
    rhi::TextureHandle m_texture;
    platform::Extent2D m_imageSize;
    math::Vec2 m_origin{0.0f};
    math::Vec2 m_size{0.0f};
    bool m_visible = false;
    bool m_hovered = false;
};

} // namespace kay::editor

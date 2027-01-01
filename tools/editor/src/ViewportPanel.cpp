// SPDX-License-Identifier: MIT
#include "ViewportPanel.h"

#include <cmath>

#include <imgui.h>

#include "kay/render/ImGuiRenderer.h"

namespace kay::editor
{

ViewportPanel::~ViewportPanel()
{
    m_device.destroyTexture(m_texture);
}

bool ViewportPanel::resize(platform::Extent2D size)
{
    if (m_texture && size == m_imageSize)
    {
        return true;
    }
    m_device.destroyTexture(m_texture); // the GPU lets it go when it has finished with it
    rhi::TextureDesc desc;
    desc.width = size.width;
    desc.height = size.height;
    desc.format = m_device.backbufferFormat();
    desc.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled;
    desc.debugName = "Viewport";
    m_texture = m_device.createTexture(desc);
    m_imageSize = size;
    return m_texture.isValid();
}

void ViewportPanel::begin()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    m_visible =
        ImGui::Begin(kWindowName, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    m_hovered = false;
    if (!m_visible)
    {
        return;
    }
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 area = ImGui::GetContentRegionAvail();
    const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    m_origin = math::Vec2(origin.x, origin.y);
    m_size = math::Vec2(area.x, area.y);
    const f32 width = std::round(area.x * scale.x);
    const f32 height = std::round(area.y * scale.y);
    m_visible =
        width >= 1.0f && height >= 1.0f && resize({static_cast<u32>(width), static_cast<u32>(height)});
    if (!m_visible)
    {
        return;
    }
    ImGui::Image(ImTextureID{render::imguiTextureId(m_texture)}, area);
    m_hovered = ImGui::IsItemHovered();
    // The button that turns the camera takes the keyboard too, as the left one does on its own.
    if (m_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        ImGui::SetWindowFocus();
    }
}

void ViewportPanel::end()
{
    ImGui::End();
}

} // namespace kay::editor

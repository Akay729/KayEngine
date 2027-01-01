// SPDX-License-Identifier: MIT
#include "SceneWindow.h"

#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include <utility>

#include <imgui.h>

#include "SceneLights.h"
#include "kay/assets/Image.h"
#include "kay/assets/SceneAsset.h"
#include "kay/import/LightsFile.h"
#include "kay/math/Math.h"

namespace kay::sandbox
{
namespace
{

using assets::LightType;

constexpr std::array<LightType, 3> kLightTypes = {LightType::Directional, LightType::Point, LightType::Spot};

[[nodiscard]] const char* typeLabel(LightType type)
{
    switch (type)
    {
        case LightType::Directional:
            return "Directional";
        case LightType::Point:
            return "Point";
        case LightType::Spot:
            return "Spot";
    }
    return "?";
}

// The unit of Light::intensity.
[[nodiscard]] std::string_view unit(LightType type)
{
    return type == LightType::Directional ? "lx" : "cd";
}

// A new light is a light bulb of 800 lumen, which a point light spreads over the 4 pi steradians around it.
constexpr f32 kBulbIntensity = 800.0f / (4.0f * math::kPi);
constexpr f32 kMaxIntensity = 1e6f; // cd or lx
constexpr f32 kMaxRange = 1000.0f;  // meters
// The cones of a spot light, in degrees from its axis. glTF asks for the inner one to be the smaller.
constexpr f32 kMinOuterCone = 1.0f;
constexpr f32 kMaxOuterCone = 90.0f;
constexpr f32 kMinConeGap = 0.5f;

constexpr f32 kMargin = 12.0f;    // between the window and the corner of the image, in pixels
constexpr usize kMaxListRows = 8; // of the list of lights; the others scroll

} // namespace

SceneWindow::SceneWindow(std::function<bool(const scene::Scene&)> save) : m_save(std::move(save)) {}

void SceneWindow::draw(scene::Scene& scene)
{
    // At the first run it is a title bar at the top right, away from the debug panel; then ImGui remembers.
    const ImGuiViewport* const viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - kMargin, viewport->WorkPos.y + kMargin),
        ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowCollapsed(true, ImGuiCond_FirstUseEver);
    if (ImGui::Begin(kWindowName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        drawList(scene);
        drawSelectedLight(scene);
        drawSaving(scene);
        drawWorld(scene.world());
    }
    ImGui::End();
}

void SceneWindow::drawList(scene::Scene& scene)
{
    scene::World& world = scene.world();
    const u32 count = world.store<scene::LightSource>().size();
    m_text = std::format("{} {}", count, count == 1 ? "light" : "lights");
    ImGui::TextUnformatted(m_text.c_str());
    const f32 rows = static_cast<f32>(std::clamp<usize>(count, 1, kMaxListRows));
    const ImVec2 size(0.0f, rows * ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().FramePadding.y);
    if (ImGui::BeginListBox("##lights", size))
    {
        world.each<const scene::LightSource>(
            [this](scene::Entity entity, const scene::LightSource& source)
            {
                const assets::Light& light = source.light;
                m_text = std::format("{}  ({}, {:.4g} {})", light.name, typeLabel(light.type),
                                     light.intensity, unit(light.type));
                ImGui::PushID(static_cast<int>(entity.index())); // two lights can have one name
                if (ImGui::Selectable(m_text.c_str(), entity == m_selected))
                {
                    m_selected = entity;
                }
                ImGui::PopID();
            });
        ImGui::EndListBox();
    }

    if (ImGui::Button("Add light"))
    {
        // The first free number, so that the names tell the lights apart.
        std::string name;
        for (u32 number = 1; name.empty(); ++number)
        {
            name = std::format("Light {}", number);
            world.each<const scene::LightSource>(
                [&name](const scene::LightSource& source)
                {
                    if (source.light.name == name)
                    {
                        name.clear();
                    }
                });
        }
        const scene::Camera& camera = scene.camera();
        const math::Vec3 direction = camera.forward();
        import::PlacedLight added;
        added.light.name = std::move(name);
        added.light.intensity = kBulbIntensity;
        added.position = {camera.position.x, camera.position.y, camera.position.z};
        added.direction = {direction.x, direction.y, direction.z};
        m_selected = addLight(scene, added);
        m_saveState = SaveState::Changed;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!world.has<scene::LightSource>(m_selected));
    if (ImGui::Button("Delete"))
    {
        // A lamp of a level stays, without its light.
        if (world.has<scene::MeshInstance>(m_selected))
        {
            world.remove<scene::LightSource>(m_selected);
        }
        else
        {
            world.destroy(m_selected);
        }
        m_saveState = SaveState::Changed;
    }
    ImGui::EndDisabled();
}

void SceneWindow::drawSelectedLight(scene::Scene& scene)
{
    scene::LightSource* const source = scene.world().get<scene::LightSource>(m_selected);
    const scene::WorldTransform* const place = scene.world().get<scene::WorldTransform>(m_selected);
    if (source == nullptr || place == nullptr)
    {
        return;
    }
    assets::Light& light = source->light;
    bool changed = false;
    ImGui::SeparatorText(light.name.c_str());

    if (ImGui::BeginCombo("Type", typeLabel(light.type)))
    {
        for (const LightType type : kLightTypes)
        {
            const bool selected = type == light.type;
            if (ImGui::Selectable(typeLabel(type), selected) && !selected)
            {
                light.type = type;
                changed = true;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    // The widget works with the colors of the screen, the light with linear ones.
    std::array<f32, 3> color{};
    std::transform(light.color.begin(), light.color.end(), color.begin(), assets::linearToSrgb);
    if (ImGui::ColorEdit3("Color", color.data(), ImGuiColorEditFlags_Float))
    {
        std::transform(color.begin(), color.end(), light.color.begin(), assets::srgbToLinear);
        changed = true;
    }

    // Dragging changes it in proportion to its value: lamps go from a few candelas to thousands.
    const f32 intensitySpeed = std::max(light.intensity * 0.005f, 0.01f);
    m_text = std::format("%.4g {}", unit(light.type));
    changed = ImGui::DragFloat("Intensity", &light.intensity, intensitySpeed, 0.0f, kMaxIntensity,
                               m_text.c_str(), ImGuiSliderFlags_AlwaysClamp) ||
              changed;
    if (light.type == LightType::Point)
    {
        m_text = std::format("{:.0f} lm in all directions", light.intensity * 4.0f * math::kPi);
        ImGui::TextUnformatted(m_text.c_str());
    }
    if (light.type != LightType::Directional)
    {
        changed =
            ImGui::DragFloat("Range", &light.range, 0.05f, 0.0f, kMaxRange,
                             light.range > 0.0f ? "%.2f m" : "no limit", ImGuiSliderFlags_AlwaysClamp) ||
            changed;
    }
    if (light.type == LightType::Spot)
    {
        f32 outer = math::degrees(light.outerConeAngle);
        f32 inner = math::degrees(light.innerConeAngle);
        bool conesChanged = ImGui::SliderFloat("Outer cone", &outer, kMinOuterCone, kMaxOuterCone, "%.1f deg",
                                               ImGuiSliderFlags_AlwaysClamp);
        conesChanged = ImGui::SliderFloat("Inner cone", &inner, 0.0f, kMaxOuterCone - kMinConeGap, "%.1f deg",
                                          ImGuiSliderFlags_AlwaysClamp) ||
                       conesChanged;
        if (conesChanged)
        {
            light.outerConeAngle = math::radians(outer);
            light.innerConeAngle = math::radians(std::min(inner, outer - kMinConeGap));
            changed = true;
        }
        // One light at most casts the shadow: choosing one lets the others go.
        bool castsShadow = light.castsShadow;
        if (ImGui::Checkbox("Casts the shadow", &castsShadow))
        {
            chooseShadowLight(scene, castsShadow ? m_selected : scene::Entity{});
            changed = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("Only one spot light casts a shadow. \"Save lights\" remembers which.");
        }
    }

    LightPlacement placement = lightPlacement(place->matrix());
    bool moved = ImGui::DragFloat3("Position", &placement.position.x, 0.01f, 0.0f, 0.0f, "%.2f m");
    if (light.type != LightType::Point)
    {
        f32 yaw = math::degrees(placement.yaw);
        f32 pitch = math::degrees(placement.pitch);
        if (ImGui::DragFloat("Yaw", &yaw, 0.25f, 0.0f, 0.0f, "%.1f deg"))
        {
            placement.yaw = math::radians(yaw);
            moved = true;
        }
        if (ImGui::DragFloat("Pitch", &pitch, 0.25f, -90.0f, 90.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp))
        {
            placement.pitch = math::radians(pitch);
            moved = true;
        }
    }
    if (ImGui::Button("Move to the camera"))
    {
        const scene::Camera& camera = scene.camera();
        placement = {camera.position, camera.yaw, camera.pitch};
        moved = true;
    }
    if (moved)
    {
        // Relative to what it goes with, in a level.
        const auto* const parent = scene.world().get<scene::WorldTransform>(scene.world().parent(m_selected));
        const math::Mat4 world = lightTransform(placement);
        scene.world()
            .get<scene::Transform>(m_selected)
            ->set(parent != nullptr ? glm::inverse(parent->matrix()) * world : world);
    }
    if (changed || moved)
    {
        m_saveState = SaveState::Changed;
    }
}

void SceneWindow::drawSaving(scene::Scene& scene)
{
    ImGui::Separator();
    ImGui::BeginDisabled(!m_save);
    if (ImGui::Button("Save lights"))
    {
        scene.updateTransforms(); // the file takes the world transforms, the controls change the local ones
        m_saveState = m_save(scene) ? SaveState::Saved : SaveState::Failed;
    }
    ImGui::EndDisabled();
    if (!m_save)
    {
        ImGui::TextDisabled("They are saved only with --level or --scene FILE, and without --lights");
        return;
    }
    switch (m_saveState)
    {
        case SaveState::Untouched:
            break;
        case SaveState::Changed:
            ImGui::SameLine();
            ImGui::TextUnformatted("Changes not saved");
            break;
        case SaveState::Saved:
            ImGui::SameLine();
            ImGui::TextUnformatted("Saved");
            break;
        case SaveState::Failed:
            ImGui::SameLine();
            ImGui::TextUnformatted("Not saved: see the log");
            break;
    }
}

void SceneWindow::drawWorld(const scene::World& world)
{
    if (!ImGui::CollapsingHeader("Entities and components"))
    {
        return;
    }
    m_text = std::format("{} entities", world.entityCount());
    ImGui::TextUnformatted(m_text.c_str());
    if (ImGui::BeginTable("##components", 2, ImGuiTableFlags_SizingFixedFit))
    {
        world.forEachComponentType(
            [this](const scene::ComponentStoreBase& store)
            {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(store.name().c_str());
                ImGui::TableNextColumn();
                m_text = std::format("{}", store.size());
                ImGui::TextUnformatted(m_text.c_str());
            });
        ImGui::EndTable();
    }
}

} // namespace kay::sandbox

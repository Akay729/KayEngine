// SPDX-License-Identifier: MIT
#include "GameEvents.h"

#include <algorithm>

#include <imgui.h>

#include "kay/core/Assert.h"
#include "kay/game/Body.h"
#include "kay/game/Character.h"
#include "kay/scene/Components.h"

namespace kay::sandbox
{

GameEvents::GameEvents(std::span<const assets::Material> materials)
{
    for (const assets::Material& material : materials)
    {
        const physics::SurfaceId surface = physics::surfaceId(material.surface);
        if (surface != physics::SurfaceId::None && nameOf(surface).empty())
        {
            m_names.emplace_back(surface, material.surface);
        }
    }
}

void GameEvents::add(const GameEvent& event)
{
    m_events[m_total % kCount] = event;
    ++m_total;
}

void GameEvents::collect(const scene::World& world, const physics::PhysicsWorld& physics)
{
    world.each<const game::Character>(
        [this](scene::Entity entity, const game::Character& character)
        {
            if (const std::optional<game::Footstep>& footstep = character.footstep())
            {
                add({footstep->landing ? GameEvent::Kind::Landing : GameEvent::Kind::Footstep,
                     {entity, {}},
                     {footstep->surface, physics::SurfaceId::None},
                     footstep->speed});
            }
        });
    for (const physics::Impact& impact : physics.impacts())
    {
        add({GameEvent::Kind::Hit,
             {game::entityOf(impact.userData[0]), game::entityOf(impact.userData[1])},
             impact.surfaces,
             impact.impulse});
    }
}

const GameEvent& GameEvents::last(u32 i) const
{
    KAY_ASSERT(i < kCount && i < m_total);
    return m_events[(m_total - 1 - i) % kCount];
}

std::string_view GameEvents::nameOf(physics::SurfaceId surface) const
{
    const auto found =
        std::ranges::find(m_names, surface, &std::pair<physics::SurfaceId, std::string>::first);
    return found != m_names.end() ? std::string_view(found->second) : std::string_view();
}

void GameEvents::drawPanelSection(const scene::World& world) const
{
    if (!ImGui::CollapsingHeader("Events"))
    {
        return;
    }
    ImGui::SetItemTooltip("What will have a sound: the last is the first.");
    const auto surface = [this](physics::SurfaceId id)
    {
        const std::string_view name = nameOf(id);
        return std::string(name.empty() ? "?" : name);
    };
    const auto entity = [&world](scene::Entity id)
    {
        const auto* const name = world.get<scene::Name>(id);
        return name != nullptr && !name->text.empty() ? name->text : std::string("?");
    };
    for (u32 i = 0; i < std::min<u64>(m_total, kCount); ++i)
    {
        const GameEvent& event = last(i);
        const f64 strength = event.strength;
        switch (event.kind)
        {
            case GameEvent::Kind::Footstep:
                ImGui::Text("Footstep on %s, %.1f m/s", surface(event.surfaces[0]).c_str(), strength);
                break;
            case GameEvent::Kind::Landing:
                ImGui::Text("Landing on %s, %.1f m/s", surface(event.surfaces[0]).c_str(), strength);
                break;
            case GameEvent::Kind::Hit:
                ImGui::Text("%s (%s) on %s (%s), %.1f N s", entity(event.entities[0]).c_str(),
                            surface(event.surfaces[0]).c_str(), entity(event.entities[1]).c_str(),
                            surface(event.surfaces[1]).c_str(), strength);
                break;
        }
    }
}

} // namespace kay::sandbox

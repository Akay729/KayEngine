// SPDX-License-Identifier: MIT
#include "SharedGame.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

#include <imgui.h>

#include "GameLoop.h"
#include "PhysicsScene.h"
#include "kay/core/Hash.h"
#include "kay/core/Profile.h"
#include "kay/game/Body.h"
#include "kay/game/Motion.h"
#include "kay/game/SharedMotion.h"
#include "kay/math/Reflection.h"
#include "kay/scene/Components.h"

namespace kay::sandbox
{

KAY_REFLECT(ThrowBall, "sandbox.ThrowBall", 1, KAY_FIELD(from, .step = 0.001),
            KAY_FIELD(direction, .step = 0.0001))
KAY_REFLECT_EMPTY(ResetPlayground, "sandbox.ResetPlayground", 1)
KAY_REFLECT(LookFrom, "sandbox.LookFrom", 1, KAY_FIELD(position, .step = 0.1))

namespace
{

constexpr f64 kLookSeconds = 0.25;

} // namespace

SharedGame::SharedGame(scene::Scene& scene, physics::PhysicsWorld& physics, GameLoop& loop,
                       PhysicsPlayground* playground)
    : m_scene(&scene), m_physics(&physics), m_loop(&loop), m_playground(playground)
{
    scene::World& world = scene.world();
    world.each<const game::Motion>(
        [&](scene::Entity entity, const game::Motion& motion)
        {
            if (!world.has<PlaygroundObject>(entity))
            {
                m_loaded.push_back({.entity = entity, .place = motion.current()});
            }
        });
    // The order in which every computer has made them, which the components do not keep.
    std::ranges::sort(m_loaded, {}, [](const Loaded& loaded) { return loaded.entity.index(); });
    for (const Loaded& loaded : m_loaded)
    {
        m_entities.push_back(loaded.entity);
    }

    game::shareMotion(m_types);
    m_types.add<PlaygroundObject, PlaygroundObject>(
        [](const scene::World&, scene::Entity, const PlaygroundObject& object) { return &object; },
        [this](scene::World&, scene::Entity entity, const PlaygroundObject& object)
        {
            if (m_playground != nullptr)
            {
                m_playground->receive(entity, object);
            }
        });
    m_events.addCommand<ThrowBall>(
        [this](net::PlayerId, const ThrowBall& command)
        {
            const f32 length = glm::length(command.direction);
            if (m_playground != nullptr && length > 0.5f)
            {
                m_playground->throwBall(command.from, command.direction / length);
            }
        });
    m_events.addCommand<ResetPlayground>(
        [this](net::PlayerId, const ResetPlayground&)
        {
            if (m_playground != nullptr)
            {
                m_playground->reset();
            }
        });
    m_events.addCommand<LookFrom>(
        [this](net::PlayerId player, const LookFrom& command)
        {
            if (m_host != nullptr)
            {
                m_host->setViewpoint(player, command.position);
            }
        },
        net::Delivery::Unreliable);
}

SharedGame::~SharedGame() = default;

u64 SharedGame::hash() const
{
    const std::array<u64, 3> parts = {m_types.hash(), m_events.hash(), m_loaded.size()};
    return hash64(std::as_bytes(std::span(parts)));
}

void SharedGame::begin(net::Session& session)
{
    end();
    m_session = &session;
    m_events.setSession(&session);
    if (session.isHost())
    {
        m_host = std::make_unique<net::WorldHost>(session, m_scene->world(), m_types);
        m_host->shareFromStart(m_entities,
                               m_asLoaded ? net::WorldHost::Start::AsLoaded : net::WorldHost::Start::Changed);
        m_asLoaded = false;
        shareNew();
        return;
    }
    for (const Loaded& loaded : m_loaded)
    {
        game::teleport(m_scene->world(), *m_physics, loaded.entity, loaded.place);
    }
    if (m_playground != nullptr)
    {
        m_playground->clear();
    }
    m_guest = std::make_unique<net::WorldGuest>(session, m_scene->world(), m_types);
    m_guest->shareFromStart(m_entities);
    m_loop->setFollowsHost(true);
}

void SharedGame::end()
{
    m_events.setSession(nullptr);
    m_session = nullptr;
    m_host.reset();
    if (m_guest == nullptr)
    {
        return;
    }
    m_guest.reset();
    m_loop->setFollowsHost(false);
    game::stopFollowing(m_scene->world());
    if (m_playground != nullptr)
    {
        m_playground->reset();
    }
}

void SharedGame::take(const net::SessionEvent& event)
{
    if (m_host != nullptr)
    {
        m_host->take(event);
    }
    if (m_guest != nullptr)
    {
        m_guest->take(event);
    }
    m_events.take(event);
}

void SharedGame::update(f64 seconds)
{
    KAY_PROFILE_ZONE("Share the game");
    if (m_host != nullptr)
    {
        shareNew();
        m_host->update(seconds);
    }
    if (m_guest != nullptr)
    {
        m_guest->update(seconds);
        m_toNextLook -= seconds;
        if (m_toNextLook <= 0.0)
        {
            m_toNextLook = kLookSeconds;
            m_events.sendCommand(localPlayer(), LookFrom{m_scene->camera().position});
        }
    }
}

void SharedGame::shareNew()
{
    const scene::World& world = m_scene->world();
    m_new.clear();
    world.each<const PlaygroundObject>(
        [&](scene::Entity entity, const PlaygroundObject&)
        {
            if (!world.has<net::Shared>(entity))
            {
                m_new.push_back(entity);
            }
        });
    for (const scene::Entity entity : m_new)
    {
        m_host->share(entity);
    }
}

net::PlayerId SharedGame::localPlayer() const
{
    if (m_session != nullptr)
    {
        for (const net::Player& player : m_session->players())
        {
            if (player.peer == m_session->localPeer())
            {
                return player.id;
            }
        }
    }
    return net::PlayerId::None;
}

void SharedGame::throwBall(const math::Vec3& from, const math::Vec3& direction)
{
    m_events.sendCommand(localPlayer(), ThrowBall{.from = from, .direction = direction});
}

void SharedGame::resetPlayground()
{
    m_events.sendCommand(localPlayer(), ResetPlayground{});
}

void SharedGame::drawPanelLines() const
{
    if (m_guest != nullptr && !m_guest->isComplete())
    {
        ImGui::TextUnformatted("The world of the host is arriving...");
    }
    if (m_host == nullptr || m_session->peers().empty())
    {
        return;
    }
    const net::WorldHost::Statistics& statistics = m_host->statistics();
    ImGui::Text("Shared %u objects, %u changed", statistics.entities, statistics.changed);
    ImGui::Text("Sent %.1f KiB/s, %.3f ms each time", static_cast<f64>(statistics.bytesPerSecond) / 1024.0,
                static_cast<f64>(statistics.milliseconds));
    ImGui::SetItemTooltip("To all the guests, for the objects alone, 30 times a second.");
    if (statistics.waiting > 0)
    {
        ImGui::Text("%u wait for the next time", statistics.waiting);
        ImGui::SetItemTooltip(
            "They do not fit in the bytes that a guest is sent each time: the nearest to where "
            "it looks go first.");
    }
}

} // namespace kay::sandbox

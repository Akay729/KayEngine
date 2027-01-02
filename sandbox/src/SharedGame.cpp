// SPDX-License-Identifier: MIT
#include "SharedGame.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>

#include <imgui.h>

#include "GameLoop.h"
#include "PhysicsScene.h"
#include "kay/core/Hash.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/game/Body.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/game/SharedMotion.h"
#include "kay/math/Reflection.h"
#include "kay/scene/Components.h"

namespace kay::sandbox
{

KAY_REFLECT(ThrowBall, "sandbox.ThrowBall", 1, KAY_FIELD(from, .step = 0.001),
            KAY_FIELD(direction, .step = 0.0001))
KAY_REFLECT_EMPTY(ResetPlayground, "sandbox.ResetPlayground", 1)
KAY_REFLECT(Walk, "sandbox.Walk", 1, KAY_FIELD(from), KAY_FIELD(yaw))
KAY_REFLECT_EMPTY(StopWalking, "sandbox.StopWalking", 1)
KAY_REFLECT(Heard, "sandbox.Heard", 1, KAY_FIELD(moment), KAY_FIELD(kind, .min = 0, .max = 2),
            KAY_FIELD(surface), KAY_FIELD(otherSurface), KAY_FIELD(position, .step = 0.05),
            KAY_FIELD(strength, .step = 0.1), KAY_FIELD(player))
KAY_REFLECT(LookFrom, "sandbox.LookFrom", 1, KAY_FIELD(position, .step = 0.1))

namespace
{

constexpr f64 kLookSeconds = 0.25;
// Below where it began, a character has fallen out of the scene.
constexpr f32 kFallDepth = 20.0f; // meters
// Told to the guests of one step: a pile that falls makes more, which nobody could tell apart.
constexpr u32 kMaxContacts = 8;

} // namespace

SharedGame::SharedGame(scene::Scene& scene, physics::PhysicsWorld& physics, GameLoop& loop,
                       PhysicsPlayground* playground)
    : m_scene(&scene), m_physics(&physics), m_loop(&loop), m_playground(playground),
      m_characters(scene.world(), physics, m_types, m_characterDesc)
{
    loop.setShared(this);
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
    m_events.addCommand<Walk>([this](net::PlayerId player, const Walk& command)
                              { create(player, command.from, command.yaw); });
    m_events.addCommand<StopWalking>([this](net::PlayerId player, const StopWalking&)
                                     { destroyCharacter(player); });
    m_events.addEvent<Heard>(
        [this](const Heard& heard)
        {
            if (m_guest != nullptr && net::PlayerId{static_cast<u16>(heard.player)} != m_localPlayer)
            {
                m_heard.push_back(heard);
            }
        },
        net::Delivery::Unreliable);
}

SharedGame::~SharedGame()
{
    m_loop->setShared(nullptr);
}

u64 SharedGame::hash() const
{
    const std::array<u64, 3> parts = {m_types.hash(), m_events.hash(), m_loaded.size()};
    return hash64(std::as_bytes(std::span(parts)));
}

void SharedGame::begin(net::Session& session)
{
    end();
    const auto local = std::ranges::find(session.players(), session.localPeer(), &net::Player::peer);
    const net::PlayerId player = local != session.players().end() ? local->id : net::PlayerId::None;
    m_session = &session;
    m_events.setSession(&session);
    if (session.isHost())
    {
        setLocalPlayer(player);
        m_characters.begin(&session);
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
    const std::optional<Walk> place = ownPlace();
    destroyCharacters();
    m_localPlayer = player;
    m_characters.begin(&session);
    m_guest = std::make_unique<net::WorldGuest>(session, m_scene->world(), m_types);
    m_guest->shareFromStart(m_entities);
    m_clock = game::HostClock();
    if (place)
    {
        m_events.sendCommand(player, *place);
    }
}

void SharedGame::end()
{
    m_events.setSession(nullptr);
    m_characters.begin(nullptr);
    m_session = nullptr;
    m_host.reset();
    if (m_guest == nullptr)
    {
        // Those of the guests go with them.
        for (usize i = m_starts.size(); i-- > 0;)
        {
            if (m_starts[i].player != m_localPlayer)
            {
                destroyCharacter(m_starts[i].player);
            }
        }
        setLocalPlayer(net::PlayerId::None);
        return;
    }
    m_guest.reset();
    m_heard.clear();
    const std::optional<Walk> place = ownPlace();
    destroyCharacters();
    m_localPlayer = net::PlayerId::None;
    if (place)
    {
        create(m_localPlayer, place->from, place->yaw);
    }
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
        if (const std::optional<u32> moment = m_guest->takenMoment())
        {
            m_clock.arrived(*moment);
        }
    }
    m_events.take(event);
    m_characters.take(event);
    if (m_host != nullptr && event.kind == net::SessionEvent::Kind::PlayerLeft)
    {
        destroyCharacter(event.player.id);
    }
}

bool SharedGame::beginStep()
{
    m_step += 1;
    if (m_guest == nullptr)
    {
        respawnFallen();
        m_characters.beginStep();
        return false;
    }
    m_clock.step();
    game::followHost(m_scene->world(), *m_physics, m_clock.shown());
    m_characters.beginStep();
    return true;
}

void SharedGame::endStep()
{
    m_characters.endStep();
    if (m_host != nullptr)
    {
        tellContacts();
    }
    // When what has made them is seen.
    std::erase_if(m_heard,
                  [this](const Heard& heard)
                  {
                      if (static_cast<f64>(heard.moment) > m_clock.shown())
                      {
                          return false;
                      }
                      if (m_sounds != nullptr)
                      {
                          game::ContactSounds::Contact contact;
                          contact.kind = static_cast<game::ContactSounds::Kind>(heard.kind);
                          contact.surfaces = {static_cast<physics::SurfaceId>(heard.surface),
                                              static_cast<physics::SurfaceId>(heard.otherSurface)};
                          contact.position = heard.position;
                          contact.strength = heard.strength;
                          m_sounds->play(contact);
                      }
                      return true;
                  });
}

void SharedGame::tellContacts()
{
    if (m_session->peers().empty())
    {
        return;
    }
    u32 count = 0;
    game::ContactSounds::forEach(
        m_scene->world(), *m_physics,
        [&](const game::ContactSounds::Contact& contact)
        {
            if (++count > kMaxContacts)
            {
                return;
            }
            const auto* const walker = m_scene->world().isAlive(contact.who)
                                           ? m_scene->world().get<game::PlayerCharacter>(contact.who)
                                           : nullptr;
            m_events.sendEvent(Heard{.moment = m_step,
                                     .kind = static_cast<u32>(contact.kind),
                                     .surface = static_cast<u32>(contact.surfaces[0]),
                                     .otherSurface = static_cast<u32>(contact.surfaces[1]),
                                     .position = contact.position,
                                     .strength = contact.strength,
                                     .player = walker != nullptr ? walker->player : 0u});
        });
}

bool SharedGame::create(net::PlayerId player, const math::Vec3& from, f32 yaw)
{
    const std::optional<math::Vec3> feet = game::findStandingPlace(*m_physics, m_characterDesc.body, from);
    if (!feet)
    {
        logWarn("Nobody can stand under {:.2f},{:.2f},{:.2f}", from.x, from.y, from.z);
        return false;
    }
    destroyCharacter(player);
    scene::EntityDesc desc;
    desc.name = "Player";
    desc.transform = glm::rotate(glm::translate(math::Mat4(1.0f), *feet), yaw, math::Vec3(0.0f, 1.0f, 0.0f));
    m_characters.add(player, m_scene->createEntity(desc));
    m_starts.push_back({.player = player, .feet = *feet, .yaw = yaw});
    return true;
}

void SharedGame::destroyCharacter(net::PlayerId player)
{
    const scene::Entity entity = m_characters.find(player);
    if (entity.isValid())
    {
        m_scene->world().destroy(entity); // with its body and its mesh
    }
    std::erase_if(m_starts, [player](const Start& start) { return start.player == player; });
}

void SharedGame::destroyCharacters()
{
    m_gone.clear();
    m_scene->world().each<const game::PlayerCharacter>(
        [this](scene::Entity entity, const game::PlayerCharacter&) { m_gone.push_back(entity); });
    for (const scene::Entity entity : m_gone)
    {
        m_scene->world().destroy(entity);
    }
    m_starts.clear();
}

void SharedGame::respawnFallen()
{
    for (usize i = 0; i < m_starts.size(); ++i)
    {
        const Start start = m_starts[i];
        const auto* const motion = m_scene->world().get<game::Motion>(m_characters.find(start.player));
        if (motion != nullptr && motion->current().position.y < start.feet.y - kFallDepth)
        {
            // Another one, for the guests too: nobody sees it come back up.
            create(start.player, start.feet + math::Vec3(0.0f, m_characterDesc.body.height, 0.0f), start.yaw);
            return; // the others in the next steps
        }
    }
}

bool SharedGame::walk(const scene::Camera& camera)
{
    if (m_guest != nullptr)
    {
        return m_events.sendCommand(m_localPlayer, Walk{.from = camera.position, .yaw = camera.yaw});
    }
    return create(m_localPlayer, camera.position, camera.yaw);
}

void SharedGame::stopWalking()
{
    m_events.sendCommand(m_localPlayer, StopWalking{});
}

scene::Entity SharedGame::character() const
{
    const scene::Entity entity = m_characters.find(m_localPlayer);
    return entity.isValid() && m_scene->world().has<game::Character>(entity) ? entity : scene::Entity{};
}

void SharedGame::setInput(const game::CharacterInput& input, const game::CharacterMovement& movement)
{
    m_characters.setInput(m_localPlayer, input);
    if (m_guest == nullptr)
    {
        m_scene->world().each<game::PlayerCharacter>([&movement](game::PlayerCharacter& player)
                                                     { player.movement = movement; });
    }
}

math::Vec3 SharedGame::characterOffset() const
{
    return m_characters.offset(m_localPlayer);
}

u32 SharedGame::slotOf(net::PlayerId id) const
{
    const net::Player* const player = m_session != nullptr ? m_session->player(id) : nullptr;
    return player != nullptr ? player->slot : 0;
}

void SharedGame::update(f64 seconds)
{
    KAY_PROFILE_ZONE("Share the game");
    if (m_host != nullptr)
    {
        shareNew();
        m_host->update(seconds, m_step);
    }
    if (m_guest != nullptr)
    {
        m_guest->update(seconds);
        m_toNextLook -= seconds;
        if (m_toNextLook <= 0.0)
        {
            m_toNextLook = kLookSeconds;
            m_events.sendCommand(m_localPlayer, LookFrom{m_scene->camera().position});
        }
    }
    m_characters.send();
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
    world.each<const game::PlayerCharacter>(
        [&](scene::Entity entity, const game::PlayerCharacter&)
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

void SharedGame::setLocalPlayer(net::PlayerId player)
{
    m_characters.give(m_localPlayer, player);
    for (Start& start : m_starts)
    {
        if (start.player == m_localPlayer)
        {
            start.player = player;
        }
    }
    m_localPlayer = player;
}

std::optional<Walk> SharedGame::ownPlace() const
{
    const scene::Entity entity = character();
    if (!entity.isValid())
    {
        return std::nullopt;
    }
    const physics::Character& body = m_scene->world().get<game::Character>(entity)->body();
    return Walk{.from = body.position() + math::Vec3(0.0f, 0.5f * body.height(), 0.0f),
                .yaw = m_scene->camera().yaw};
}

void SharedGame::throwBall(const math::Vec3& from, const math::Vec3& direction)
{
    m_events.sendCommand(m_localPlayer, ThrowBall{.from = from, .direction = direction});
}

void SharedGame::resetPlayground()
{
    m_events.sendCommand(m_localPlayer, ResetPlayground{});
}

void SharedGame::drawPanelLines() const
{
    if (m_guest != nullptr && !m_guest->isComplete())
    {
        ImGui::TextUnformatted("The world of the host is arriving...");
    }
    const bool isTogether = m_session != nullptr && m_session->players().size() > 1;
    if (isTogether && !character().isValid())
    {
        ImGui::TextWrapped("The others do not see you: only who walks has a body. Press P to walk.");
    }
    if (m_guest != nullptr)
    {
        ImGui::Text("Shown %.0f ms after it has arrived", m_clock.delaySteps() * 1e3 / game::kStepsPerSecond);
        ImGui::SetItemTooltip("The others, and what the host moves: as little as the network lets it be.");
    }
    if (const game::CharacterPrediction::Statistics* const own = m_characters.prediction(m_localPlayer))
    {
        ImGui::Text("Put right %u times, last by %.0f mm, %.3f ms", own->corrections,
                    static_cast<f64>(own->lastError) * 1e3, static_cast<f64>(own->milliseconds));
        ImGui::SetItemTooltip(
            "This player's character does not wait for the host: when that has it elsewhere, it "
            "goes there and does again the %u steps that the host has not seen yet.",
            own->waiting);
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

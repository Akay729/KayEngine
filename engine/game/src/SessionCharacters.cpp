// SPDX-License-Identifier: MIT
#include "kay/game/SessionCharacters.h"

#include <algorithm>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/game/Motion.h"
#include "kay/game/SharedMotion.h"
#include "kay/net/BitStream.h"
#include "kay/net/ValueCodec.h"
#include "kay/scene/Components.h"

namespace kay::game
{

KAY_REFLECT(PlayerCharacter, "game.PlayerCharacter", 1, KAY_FIELD(player, .min = 0, .max = 65535),
            KAY_FIELD(height, .unit = "m", .step = 0.01), KAY_FIELD(movement))

namespace
{

constexpr net::Channel kCharactersChannel{net::kFirstEngineChannel + 2};
constexpr u32 kPlayerBits = 16;
// Of the host to each guest: as the states of the world.
constexpr u32 kStepsBetweenAnswers = 2;

} // namespace

void FollowedCharacter::place(const math::Vec3& feet, f32 height)
{
    static_cast<void>(m_body.setHeight(height));
    if (m_body.position() != feet)
    {
        m_body.setPosition(feet);
    }
}

SessionCharacters::SessionCharacters(scene::World& world, physics::PhysicsWorld& physics,
                                     net::SharedTypes& types, const CharacterDesc& desc)
    : m_world(&world), m_physics(&physics), m_desc(desc)
{
    types.add<PlayerCharacter>();
}

SessionCharacters::~SessionCharacters() = default;

void SessionCharacters::begin(net::Session* session)
{
    m_session = session;
    m_own.clear();
    m_remote.clear();
}

bool SessionCharacters::isGuest() const
{
    return m_session != nullptr && !m_session->isHost();
}

bool SessionCharacters::isLocal(net::PlayerId id) const
{
    if (m_session == nullptr)
    {
        return true;
    }
    const net::Player* const player = m_session->player(id);
    return player != nullptr && player->peer == m_session->localPeer();
}

SessionCharacters::Own& SessionCharacters::own(net::PlayerId player)
{
    const auto found = std::ranges::find(m_own, player, &Own::player);
    if (found != m_own.end())
    {
        return *found;
    }
    m_own.emplace_back().player = player;
    return m_own.back();
}

void SessionCharacters::add(net::PlayerId player, scene::Entity entity)
{
    KAY_ASSERT_MSG(!isGuest(), "The host decides who has a character");
    addCharacter(*m_world, *m_physics, entity, m_desc);
    m_world->add(entity, PlayerCharacter{.player = static_cast<u32>(player),
                                         .height = m_desc.body.height,
                                         .movement = m_desc.movement});
}

void SessionCharacters::give(net::PlayerId from, net::PlayerId to)
{
    KAY_ASSERT_MSG(!isGuest(), "The host decides who has a character");
    if (const scene::Entity entity = find(from); entity.isValid())
    {
        m_world->get<PlayerCharacter>(entity)->player = static_cast<u32>(to);
    }
}

scene::Entity SessionCharacters::find(net::PlayerId player) const
{
    scene::Entity found;
    std::as_const(*m_world).each<const PlayerCharacter>(
        [&](scene::Entity entity, const PlayerCharacter& character)
        {
            if (character.id() == player)
            {
                found = entity;
            }
        });
    return found;
}

void SessionCharacters::setInput(net::PlayerId player, const CharacterInput& input)
{
    own(player).input = input;
}

// On a guest, what has just arrived from the host.
void SessionCharacters::equip()
{
    m_toEquip.clear();
    m_world->each<const PlayerCharacter, const Motion>(
        [this](scene::Entity entity, const PlayerCharacter&, const Motion&)
        {
            if (!m_world->has<Character>(entity) && !m_world->has<FollowedCharacter>(entity))
            {
                m_toEquip.push_back(entity);
            }
        });
    for (const scene::Entity entity : m_toEquip)
    {
        const PlayerCharacter player = *m_world->get<PlayerCharacter>(entity);
        const math::Pose pose = m_world->get<Motion>(entity)->current();
        if (isLocal(player.id()))
        {
            m_world->get<scene::Transform>(entity)->set(pose.matrix());
            addCharacter(*m_world, *m_physics, entity, m_desc);
        }
        else
        {
            physics::CharacterDesc body = m_desc.body;
            body.position = pose.position;
            body.userData = entity.bits();
            m_world->add(entity, FollowedCharacter(*m_physics, body));
        }
    }
}

void SessionCharacters::beginStep()
{
    KAY_PROFILE_ZONE("Characters");
    if (isGuest())
    {
        equip();
        m_world->each<FollowedCharacter, const PlayerCharacter, const Motion>(
            [](FollowedCharacter& body, const PlayerCharacter& player, const Motion& motion)
            { body.place(motion.current().position, player.height); });
    }
    m_world->each<Character, const PlayerCharacter>(
        [this](scene::Entity entity, Character& character, const PlayerCharacter& player)
        {
            character.movement() = player.movement;
            if (isLocal(player.id()))
            {
                Own& mine = own(player.id());
                if (!isGuest())
                {
                    character.setInput(mine.input);
                    return;
                }
                if (std::exchange(mine.entity, entity) != entity)
                {
                    mine.prediction.restart();
                }
                mine.prediction.beginStep(character, mine.input);
                mine.anyStep = true;
                return;
            }
            const auto remote = std::ranges::find(m_remote, player.id(), &Remote::player);
            if (remote != m_remote.end())
            {
                remote->commands.beginStep(character);
                remote->steps += 1;
            }
            else
            {
                character.setInputs({}); // not a word yet
            }
        });
}

void SessionCharacters::endStep()
{
    m_world->each<const Character, PlayerCharacter>(
        [this](scene::Entity, const Character& character, PlayerCharacter& player)
        {
            if (isGuest())
            {
                own(player.id()).prediction.endStep(*m_world, character);
            }
            else
            {
                player.height = character.body().height();
            }
        });
}

bool SessionCharacters::take(const net::SessionEvent& event)
{
    if (event.kind == net::SessionEvent::Kind::PlayerLeft)
    {
        std::erase_if(m_remote, [&event](const Remote& remote) { return remote.player == event.player.id; });
        return false;
    }
    if (event.kind != net::SessionEvent::Kind::Message || event.channel != kCharactersChannel)
    {
        return false;
    }
    net::BitReader reader(event.bytes);
    if (isGuest() ? !takeAnswer(reader) : !takeInputs(event.peer, reader))
    {
        logWarn("A message about the characters is not understood");
        if (!isGuest())
        {
            m_session->remove(event.peer, "its messages are not understood");
        }
    }
    return true;
}

bool SessionCharacters::takeInputs(net::PeerId peer, net::BitReader& reader)
{
    const net::PlayerId id{static_cast<u16>(reader.bits(kPlayerBits))};
    const net::Player* const player = m_session->player(id);
    if (player == nullptr || player->peer != peer)
    {
        return false;
    }
    // Of a character that it had, or that it still has to know it has lost.
    const u32 entity = static_cast<u32>(reader.bits(32));
    auto remote = std::ranges::find(m_remote, id, &Remote::player);
    if (remote == m_remote.end())
    {
        m_remote.emplace_back().player = id;
        remote = m_remote.end() - 1;
    }
    const auto* const shared = m_world->get<net::Shared>(find(id));
    if (shared == nullptr || shared->id.number != entity)
    {
        return true;
    }
    if (std::exchange(remote->character, entity) != entity)
    {
        remote->commands = {};
    }
    return remote->commands.read(reader) && reader.isDone();
}

bool SessionCharacters::takeAnswer(net::BitReader& reader)
{
    const net::PlayerId id{static_cast<u16>(reader.bits(kPlayerBits))};
    const auto number = static_cast<u32>(reader.bits(32));
    CharacterAnswer answer;
    net::readValue(reader, answer);
    if (!reader.isDone())
    {
        return false;
    }
    Own& mine = own(id);
    const auto* const shared =
        m_world->isAlive(mine.entity) ? m_world->get<net::Shared>(mine.entity) : nullptr;
    if (shared != nullptr && shared->id.number == number && m_world->has<Character>(mine.entity))
    {
        mine.prediction.take(answer, *m_world, *m_physics, mine.entity);
    }
    return true;
}

void SessionCharacters::send()
{
    if (m_session == nullptr)
    {
        return;
    }
    const auto numberOf = [this](scene::Entity entity) -> u32
    {
        const auto* const shared = m_world->isAlive(entity) ? m_world->get<net::Shared>(entity) : nullptr;
        return shared != nullptr ? shared->id.number : 0;
    };
    if (isGuest())
    {
        for (Own& mine : m_own)
        {
            const u32 number = numberOf(mine.entity);
            if (number == 0 || !std::exchange(mine.anyStep, false))
            {
                continue;
            }
            net::BitWriter writer(m_bytes);
            writer.bits(static_cast<u64>(mine.player), kPlayerBits);
            writer.bits(number, 32);
            mine.prediction.write(writer);
            m_session->send(net::PeerId::Host, kCharactersChannel, net::Delivery::Unreliable,
                            net::Lane::Urgent, writer.finish());
        }
        return;
    }
    for (Remote& remote : m_remote)
    {
        if (remote.steps < kStepsBetweenAnswers)
        {
            continue;
        }
        remote.steps = 0;
        const scene::Entity entity = find(remote.player);
        const net::Player* const player = m_session->player(remote.player);
        const u32 number = numberOf(entity);
        const Character* const character = number != 0 ? m_world->get<Character>(entity) : nullptr;
        if (player == nullptr || character == nullptr)
        {
            continue;
        }
        net::BitWriter writer(m_bytes);
        writer.bits(static_cast<u64>(remote.player), kPlayerBits);
        writer.bits(number, 32);
        net::writeValue(writer, remote.commands.answer(*m_world, *character));
        m_session->send(player->peer, kCharactersChannel, net::Delivery::Unreliable, net::Lane::Urgent,
                        writer.finish());
    }
}

math::Vec3 SessionCharacters::offset(net::PlayerId player) const
{
    const auto found = std::ranges::find(m_own, player, &Own::player);
    return found != m_own.end() && isGuest() ? found->prediction.offset() : math::Vec3(0.0f);
}

const CharacterPrediction::Statistics* SessionCharacters::prediction(net::PlayerId player) const
{
    const auto found = std::ranges::find(m_own, player, &Own::player);
    return found != m_own.end() && isGuest() ? &found->prediction.statistics() : nullptr;
}

} // namespace kay::game

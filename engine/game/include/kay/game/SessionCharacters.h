// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <vector>

#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/game/Character.h"
#include "kay/game/CharacterSync.h"
#include "kay/math/Math.h"
#include "kay/net/Session.h"
#include "kay/net/SharedTypes.h"
#include "kay/physics/Character.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Entity.h"
#include "kay/scene/World.h"

namespace kay::game
{

// The component of the character of a player, which the host shares: on every computer its entity says whose
// it is.
struct PlayerCharacter
{
    u32 player = 0;    // net::PlayerId
    f32 height = 0.0f; // now: less when it is crouched
    CharacterMovement movement;

    [[nodiscard]] net::PlayerId id() const { return static_cast<net::PlayerId>(player); }
};
KAY_DESCRIBED(PlayerCharacter);

// The characters of the players of a session. Each one answers its player at once, wherever it is, and is
// moved by the host for everybody else.
//
//     SessionCharacters characters(world, physics, types);   // on every computer, in the same order as the
//     other
//                                                            // shared types
//     characters.begin(session);
//     // on the host, or for who is alone:
//     characters.add(player, entity);                        // an entity that the session shares
//     // in each step of the game, after beginStep and followHost:
//     characters.setInput(localPlayer, input);
//     characters.beginStep();
//     stepPhysics(world, physics);
//     characters.endStep();
//     // at each frame, after the steps:
//     characters.send();
//
// On the host, and for who is alone, each has a game::Character. On a guest that of its own players is one
// too, which goes ahead (CharacterPrediction); the others only follow, and the things of this computer find
// them in the way.
class SessionCharacters
{
public:
    SessionCharacters(scene::World& world, physics::PhysicsWorld& physics, net::SharedTypes& types,
                      const CharacterDesc& desc = {});
    ~SessionCharacters();
    SessionCharacters(const SessionCharacters&) = delete;
    SessionCharacters& operator=(const SessionCharacters&) = delete;

    // The session in which they are from now on, hosted here or entered; nullptr for who is alone without
    // one. It must outlive this, or another begin come first. Those that there are stay.
    void begin(net::Session* session);

    // The host gives a character to `player`: `entity` has a Transform, no parent, and its feet there.
    void add(net::PlayerId player, scene::Entity entity);
    // The character of `from` is of `to` from now on: whoever plays has another number in another session,
    // and none without one.
    void give(net::PlayerId from, net::PlayerId to);
    // Invalid when that player has none, or not yet.
    [[nodiscard]] scene::Entity find(net::PlayerId player) const;

    // What a player of this computer asks of its character in the next step.
    void setInput(net::PlayerId player, const CharacterInput& input);
    void beginStep();
    void endStep();
    // Every event of the session passes here. True when it was for the characters alone.
    bool take(const net::SessionEvent& event);
    void send();

    // How far from where its entity is the character has to be shown, while it is being put right; 0 for the
    // others.
    [[nodiscard]] math::Vec3 offset(net::PlayerId player) const;
    // Of a player of this computer, when it is a guest.
    [[nodiscard]] const CharacterPrediction::Statistics* prediction(net::PlayerId player) const;

private:
    struct Own // of a player of this computer
    {
        net::PlayerId player = net::PlayerId::None;
        CharacterInput input;
        CharacterPrediction prediction;
        scene::Entity entity; // that the prediction is about
        bool anyStep = false; // since the last send
    };
    struct Remote // on the host
    {
        net::PlayerId player = net::PlayerId::None;
        CharacterCommands commands;
        u32 character = 0; // net::SharedId of the one that they are for
        u32 steps = 0;     // since the last answer
    };

    [[nodiscard]] bool isGuest() const;
    [[nodiscard]] bool isLocal(net::PlayerId player) const;
    Own& own(net::PlayerId player);
    void equip();
    [[nodiscard]] bool takeInputs(net::PeerId peer, net::BitReader& reader);
    [[nodiscard]] bool takeAnswer(net::BitReader& reader);

    scene::World* m_world;
    physics::PhysicsWorld* m_physics;
    CharacterDesc m_desc;
    net::Session* m_session = nullptr;
    std::vector<Own> m_own;
    std::vector<Remote> m_remote;
    std::vector<scene::Entity> m_toEquip;
    std::vector<std::byte> m_bytes;
};

// The component of a character of somebody else, on a guest: what the things of this computer find there.
class FollowedCharacter
{
public:
    FollowedCharacter(physics::PhysicsWorld& world, const physics::CharacterDesc& desc) : m_body(world, desc)
    {
    }
    void place(const math::Vec3& feet, f32 height);

private:
    physics::Character m_body;
};

} // namespace kay::game

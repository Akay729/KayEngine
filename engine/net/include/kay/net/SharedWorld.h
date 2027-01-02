// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/net/BitStream.h"
#include "kay/net/Session.h"
#include "kay/net/SharedTypes.h"
#include "kay/scene/World.h"

namespace kay::net
{

// The world of the host, as its guests see it. Each guest is sent what has changed since the last state it
// says it has: a packet that is lost is not sent again, for the next one holds what was in it too.
//
//     WorldHost shared(session, world, types);
//     shared.shareFromStart(levelEntities); // what every computer has made by itself, before it changes
//     const SharedId ball = shared.share(ballEntity); // the guests make it
//     // at each frame:
//     session.update(seconds);
//     while (const SessionEvent* event = session.next()) { shared.take(*event); ... }
//     ... // the steps of the game
//     shared.update(seconds);
//     session.flush();
//
// An entity that is destroyed is destroyed for the guests too. The session, the world and the types must
// outlive this object, which leaves the entities where they are, no longer Shared. One thread at a time, and
// never during a query of the world.
class WorldHost
{
public:
    struct Desc
    {
        u32 sendsPerSecond = 30;
        // To each guest, for the world alone. When it is not enough, first go the things near the guest's
        // viewpoint and those that have waited the longest.
        u32 bytesPerSecond = 64 * 1024;
    };
    struct Statistics
    {
        u32 entities = 0;        // shared, alive
        u32 changed = 0;         // in the last look at the world
        u32 waiting = 0;         // entities that did not fit in the last send, for the guest with the most
        u32 bytesPerSecond = 0;  // to all the guests
        f32 milliseconds = 0.0f; // of the last look and send
    };

    WorldHost(Session& session, scene::World& world, SharedTypes& types, const Desc& desc);
    WorldHost(Session& session, scene::World& world, SharedTypes& types)
        : WorldHost(session, world, types, Desc{})
    {
    }
    ~WorldHost();
    WorldHost(const WorldHost&) = delete;
    WorldHost& operator=(const WorldHost&) = delete;

    // The entities that the guests have already, from the same level, in the same order on every computer.
    // Once, before any share. An entity that is not there any more has been destroyed since.
    enum class Start : u8
    {
        AsLoaded, // the guests have them as they are now: only what changes from here on is sent
        Changed,  // the game has gone on since: each guest is sent all of them
    };
    void shareFromStart(std::span<const scene::Entity> entities, Start start = Start::AsLoaded);
    // Its components of the shared types, its parent when that is shared too, and its end.
    SharedId share(scene::Entity entity);

    // Every event of the session passes here. True when it was for the world alone.
    bool take(const SessionEvent& event);
    // After the steps of a frame: looks at what has changed and sends it, when it is time. `moment` is that
    // of the game, such as the number of its steps, for the guests to know how far apart two states are
    // (SharedTypes::moment).
    void update(f64 seconds, u32 moment = 0);

    // Where that player looks from: each of those who share a screen has its own. Nothing happens for who is
    // not on a guest.
    void setViewpoint(PlayerId player, const math::Vec3& position);

    [[nodiscard]] const Statistics& statistics() const { return m_statistics; }

private:
    // An entity, and when each of its fields has changed.
    struct Replica
    {
        scene::Entity entity;
        u32 id = 0; // 0: this place is free
        u32 parent = 0;
        u64 types = 0;        // one bit for each that it has
        u32 typesChanged = 0; // all in ticks
        u32 parentChanged = 0;
        u32 changed = 0; // the last of all of these
        u32 created = 0;
        u32 destroyed = 0; // 0 while it is alive
        bool fromStart = false;
        math::Vec3 position{0.0f};
        bool hasPosition = false;
    };
    struct Field
    {
        u64 print = 0; // the value as it travels, or its hash
        u32 changed = 0;
    };
    // What a guest knows of a replica.
    struct Known
    {
        u32 confirmed = 0; // the tick of the last state that it has
        u32 sent = 0;      // that of the last one on its way, 0 when there is none
        f32 waiting = 0.0f;
        bool everSent = false;
    };
    struct Packet
    {
        u32 tick = 0; // 0: free
        u16 sequence = 0;
        bool lost = false;
        std::vector<std::pair<u32, u32>> replicas = {}; // place, id
    };
    static constexpr u32 kPackets = 128;
    struct Guest
    {
        PeerId peer = PeerId::None;
        std::vector<Known> known = {}; // by place
        std::array<Packet, kPackets> packets = {};
        u32 entered = 0;  // the tick of the first send to it
        u16 sequence = 0; // of the next packet
        u16 newest = 0;   // the last that it has received
        bool anyReceived = false;
        bool complete = false;
        f64 budget = 0.0; // bytes
        std::vector<std::pair<PlayerId, math::Vec3>> viewpoints = {};
    };

    void look();
    void lookAt(Replica& replica, u32 place, u32 tick);
    void sendTo(Guest& guest, u32 moment);
    void writeReplica(BitWriter& writer, const Replica& replica, u32 place, u32 since);
    [[nodiscard]] bool takeConfirmation(Guest& guest, BitReader& reader);
    void lose(Guest& guest, Packet& packet);
    // True when something of that replica has changed since the last state that the guest is known to have.
    [[nodiscard]] bool isBehind(const Guest& guest, u32 place) const;
    [[nodiscard]] u64 printOf(const FieldInfo& field, const void* value);
    [[nodiscard]] u32 addReplica(scene::Entity entity, bool fromStart);
    void free(u32 place);
    // How much a guest wants that replica at each send: 1 is a lot.
    [[nodiscard]] static f32 urgency(const Guest& guest, const Replica& replica);

    Session* m_session;
    scene::World* m_world;
    SharedTypes* m_types;
    Desc m_desc;
    u32 m_tick = 1;
    f64 m_toNextSend = 0.0;
    u32 m_lastId = 0;
    u32 m_fieldCount = 0;            // of all the types
    std::vector<u32> m_firstField;   // of each type
    std::vector<Replica> m_replicas; // by place
    std::vector<Field> m_fields;     // m_fieldCount for each place
    std::vector<u32> m_freePlaces;
    std::vector<Guest> m_guests;
    std::vector<std::pair<f32, u32>> m_order; // of a send: how urgent, which place
    std::vector<std::byte> m_bytes;
    std::vector<std::byte> m_fieldBytes;
    Statistics m_statistics;
    f64 m_statisticsTime = 0.0;
    u64 m_statisticsBytes = 0;
};

// The same world on a guest: what the host shares appears, changes and disappears in it.
//
//     WorldGuest shared(session, world, types);
//     shared.shareFromStart(levelEntities); // as on the host
//     // at each frame:
//     session.update(seconds);
//     while (const SessionEvent* event = session.next()) { shared.take(*event); ... }
//     shared.update(seconds);
//     session.flush();
//
// The host decides: what this computer changes of the shared components is changed back as soon as the host
// changes them. What it leaves, it leaves as WorldHost does.
class WorldGuest
{
public:
    WorldGuest(Session& session, scene::World& world, SharedTypes& types);
    ~WorldGuest();
    WorldGuest(const WorldGuest&) = delete;
    WorldGuest& operator=(const WorldGuest&) = delete;

    void shareFromStart(std::span<const scene::Entity> entities);
    // True when the event was for the world alone.
    bool take(const SessionEvent& event);
    // Of the state that the last take has read: nothing when it was something else.
    [[nodiscard]] std::optional<u32> takenMoment() const { return m_takenMoment; }
    // Tells the host what has arrived.
    void update(f64 seconds);

    // Invalid when it is not there, or not yet.
    [[nodiscard]] scene::Entity entityOf(SharedId id) const;
    // All that the host had when this computer entered has arrived: until then, something may be missing.
    [[nodiscard]] bool isComplete() const { return m_complete; }

private:
    struct Replica
    {
        scene::Entity entity;
        u32 place = 0; // in SharedType::received
        u32 tick = 0;  // of the state that it has
        u32 parent = 0;
        bool parentMissing = false; // the host has told of a parent that is not here yet
        bool destroyed = false;
    };

    [[nodiscard]] bool takePacket(BitReader& reader);
    [[nodiscard]] bool takeReplica(BitReader& reader, u32 tick);
    void destroy(Replica& replica, u32 tick, u32 id);
    void findParents();

    Session* m_session;
    scene::World* m_world;
    SharedTypes* m_types;
    std::unordered_map<u32, Replica> m_replicas; // by id
    std::vector<u32> m_freePlaces;
    u32 m_placeCount = 0;
    u32 m_missingParents = 0;
    struct Ended
    {
        u32 id = 0;
        u32 tick = 0;
    };
    std::vector<Ended> m_ended; // kept until no packet can speak of them any more
    u32 m_newestTick = 0;
    u16 m_newest = 0;   // sequence
    u64 m_received = 0; // one bit for each of the 64 before it
    bool m_anyReceived = false;
    bool m_toConfirm = false;
    bool m_complete = false;
    std::optional<u32> m_takenMoment;
    std::vector<std::byte> m_bytes;
};

} // namespace kay::net

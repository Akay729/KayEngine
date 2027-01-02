// SPDX-License-Identifier: MIT
#include "kay/net/SharedWorld.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Hash.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/net/ValueCodec.h"
#include "kay/scene/Components.h"

namespace kay::net
{

namespace
{

constexpr Channel kWorldChannel{kFirstEngineChannel};

// Of a message: one that the networks carry in one piece.
constexpr usize kPacketBytes = 1100;
constexpr usize kSmallestPacketBytes = 200;
// A packet is lost when this many later ones have arrived before it.
constexpr u16 kLateBy = 3;
constexpr u32 kMaxEntities = 1u << 16; // that a host can make a guest create
// How long an entity that has ended is remembered: by then no packet of when it was there is on its way.
constexpr u32 kEndedTicks = 600;

// What the host sends first: the nearer, the more.
f32 urgencyAt(f32 distance)
{
    constexpr f32 kHalfWay = 8.0f;
    return 0.05f + 1.0f / (1.0f + (distance * distance) / (kHalfWay * kHalfWay));
}

bool isLater(u16 a, u16 b)
{
    return static_cast<i16>(static_cast<u16>(a - b)) > 0;
}

void registerShared(scene::World& world)
{
    if (!world.isRegistered<Shared>())
    {
        world.registerComponent<Shared>("Shared");
    }
}

} // namespace

WorldHost::WorldHost(Session& session, scene::World& world, SharedTypes& types, const Desc& desc)
    : m_session(&session), m_world(&world), m_types(&types), m_desc(desc)
{
    KAY_ASSERT_MSG(desc.sendsPerSecond > 0 && desc.bytesPerSecond > 0, "A world that is never sent");
    registerShared(world);
    for (const std::unique_ptr<SharedType>& type : types.types())
    {
        m_firstField.push_back(m_fieldCount);
        m_fieldCount += static_cast<u32>(type->fields().size());
    }
    for (const PeerId peer : session.peers())
    {
        m_guests.emplace_back().peer = peer;
    }
}

WorldHost::~WorldHost()
{
    for (const Replica& replica : m_replicas)
    {
        if (m_world->isAlive(replica.entity))
        {
            m_world->remove<Shared>(replica.entity);
        }
    }
}

void WorldHost::shareFromStart(std::span<const scene::Entity> entities, Start start)
{
    KAY_ASSERT_MSG(m_replicas.empty(), "What is there from the start comes before the rest");
    for (const scene::Entity entity : entities)
    {
        const u32 place = addReplica(entity, true);
        // What changes after 0 is news for everybody.
        if (m_world->isAlive(entity))
        {
            lookAt(m_replicas[place], place, start == Start::AsLoaded ? 0 : m_tick);
        }
    }
}

SharedId WorldHost::share(scene::Entity entity)
{
    if (const Shared* const already = m_world->get<Shared>(entity))
    {
        return already->id;
    }
    KAY_ASSERT_MSG(m_world->isAlive(entity), "An entity that is not there cannot be shared");
    return {m_replicas[addReplica(entity, false)].id};
}

u32 WorldHost::addReplica(scene::Entity entity, bool fromStart)
{
    u32 place = static_cast<u32>(m_replicas.size());
    if (!m_freePlaces.empty())
    {
        place = m_freePlaces.back();
        m_freePlaces.pop_back();
    }
    else
    {
        KAY_ASSERT_MSG(m_replicas.size() < kMaxEntities, "More than {} shared entities", kMaxEntities);
        m_replicas.emplace_back();
        m_fields.resize(m_fields.size() + m_fieldCount);
        for (Guest& guest : m_guests)
        {
            guest.known.resize(m_replicas.size());
        }
    }
    Replica& replica = m_replicas[place];
    replica = {};
    replica.entity = entity;
    replica.id = ++m_lastId;
    replica.created = m_tick;
    replica.fromStart = fromStart;
    std::fill_n(m_fields.begin() + usize{place} * m_fieldCount, m_fieldCount, Field{});
    if (m_world->isAlive(entity))
    {
        m_world->add(entity, Shared{{replica.id}});
    }
    return place;
}

void WorldHost::free(u32 place)
{
    m_replicas[place] = {};
    m_freePlaces.push_back(place);
    for (Guest& guest : m_guests)
    {
        guest.known[place] = {};
    }
}

void WorldHost::setViewpoint(PlayerId id, const math::Vec3& position)
{
    const Player* const player = m_session->player(id);
    const auto guest =
        player != nullptr ? std::ranges::find(m_guests, player->peer, &Guest::peer) : m_guests.end();
    if (guest == m_guests.end())
    {
        return;
    }
    const auto viewpoint = std::ranges::find(guest->viewpoints, id, &std::pair<PlayerId, math::Vec3>::first);
    if (viewpoint != guest->viewpoints.end())
    {
        viewpoint->second = position;
    }
    else
    {
        guest->viewpoints.emplace_back(id, position);
    }
}

f32 WorldHost::urgency(const Guest& guest, const Replica& replica)
{
    if (guest.viewpoints.empty() || !replica.hasPosition)
    {
        return 1.0f;
    }
    f32 most = 0.0f;
    for (const auto& [player, position] : guest.viewpoints)
    {
        most = std::max(most, urgencyAt(glm::length(position - replica.position)));
    }
    return most;
}

bool WorldHost::take(const SessionEvent& event)
{
    if (event.kind == SessionEvent::Kind::PeerEntered)
    {
        Guest& guest = m_guests.emplace_back();
        guest.peer = event.peer;
        guest.known.resize(m_replicas.size());
        return false;
    }
    if (event.kind == SessionEvent::Kind::PeerLeft)
    {
        std::erase_if(m_guests, [&event](const Guest& guest) { return guest.peer == event.peer; });
        return false;
    }
    if (event.kind != SessionEvent::Kind::Message || event.channel != kWorldChannel)
    {
        return false;
    }
    const auto guest = std::ranges::find(m_guests, event.peer, &Guest::peer);
    BitReader reader(event.bytes);
    if (guest != m_guests.end() && !takeConfirmation(*guest, reader))
    {
        logWarn("A guest has sent something that is not about the shared world: it is put out");
        m_session->remove(event.peer, "its messages are not understood");
    }
    return true;
}

bool WorldHost::takeConfirmation(Guest& guest, BitReader& reader)
{
    const auto newest = static_cast<u16>(reader.bits(16));
    const u64 before = reader.bits(64);
    // One of a packet that has not left yet.
    if (!reader.isDone() || isLater(newest, static_cast<u16>(guest.sequence - 1)))
    {
        return false;
    }
    if (guest.anyReceived && !isLater(newest, guest.newest) && newest != guest.newest)
    {
        return true; // it says less than one that came before it
    }
    guest.anyReceived = true;
    guest.newest = newest;
    for (u16 age = 0; age < kPackets; ++age)
    {
        const auto sequence = static_cast<u16>(newest - age);
        Packet& packet = guest.packets[sequence % kPackets];
        if (packet.tick == 0 || packet.sequence != sequence)
        {
            continue;
        }
        if (age == 0 || (age <= 64 && ((before >> (age - 1)) & 1) != 0))
        {
            for (const auto& [place, id] : packet.replicas)
            {
                if (m_replicas[place].id == id)
                {
                    Known& known = guest.known[place];
                    known.confirmed = std::max(known.confirmed, packet.tick);
                    known.sent = known.sent == packet.tick ? 0 : known.sent;
                }
            }
            packet.tick = 0;
        }
        else if (age >= kLateBy)
        {
            lose(guest, packet); // one that is only late may still be confirmed
        }
    }
    return true;
}

void WorldHost::lose(Guest& guest, Packet& packet)
{
    if (packet.tick == 0 || std::exchange(packet.lost, true))
    {
        return;
    }
    for (const auto& [place, id] : packet.replicas)
    {
        Known& known = guest.known[place];
        if (m_replicas[place].id == id && known.sent == packet.tick)
        {
            known.sent = 0; // what was in it goes with the next
        }
    }
}

void WorldHost::update(f64 seconds, u32 moment)
{
    m_statisticsTime += seconds;
    if (m_statisticsTime >= 1.0)
    {
        m_statistics.bytesPerSecond =
            static_cast<u32>(static_cast<f64>(m_statisticsBytes) / m_statisticsTime);
        m_statisticsTime = 0.0;
        m_statisticsBytes = 0;
    }
    const f64 interval = 1.0 / static_cast<f64>(m_desc.sendsPerSecond);
    m_toNextSend -= seconds;
    // A tenth of a send early is better than a whole frame late.
    if (m_toNextSend > interval * 0.1)
    {
        return;
    }
    m_toNextSend = std::max(m_toNextSend + interval, 0.0); // those missed are not made up for
    const Stopwatch stopwatch;
    look();
    m_statistics.waiting = 0;
    for (Guest& guest : m_guests)
    {
        sendTo(guest, moment);
    }
    m_tick += 1;
    m_statistics.milliseconds = static_cast<f32>(stopwatch.elapsedMilliseconds());
}

u64 WorldHost::printOf(const FieldInfo& field, const void* value)
{
    BitWriter writer(m_fieldBytes);
    writeValue(writer, field.type(), fieldAddress(field, value), field.meta);
    const std::span<const std::byte> bytes = writer.finish();
    u64 print = 0;
    if (bytes.size() > sizeof(print))
    {
        return hash64(bytes);
    }
    std::ranges::copy(bytes, std::as_writable_bytes(std::span(&print, 1)).begin());
    return print;
}

void WorldHost::look()
{
    m_statistics.entities = 0;
    m_statistics.changed = 0;
    for (u32 place = 0; place < m_replicas.size(); ++place)
    {
        Replica& replica = m_replicas[place];
        if (replica.id == 0)
        {
            continue;
        }
        if (replica.destroyed == 0 && m_world->isAlive(replica.entity))
        {
            m_statistics.entities += 1;
            // Who plays alone pays for nothing: what has changed meanwhile is found when somebody enters.
            if (m_guests.empty())
            {
                continue;
            }
            lookAt(replica, place, m_tick);
            m_statistics.changed += replica.changed == m_tick ? 1u : 0u;
            continue;
        }
        if (replica.destroyed == 0)
        {
            replica.destroyed = m_tick;
            replica.changed = m_tick;
        }
        // Once everybody knows, its place is free. One that was there from the start must be remembered: who
        // enters later still has it.
        const bool isKnown =
            std::ranges::all_of(m_guests, [&](const Guest& guest) { return !isBehind(guest, place); });
        if (!replica.fromStart && isKnown)
        {
            free(place);
        }
    }
}

void WorldHost::lookAt(Replica& replica, u32 place, u32 tick)
{
    u64 types = 0;
    bool anyChange = false;
    const std::span<const std::unique_ptr<SharedType>> shared = m_types->types();
    for (usize t = 0; t < shared.size(); ++t)
    {
        const void* const value = shared[t]->read(*m_world, replica.entity);
        if (value == nullptr)
        {
            continue;
        }
        const u64 bit = u64{1} << t;
        types |= bit;
        const bool isNew = (replica.types & bit) == 0;
        Field* field = &m_fields[usize{place} * m_fieldCount + m_firstField[t]];
        for (const FieldInfo* const info : shared[t]->fields())
        {
            const u64 print = printOf(*info, value);
            if (isNew || print != field->print)
            {
                field->print = print;
                field->changed = tick;
                anyChange = true;
            }
            ++field;
        }
    }
    if (types != replica.types)
    {
        replica.types = types;
        replica.typesChanged = tick;
        anyChange = true;
    }
    const Shared* const parent = m_world->get<Shared>(m_world->parent(replica.entity));
    const u32 parentId = parent != nullptr ? parent->id.number : 0;
    if (parentId != replica.parent)
    {
        replica.parent = parentId;
        replica.parentChanged = tick;
        anyChange = true;
    }
    // A new one without anything is news too.
    if (anyChange || (replica.changed == 0 && !replica.fromStart))
    {
        replica.changed = tick;
    }
    if (m_world->isRegistered<scene::WorldTransform>())
    {
        const scene::WorldTransform* const transform = m_world->get<scene::WorldTransform>(replica.entity);
        replica.hasPosition = transform != nullptr;
        replica.position = transform != nullptr ? math::Vec3(transform->matrix()[3]) : math::Vec3(0.0f);
    }
}

bool WorldHost::isBehind(const Guest& guest, u32 place) const
{
    const Replica& replica = m_replicas[place];
    const Known& known = guest.known[place];
    if (replica.id == 0 || replica.changed <= known.confirmed)
    {
        return false;
    }
    // One that has ended before this guest has ever heard of it is no news.
    return replica.destroyed == 0 || replica.fromStart || known.everSent;
}

void WorldHost::sendTo(Guest& guest, u32 moment)
{
    const f64 share = static_cast<f64>(m_desc.bytesPerSecond) / static_cast<f64>(m_desc.sendsPerSecond);
    guest.budget = std::min(guest.budget + share, 2.0 * share);
    // For how long what has been sent is waited for, before it is sent again.
    const f64 ping = static_cast<f64>(m_session->pingMilliseconds(guest.peer)) * 1e-3;
    const u32 patience = 3 + static_cast<u32>(ping * 1.5 * static_cast<f64>(m_desc.sendsPerSecond));

    m_order.clear();
    if (guest.entered == 0)
    {
        guest.entered = m_tick;
    }
    bool anyMissing = false;
    for (u32 place = 0; place < m_replicas.size(); ++place)
    {
        if (!isBehind(guest, place))
        {
            continue;
        }
        const Replica& replica = m_replicas[place];
        Known& known = guest.known[place];
        anyMissing = anyMissing || (known.confirmed == 0 && replica.created <= guest.entered);
        if (known.sent != 0 && known.sent >= replica.changed && m_tick - known.sent < patience)
        {
            continue; // on its way
        }
        known.waiting += urgency(guest, replica);
        m_order.emplace_back(known.waiting, place);
    }
    if (!anyMissing && !guest.complete)
    {
        m_bytes.assign(1, std::byte{0}); // not a state: that all has arrived
        guest.complete =
            m_session->send(guest.peer, kWorldChannel, Delivery::Reliable, Lane::Urgent, m_bytes);
    }
    std::ranges::sort(m_order, [](const auto& a, const auto& b)
                      { return a.first != b.first ? a.first > b.first : a.second < b.second; });

    usize next = 0;
    while (next < m_order.size() && guest.budget > 0.0)
    {
        const u16 sequence = guest.sequence;
        Packet& packet = guest.packets[sequence % kPackets];
        lose(guest, packet); // the one that had this place, if nobody has confirmed it
        packet.tick = m_tick;
        packet.sequence = sequence;
        packet.lost = false;
        packet.replicas.clear();

        const usize limit = std::clamp(static_cast<usize>(guest.budget), kSmallestPacketBytes, kPacketBytes);
        BitWriter writer(m_bytes);
        writer.boolean(true);
        writer.bits(sequence, 16);
        writer.bits(m_tick, 32);
        writer.bits(moment, 32);
        while (next < m_order.size())
        {
            const u32 place = m_order[next].second;
            const usize mark = writer.bitCount();
            writer.boolean(true);
            writeReplica(writer, m_replicas[place], place, guest.known[place].confirmed);
            // One that is too long by itself goes alone, in pieces that only arrive together.
            if (writer.bitCount() >= limit * 8 && !packet.replicas.empty())
            {
                writer.rewind(mark);
                break;
            }
            packet.replicas.emplace_back(place, m_replicas[place].id);
            ++next;
        }
        writer.boolean(false);
        const std::span<const std::byte> bytes = writer.finish();
        if (!m_session->send(guest.peer, kWorldChannel, Delivery::Unreliable, Lane::Urgent, bytes))
        {
            packet.tick = 0;
            break;
        }
        guest.sequence = static_cast<u16>(sequence + 1);
        guest.budget -= static_cast<f64>(bytes.size());
        m_statisticsBytes += bytes.size();
        for (const auto& [place, id] : packet.replicas)
        {
            Known& known = guest.known[place];
            known.sent = m_tick;
            known.everSent = true;
            known.waiting = 0.0f;
        }
    }
    m_statistics.waiting = std::max(m_statistics.waiting, static_cast<u32>(m_order.size() - next));
}

void WorldHost::writeReplica(BitWriter& writer, const Replica& replica, u32 place, u32 since)
{
    writer.number(replica.id);
    writer.boolean(replica.destroyed != 0);
    if (replica.destroyed != 0)
    {
        return;
    }
    const auto isNews = [since](u32 changed)
    {
        return changed > since;
    };
    writer.boolean(isNews(replica.parentChanged));
    if (isNews(replica.parentChanged))
    {
        writer.number(replica.parent);
    }
    const std::span<const std::unique_ptr<SharedType>> shared = m_types->types();
    writer.boolean(isNews(replica.typesChanged));
    if (isNews(replica.typesChanged))
    {
        writer.bits(replica.types, static_cast<u32>(shared.size()));
    }
    for (usize t = 0; t < shared.size(); ++t)
    {
        const std::span<const FieldInfo* const> infos = shared[t]->fields();
        const Field* const fields = &m_fields[usize{place} * m_fieldCount + m_firstField[t]];
        u64 news = 0;
        if (((replica.types >> t) & 1) != 0)
        {
            for (usize f = 0; f < infos.size(); ++f)
            {
                news |= u64{isNews(fields[f].changed) ? 1u : 0u} << f;
            }
        }
        writer.boolean(news != 0);
        if (news == 0)
        {
            continue;
        }
        if (infos.size() > 1)
        {
            writer.bits(news, static_cast<u32>(infos.size()));
        }
        const void* const value = shared[t]->read(*m_world, replica.entity);
        KAY_ASSERT(value != nullptr);
        for (usize f = 0; f < infos.size(); ++f)
        {
            if (((news >> f) & 1) != 0)
            {
                writeValue(writer, infos[f]->type(), fieldAddress(*infos[f], value), infos[f]->meta);
            }
        }
    }
}

WorldGuest::WorldGuest(Session& session, scene::World& world, SharedTypes& types)
    : m_session(&session), m_world(&world), m_types(&types)
{
    registerShared(world);
}

WorldGuest::~WorldGuest()
{
    for (const auto& [id, replica] : m_replicas)
    {
        if (m_world->isAlive(replica.entity))
        {
            m_world->remove<Shared>(replica.entity);
        }
    }
}

void WorldGuest::shareFromStart(std::span<const scene::Entity> entities)
{
    KAY_ASSERT_MSG(m_replicas.empty(), "What is there from the start comes before the rest");
    for (const scene::Entity entity : entities)
    {
        KAY_ASSERT_MSG(m_world->isAlive(entity), "An entity that is not there cannot be shared");
        const u32 id = static_cast<u32>(m_replicas.size()) + 1;
        Replica& replica = m_replicas[id];
        replica.entity = entity;
        replica.place = m_placeCount++;
        m_world->add(entity, Shared{{id}});
        for (const std::unique_ptr<SharedType>& type : m_types->types())
        {
            if (const void* const value = type->read(*m_world, entity))
            {
                copyValue(type->info(), type->received(replica.place), value);
            }
        }
    }
}

scene::Entity WorldGuest::entityOf(SharedId id) const
{
    const auto found = m_replicas.find(id.number);
    return found != m_replicas.end() && m_world->isAlive(found->second.entity) ? found->second.entity
                                                                               : scene::Entity{};
}

bool WorldGuest::take(const SessionEvent& event)
{
    m_takenMoment.reset();
    if (event.kind != SessionEvent::Kind::Message || event.channel != kWorldChannel)
    {
        return false;
    }
    BitReader reader(event.bytes);
    if (reader.boolean())
    {
        if (!takePacket(reader))
        {
            logWarn("The host has sent a state of the world that is not understood");
        }
    }
    else if (reader.isDone())
    {
        m_complete = true;
    }
    return true;
}

bool WorldGuest::takePacket(BitReader& reader)
{
    const auto sequence = static_cast<u16>(reader.bits(16));
    const auto tick = static_cast<u32>(reader.bits(32));
    const auto moment = static_cast<u32>(reader.bits(32));
    m_types->setMoment(moment);
    while (reader.boolean())
    {
        if (!takeReplica(reader, tick))
        {
            return false;
        }
    }
    if (!reader.isDone())
    {
        return false;
    }
    m_newestTick = std::max(m_newestTick, tick);
    m_takenMoment = moment;
    findParents();

    if (!m_anyReceived || isLater(sequence, m_newest))
    {
        const u32 ahead = m_anyReceived ? static_cast<u16>(sequence - m_newest) : 0u;
        m_received = ahead == 0    ? 0
                     : ahead < 64  ? (m_received << ahead) | (u64{1} << (ahead - 1))
                     : ahead == 64 ? u64{1} << 63
                                   : 0;
        m_newest = sequence;
        m_anyReceived = true;
    }
    else if (const u32 behind = static_cast<u16>(m_newest - sequence); behind >= 1 && behind <= 64)
    {
        m_received |= u64{1} << (behind - 1);
    }
    m_toConfirm = true;
    return true;
}

bool WorldGuest::takeReplica(BitReader& reader, u32 tick)
{
    const u64 number = reader.number();
    const bool isEnd = reader.boolean();
    if (reader.hasFailed() || number == 0 || number > ~u32{0})
    {
        return false;
    }
    const auto id = static_cast<u32>(number);
    auto found = m_replicas.find(id);
    if (found == m_replicas.end())
    {
        if (m_replicas.size() >= 2 * usize{kMaxEntities})
        {
            return false;
        }
        found = m_replicas.emplace(id, Replica{}).first;
        Replica& added = found->second;
        if (!isEnd)
        {
            added.place = m_placeCount;
            if (m_freePlaces.empty())
            {
                m_placeCount += 1;
            }
            else
            {
                added.place = m_freePlaces.back();
                m_freePlaces.pop_back();
            }
            added.entity = m_world->create();
            m_world->add(added.entity, Shared{{id}});
        }
        else
        {
            added.destroyed = true; // what is still on its way about it must not make it
            added.tick = tick;
            m_ended.push_back({.id = id, .tick = tick});
        }
    }
    Replica& replica = found->second;
    const bool isNews = tick > replica.tick && !replica.destroyed;
    if (isEnd)
    {
        if (isNews)
        {
            destroy(replica, tick, id);
        }
        return true;
    }
    // Destroyed here, with its parent, or by mistake: it is read all the same.
    const bool applies = isNews && m_world->isAlive(replica.entity);

    if (reader.boolean())
    {
        const u64 parent = reader.number();
        if (applies && parent <= ~u32{0})
        {
            replica.parent = static_cast<u32>(parent);
            m_missingParents += replica.parentMissing ? 0u : 1u;
            replica.parentMissing = true;
        }
    }
    const std::span<const std::unique_ptr<SharedType>> shared = m_types->types();
    if (reader.boolean())
    {
        const u64 types = reader.bits(static_cast<u32>(shared.size()));
        for (usize t = 0; t < shared.size() && applies && !reader.hasFailed(); ++t)
        {
            if (((types >> t) & 1) == 0)
            {
                shared[t]->remove(*m_world, replica.entity);
                shared[t]->resetReceived(replica.place);
            }
        }
    }
    for (const std::unique_ptr<SharedType>& type : shared)
    {
        if (!reader.boolean())
        {
            continue;
        }
        const std::span<const FieldInfo* const> infos = type->fields();
        const u64 news = infos.size() > 1 ? reader.bits(static_cast<u32>(infos.size())) : 1;
        void* const value = applies ? type->received(replica.place) : type->scratch();
        for (usize f = 0; f < infos.size(); ++f)
        {
            if (((news >> f) & 1) != 0)
            {
                readValue(reader, infos[f]->type(), fieldAddress(*infos[f], value), infos[f]->meta);
            }
        }
        if (reader.hasFailed())
        {
            return false;
        }
        if (applies)
        {
            type->write(*m_world, replica.entity, value);
        }
    }
    if (applies)
    {
        replica.tick = tick;
    }
    return !reader.hasFailed();
}

void WorldGuest::destroy(Replica& replica, u32 tick, u32 id)
{
    m_world->destroy(replica.entity);
    for (const std::unique_ptr<SharedType>& type : m_types->types())
    {
        type->resetReceived(replica.place);
    }
    m_freePlaces.push_back(replica.place);
    m_missingParents -= replica.parentMissing ? 1u : 0u;
    replica = {};
    replica.tick = tick;
    replica.destroyed = true;
    m_ended.push_back({.id = id, .tick = tick});
}

void WorldGuest::findParents()
{
    if (m_missingParents == 0)
    {
        return;
    }
    for (auto& [id, replica] : m_replicas)
    {
        if (!replica.parentMissing)
        {
            continue;
        }
        const scene::Entity parent = entityOf({replica.parent});
        if (!m_world->isAlive(replica.entity) || (replica.parent != 0 && !parent.isValid()))
        {
            continue;
        }
        // Nothing good comes from a host that says that something depends on itself.
        bool isCircle = false;
        for (scene::Entity above = parent; above.isValid(); above = m_world->parent(above))
        {
            isCircle = isCircle || above == replica.entity;
        }
        if (!isCircle)
        {
            m_world->setParent(replica.entity, parent);
        }
        replica.parentMissing = false;
        m_missingParents -= 1;
    }
}

void WorldGuest::update(f64 /*seconds*/)
{
    if (std::exchange(m_toConfirm, false))
    {
        BitWriter writer(m_bytes);
        writer.bits(m_newest, 16);
        writer.bits(m_received, 64);
        m_session->send(PeerId::Host, kWorldChannel, Delivery::Unreliable, Lane::Urgent, writer.finish());
    }
    const auto old = std::ranges::find_if(m_ended, [this](const Ended& ended)
                                          { return ended.tick + kEndedTicks >= m_newestTick; });
    for (auto ended = m_ended.begin(); ended != old; ++ended)
    {
        m_replicas.erase(ended->id);
    }
    m_ended.erase(m_ended.begin(), old);
}

} // namespace kay::net

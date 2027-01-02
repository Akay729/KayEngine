// SPDX-License-Identifier: MIT
#include "kay/net/Session.h"

#include <algorithm>
#include <format>
#include <limits>
#include <utility>

#include "Text.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/net/BitStream.h"

namespace kay::net
{

// The first byte of every message. From kFirstChannel on, the message is of the game.
enum class Session::Message : u8
{
    Hello,          // guest: what it plays, and its players
    Welcome,        // host: the session, the places of those players, and who is in already
    Ready,          // guest: it has read the Welcome, and is in
    PlayersEntered, // host, to the others
    PlayersLeft,    // host, to the others
    Pings,          // host: of every computer
    Heartbeat,      // anyone who has nothing else to say
};

namespace
{

constexpr u32 kFirstChannel = 16;
static_assert(kFirstChannel + kMaxChannels <= 256);

// At the start of a Hello, and the only part of it that never changes: a host tells by it a guest of another
// version of the engine from a program that is not a game at all.
constexpr u32 kMagic = 0x3159414b; // "KAY1"
constexpr u32 kProtocol = 1;       // raise it when a message of this file, or of what is built on it, changes

constexpr f64 kHeartbeatSeconds = 0.2;
constexpr f64 kPingsSeconds = 1.0;
constexpr f64 kGreetingSeconds = 5.0; // for a guest to say who it is
constexpr f64 kLongestStep = 0.25;    // of the time of a session
constexpr u32 kMaxGreeting = 16;      // guests that have not said who they are yet

constexpr i64 kPingMax = 4095; // ms

bool hasSlot(const std::vector<Player>& players, u8 slot)
{
    return std::ranges::any_of(players, [slot](const Player& player) { return player.slot == slot; });
}

bool hasName(const std::vector<Player>& players, std::string_view name)
{
    return std::ranges::any_of(players, [name](const Player& player) { return player.name == name; });
}

u16 toCode(EndReason reason)
{
    return static_cast<u16>(reason);
}

EndReason fromCode(u16 code)
{
    return code <= static_cast<u16>(EndReason::Failed) ? static_cast<EndReason>(code) : EndReason::Failed;
}

// The end of a connection, as the transport tells it.
EndReason reasonOf(const TransportEvent& event)
{
    switch (event.reason)
    {
        case DisconnectReason::Closed:
            return fromCode(event.code);
        case DisconnectReason::TimedOut:
            return EndReason::TimedOut;
        case DisconnectReason::Failed:
            break;
    }
    return EndReason::Failed;
}

void write(BitWriter& writer, const Player& player)
{
    writer.bits(static_cast<u16>(player.id), 16);
    writer.bits(static_cast<u16>(player.peer), 16);
    writer.ranged(player.slot, 0, kMaxPlayers - 1);
    writer.text(player.name);
}

void writePlayers(BitWriter& writer, std::span<const Player> players)
{
    writer.ranged(static_cast<i64>(players.size()), 0, kMaxPlayers);
    for (const Player& player : players)
    {
        write(writer, player);
    }
}

Player readPlayer(BitReader& reader)
{
    Player player;
    player.id = static_cast<PlayerId>(reader.bits(16));
    player.peer = static_cast<PeerId>(reader.bits(16));
    player.slot = static_cast<u8>(reader.ranged(0, kMaxPlayers - 1));
    player.name = cleanPlayerName(reader.text());
    if (player.id == PlayerId::None || player.peer == PeerId::None)
    {
        reader.fail();
    }
    return player;
}

std::vector<Player> readPlayers(BitReader& reader)
{
    std::vector<Player> players(static_cast<usize>(reader.ranged(0, kMaxPlayers)));
    std::ranges::generate(players, [&reader] { return readPlayer(reader); });
    return players;
}

} // namespace

std::string cleanPlayerName(std::string_view name)
{
    return cleanText(name, kMaxNameLetters);
}

std::string_view toString(EndReason reason)
{
    switch (reason)
    {
        case EndReason::Left:
            return "left";
        case EndReason::HostLeft:
            return "the host has left";
        case EndReason::Removed:
            return "removed by the host";
        case EndReason::TimedOut:
            return "no longer answers";
        case EndReason::Unreachable:
            return "nobody answers at that address";
        case EndReason::Full:
            return "the game is full";
        case EndReason::Closed:
            return "the host lets nobody else in";
        case EndReason::OtherVersion:
            return "the host plays another version";
        case EndReason::OtherContent:
            return "the host has other files of the game";
        case EndReason::Failed:
            break;
    }
    return "the connection has failed";
}

Session::Session(std::unique_ptr<Transport> transport, SessionDesc desc)
    : m_transport(std::move(transport)), m_desc(std::move(desc))
{
    KAY_ASSERT_MSG(m_transport != nullptr, "A session wants a transport");
    KAY_ASSERT_MSG(m_desc.maxPlayers >= 1 && m_desc.maxPlayers <= kMaxPlayers, "A session of {} players",
                   m_desc.maxPlayers);
    KAY_ASSERT_MSG(!m_desc.players.empty() && m_desc.players.size() <= kMaxLocalPlayers,
                   "{} players on a computer", m_desc.players.size());
    for (std::string& name : m_desc.players)
    {
        name = cleanPlayerName(name);
    }
}

Session::~Session()
{
    leave();
}

void Session::host()
{
    KAY_ASSERT_MSG(m_state == State::Idle, "This computer is in a session already");
    clear();
    m_state = State::Hosting;
    m_id = createGuid();
    m_maxPlayers = m_desc.maxPlayers;
    m_localPeer = PeerId::Host;
    m_lastPeer = static_cast<u16>(PeerId::Host);
    m_lastPlayer = 0;
    KAY_ASSERT_MSG(m_desc.players.size() <= m_maxPlayers, "The host's players do not fit in the session");
    for (const std::string& name : m_desc.players)
    {
        const auto slot = static_cast<u8>(m_players.size());
        addPlayer({.id = static_cast<PlayerId>(++m_lastPlayer),
                   .peer = m_localPeer,
                   .slot = slot,
                   .name = freeName(name)});
    }
}

bool Session::open(const Address& address)
{
    KAY_ASSERT_MSG(m_state == State::Hosting, "Only a host opens its session");
    return m_transport->listen(address);
}

void Session::shut()
{
    m_transport->stopListening();
}

bool Session::join(const Address& address)
{
    KAY_ASSERT_MSG(m_state == State::Idle, "This computer is in a session already");
    clear();
    const ConnectionId connection = m_transport->connect(address);
    if (!connection)
    {
        return false;
    }
    m_state = State::Joining;
    m_links.push_back(
        {.connection = connection, .peer = PeerId::Host, .since = m_time, .heard = m_time, .sent = m_time});
    return true;
}

void Session::leave()
{
    const EndReason reason = m_state == State::Hosting ? EndReason::HostLeft : EndReason::Left;
    for (const Link& link : m_links)
    {
        m_transport->close(link.connection, toCode(reason));
    }
    m_transport->stopListening();
    clear();
    m_state = State::Idle;
}

void Session::clear()
{
    m_links.clear();
    m_players.clear();
    m_peers.clear();
    m_pings.clear();
    m_events.clear();
    m_nextEvent = 0;
    m_id = {};
    m_message.peer = PeerId::None;
    m_maxPlayers = 0;
    m_localPeer = PeerId::None;
}

void Session::update(f64 seconds)
{
    // Before the time goes on: what arrived until the last frame has been read by now. A frame that lasted
    // long counts as a short one, so that who stops for a moment does not put out all the others, whose
    // messages are waiting here.
    checkSilence();
    m_time += std::clamp(seconds, 0.0, kLongestStep);
    m_transport->update();
}

void Session::checkSilence()
{
    for (usize i = 0; i < m_links.size();)
    {
        const Link& link = m_links[i];
        const bool isLost = m_time - link.heard > static_cast<f64>(m_desc.timeoutSeconds);
        const bool isSlow =
            isHost() && link.stage == Stage::Greeting && m_time - link.since > kGreetingSeconds;
        if (!isLost && !isSlow)
        {
            ++i;
            continue;
        }
        const ConnectionId connection = link.connection;
        refuse(connection, EndReason::TimedOut);
        lost(connection, link.connected || isHost() ? EndReason::TimedOut : EndReason::Unreachable, {});
    }
}

const SessionEvent* Session::next()
{
    while (true)
    {
        if (m_nextEvent < m_events.size())
        {
            m_shown = std::move(m_events[m_nextEvent++]);
            m_shown.event.text = m_shown.text;
            return &m_shown.event;
        }
        m_events.clear();
        m_nextEvent = 0;
        // After the events that it has caused.
        if (const PeerId from = std::exchange(m_message.peer, PeerId::None); from != PeerId::None)
        {
            if (find(from) != nullptr)
            {
                m_shown.event.kind = SessionEvent::Kind::Message;
                m_shown.event.peer = from;
                m_shown.event.channel = m_message.channel;
                m_shown.event.bytes = m_message.bytes;
                return &m_shown.event;
            }
        }
        const TransportEvent* const event = m_transport->next();
        if (event == nullptr)
        {
            return nullptr;
        }
        take(*event);
    }
}

void Session::take(const TransportEvent& event)
{
    if (event.kind == TransportEvent::Kind::Request)
    {
        takeRequest(event);
        return;
    }
    Link* const link = find(event.connection);
    if (link == nullptr)
    {
        return;
    }
    switch (event.kind)
    {
        case TransportEvent::Kind::Request:
            break;
        case TransportEvent::Kind::Connected:
            link->connected = true;
            link->heard = m_time;
            if (!isHost())
            {
                sayHello(*link);
            }
            break;
        case TransportEvent::Kind::Disconnected:
        {
            const EndReason reason = reasonOf(event);
            const bool neverThere = reason == EndReason::TimedOut && !link->connected;
            lost(event.connection, neverThere ? EndReason::Unreachable : reason, event.text);
            break;
        }
        case TransportEvent::Kind::Message:
            link->heard = m_time;
            if (!takeMessage(*link, event.bytes))
            {
                logWarn("A computer of the session has sent something that is not a message of it");
                refuse(event.connection, EndReason::Failed);
                lost(event.connection, EndReason::Failed, {});
            }
            break;
    }
}

void Session::takeRequest(const TransportEvent& event)
{
    const auto greeting = std::ranges::count(m_links, Stage::Greeting, &Link::stage);
    if (!isHost() || !isOpen())
    {
        refuse(event.connection, EndReason::Closed);
    }
    else if (greeting >= static_cast<std::ptrdiff_t>(kMaxGreeting))
    {
        refuse(event.connection, EndReason::Full);
    }
    else if (m_transport->accept(event.connection))
    {
        m_links.push_back({.connection = event.connection, .since = m_time, .heard = m_time, .sent = m_time});
    }
}

bool Session::takeMessage(Link& link, std::span<const std::byte> bytes)
{
    const u32 kind = static_cast<u32>(bytes[0]);
    if (kind >= kFirstChannel)
    {
        if (kind - kFirstChannel >= kMaxChannels)
        {
            return false;
        }
        if (isHost() && link.stage == Stage::Welcomed)
        {
            // Sent after its Ready, on the other lane, and arrived before it.
            enter(link);
        }
        // Before it is in, one that did not wait for its turn to be reliable: there is nobody to read it yet.
        if (link.stage == Stage::In)
        {
            m_message.peer = link.peer;
            m_message.channel = static_cast<Channel>(kind - kFirstChannel);
            m_message.bytes = bytes.subspan(1);
        }
        return true;
    }

    BitReader reader(bytes.subspan(1));
    const auto message = static_cast<Message>(kind);
    if (message == Message::Heartbeat)
    {
        return reader.isDone();
    }
    if (isHost())
    {
        if (message == Message::Hello && link.stage == Stage::Greeting)
        {
            return takeHello(link, reader);
        }
        if (message == Message::Ready && link.stage != Stage::Greeting)
        {
            if (link.stage == Stage::Welcomed)
            {
                enter(link);
            }
            return reader.isDone();
        }
        return false;
    }
    if (m_state == State::Joining)
    {
        return message == Message::Welcome && takeWelcome(link, reader);
    }
    switch (message)
    {
        case Message::PlayersEntered:
            return takePlayersEntered(reader);
        case Message::PlayersLeft:
            return takePlayersLeft(reader);
        case Message::Pings:
            return takePings(reader);
        default:
            return false;
    }
}

void Session::sayHello(Link& link)
{
    BitWriter writer = begin(Message::Hello);
    writer.bits(kMagic, 32);
    writer.bits(kProtocol, 16);
    writer.text(m_desc.version);
    writer.bits(m_desc.contentHash, 64);
    writer.ranged(static_cast<i64>(m_desc.players.size()), 1, kMaxLocalPlayers);
    for (const std::string& name : m_desc.players)
    {
        writer.text(name);
    }
    post(link, Delivery::Reliable, writer);
}

bool Session::takeHello(Link& link, BitReader& reader)
{
    const ConnectionId connection = link.connection;
    const auto sayNo = [this, connection](EndReason reason, std::string_view text = {})
    {
        refuse(connection, reason, text);
        std::erase_if(m_links, [connection](const Link& other) { return other.connection == connection; });
        return true; // it was a message of ours all the same
    };
    if (reader.bits(32) != kMagic)
    {
        return false;
    }
    if (reader.bits(16) != kProtocol)
    {
        return sayNo(EndReason::OtherVersion, m_desc.version);
    }
    const std::string version = reader.text();
    const u64 contentHash = reader.bits(64);
    std::vector<std::string> names(static_cast<usize>(reader.ranged(1, kMaxLocalPlayers)));
    for (std::string& name : names)
    {
        name = cleanPlayerName(reader.text());
    }
    if (!reader.isDone())
    {
        return false;
    }
    if (version != m_desc.version)
    {
        return sayNo(EndReason::OtherVersion, m_desc.version);
    }
    if (contentHash != m_desc.contentHash)
    {
        return sayNo(EndReason::OtherContent);
    }
    if (!isOpen())
    {
        return sayNo(EndReason::Closed);
    }
    usize taken = m_players.size();
    for (const Link& other : m_links)
    {
        taken += other.entering.size();
    }
    constexpr u32 kLastNumber = std::numeric_limits<u16>::max();
    if (taken + names.size() > m_maxPlayers || m_lastPeer == kLastNumber ||
        m_lastPlayer + names.size() > kLastNumber)
    {
        return sayNo(EndReason::Full);
    }

    link.peer = static_cast<PeerId>(++m_lastPeer);
    link.stage = Stage::Welcomed;
    for (const std::string& name : names)
    {
        u8 slot = 0;
        while (takesSlot(slot))
        {
            ++slot;
        }
        std::string free = freeName(name);
        link.entering.push_back({.id = static_cast<PlayerId>(++m_lastPlayer),
                                 .peer = link.peer,
                                 .slot = slot,
                                 .name = std::move(free)});
    }

    BitWriter writer = begin(Message::Welcome);
    writer.bits(m_id.high, 64);
    writer.bits(m_id.low, 64);
    writer.bits(static_cast<u16>(link.peer), 16);
    writer.ranged(m_maxPlayers, 1, kMaxPlayers);
    writePlayers(writer, link.entering);
    writePlayers(writer, m_players);
    post(link, Delivery::Reliable, writer);
    return true;
}

bool Session::takeWelcome(Link& link, BitReader& reader)
{
    Guid id;
    id.high = reader.bits(64);
    id.low = reader.bits(64);
    const auto peer = static_cast<PeerId>(reader.bits(16));
    const auto maxPlayers = static_cast<u32>(reader.ranged(1, kMaxPlayers));
    std::vector<Player> players = readPlayers(reader);
    const usize own = players.size();
    for (Player& player : readPlayers(reader))
    {
        players.push_back(std::move(player));
    }
    if (!reader.isDone() || peer == PeerId::None || peer == PeerId::Host || own != m_desc.players.size())
    {
        return false;
    }
    m_id = id;
    m_localPeer = peer;
    m_maxPlayers = maxPlayers;
    m_state = State::Joined;
    link.stage = Stage::In;
    updatePeers();
    push({.kind = SessionEvent::Kind::Joined, .peer = peer});
    BitWriter writer = begin(Message::Ready);
    post(link, Delivery::Reliable, writer);

    std::ranges::sort(players, {}, &Player::slot);
    return std::ranges::all_of(players, [this](Player& player) { return addPlayer(std::move(player)); });
}

void Session::enter(Link& link)
{
    link.stage = Stage::In;
    updatePeers();
    push({.kind = SessionEvent::Kind::PeerEntered, .peer = link.peer});
    const std::vector<Player> entering = std::exchange(link.entering, {});
    BitWriter writer = begin(Message::PlayersEntered);
    writePlayers(writer, entering);
    postToOthers(link.peer, writer);
    for (const Player& player : entering)
    {
        logInfo("{} has entered the session", player.name);
        addPlayer(player);
    }
}

bool Session::takePlayersEntered(BitReader& reader)
{
    std::vector<Player> players = readPlayers(reader);
    return reader.isDone() &&
           std::ranges::all_of(players, [this](Player& player) { return addPlayer(std::move(player)); });
}

bool Session::takePlayersLeft(BitReader& reader)
{
    const auto peer = static_cast<PeerId>(reader.bits(16));
    const auto reason = static_cast<EndReason>(reader.ranged(0, static_cast<i64>(EndReason::Failed)));
    if (!reader.isDone() || peer == m_localPeer)
    {
        return false;
    }
    removePlayers(peer, reason);
    return true;
}

bool Session::takePings(BitReader& reader)
{
    m_pings.clear();
    const i64 count = reader.ranged(0, kMaxPlayers);
    for (i64 i = 0; i < count; ++i)
    {
        const auto peer = static_cast<PeerId>(reader.bits(16));
        m_pings.push_back({.peer = peer, .milliseconds = static_cast<f32>(reader.ranged(0, kPingMax))});
    }
    return reader.isDone();
}

void Session::refuse(ConnectionId connection, EndReason reason, std::string_view text)
{
    m_transport->close(connection, toCode(reason), text);
}

void Session::lost(ConnectionId connection, EndReason reason, std::string_view text)
{
    if (!isHost())
    {
        constexpr u32 kMaxLetters = 100;
        std::string kept = cleanText(text, kMaxLetters);
        logInfo("Out of the session: {}{}{}", toString(reason), kept.empty() ? "" : ": ", kept);
        clear();
        m_state = State::Idle;
        m_events.push_back(
            {.event = {.kind = SessionEvent::Kind::Ended, .reason = reason}, .text = std::move(kept)});
        return;
    }
    const auto found = std::ranges::find(m_links, connection, &Link::connection);
    KAY_ASSERT_MSG(found != m_links.end(), "This connection is not of the session");
    const PeerId peer = found->peer;
    const bool wasIn = found->stage == Stage::In;
    m_links.erase(found);
    if (!wasIn)
    {
        return; // the others have never heard of it
    }
    updatePeers();
    BitWriter writer = begin(Message::PlayersLeft);
    writer.bits(static_cast<u16>(peer), 16);
    writer.ranged(static_cast<i64>(reason), 0, static_cast<i64>(EndReason::Failed));
    postToOthers(peer, writer);
    removePlayers(peer, reason);
    push({.kind = SessionEvent::Kind::PeerLeft, .peer = peer, .reason = reason});
}

void Session::remove(PeerId peer, std::string_view text)
{
    KAY_ASSERT_MSG(isHost() && peer != PeerId::Host, "Only the host puts others out");
    if (const Link* const link = find(peer))
    {
        const ConnectionId connection = link->connection;
        refuse(connection, EndReason::Removed, text);
        lost(connection, EndReason::Removed, {});
    }
}

void Session::flush()
{
    if (isHost() && m_time - m_pingsSent >= kPingsSeconds)
    {
        m_pingsSent = m_time;
        m_pings.clear();
        for (const PeerId peer : m_peers)
        {
            const std::optional<ConnectionStatistics> measured = statistics(peer);
            m_pings.push_back({.peer = peer, .milliseconds = measured ? measured->pingMilliseconds : 0.0f});
        }
        BitWriter writer = begin(Message::Pings);
        writer.ranged(static_cast<i64>(m_pings.size()), 0, kMaxPlayers);
        for (const Ping& ping : m_pings)
        {
            writer.bits(static_cast<u16>(ping.peer), 16);
            writer.ranged(std::clamp<i64>(static_cast<i64>(ping.milliseconds), 0, kPingMax), 0, kPingMax);
        }
        const std::span<const std::byte> bytes = writer.finish();
        for (Link& link : m_links)
        {
            if (link.stage == Stage::In)
            {
                post(link, Delivery::Unreliable, bytes);
            }
        }
    }
    for (Link& link : m_links)
    {
        if (link.connected && m_time - link.sent >= kHeartbeatSeconds)
        {
            BitWriter writer = begin(Message::Heartbeat);
            post(link, Delivery::Unreliable, writer);
        }
    }
    m_transport->flush();
}

bool Session::send(PeerId peer, Channel channel, Delivery delivery, Lane lane,
                   std::span<const std::byte> bytes)
{
    KAY_ASSERT_MSG(static_cast<u32>(channel) < kMaxChannels, "Channel {}", static_cast<u32>(channel));
    KAY_ASSERT_MSG(bytes.size() <= kMaxGameMessageBytes, "A message of {} bytes", bytes.size());
    Link* const link = find(peer);
    if (link == nullptr || link->stage != Stage::In)
    {
        return false;
    }
    m_bytes.clear();
    m_bytes.push_back(static_cast<std::byte>(kFirstChannel + static_cast<u32>(channel)));
    m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end());
    if (!m_transport->send(link->connection, delivery, lane, m_bytes))
    {
        return false;
    }
    link->sent = m_time;
    return true;
}

void Session::sendToAll(Channel channel, Delivery delivery, Lane lane, std::span<const std::byte> bytes)
{
    for (const PeerId peer : m_peers)
    {
        send(peer, channel, delivery, lane, bytes);
    }
}

BitWriter Session::begin(Message message)
{
    BitWriter writer(m_bytes);
    writer.bits(static_cast<u64>(message), 8);
    return writer;
}

void Session::post(Link& link, Delivery delivery, std::span<const std::byte> bytes)
{
    if (m_transport->send(link.connection, delivery, Lane::Urgent, bytes))
    {
        link.sent = m_time;
    }
    else if (delivery == Delivery::Reliable)
    {
        // Megabytes are waiting for a computer that does not take them, and without this message it would
        // know another session than the others: the next update puts it out.
        link.heard = -std::numeric_limits<f64>::infinity();
    }
}

void Session::postToOthers(PeerId except, BitWriter& writer)
{
    const std::span<const std::byte> bytes = writer.finish();
    for (Link& link : m_links)
    {
        if (link.stage != Stage::Greeting && link.peer != except)
        {
            post(link, Delivery::Reliable, bytes);
        }
    }
}

void Session::push(SessionEvent event)
{
    m_events.push_back({.event = std::move(event), .text = {}});
}

bool Session::addPlayer(Player player)
{
    if (player.slot >= m_maxPlayers || this->player(player.id) != nullptr || hasSlot(m_players, player.slot))
    {
        return false;
    }
    push({.kind = SessionEvent::Kind::PlayerEntered, .peer = player.peer, .player = player});
    const auto place = std::ranges::upper_bound(m_players, player.slot, {}, &Player::slot);
    m_players.insert(place, std::move(player));
    return true;
}

void Session::removePlayers(PeerId peer, EndReason reason)
{
    for (const Player& player : m_players)
    {
        if (player.peer == peer)
        {
            logInfo("{} is out of the session: {}", player.name, toString(reason));
            push({.kind = SessionEvent::Kind::PlayerLeft, .peer = peer, .player = player, .reason = reason});
        }
    }
    std::erase_if(m_players, [peer](const Player& player) { return player.peer == peer; });
}

const Player* Session::player(PlayerId id) const
{
    const auto found = std::ranges::find(m_players, id, &Player::id);
    return found != m_players.end() ? &*found : nullptr;
}

f32 Session::pingMilliseconds(PeerId peer) const
{
    const auto found = std::ranges::find(m_pings, peer, &Ping::peer);
    return found != m_pings.end() ? found->milliseconds : 0.0f;
}

std::optional<ConnectionStatistics> Session::statistics(PeerId peer) const
{
    const Link* const link = find(peer);
    return link != nullptr ? m_transport->statistics(link->connection) : std::nullopt;
}

Session::Link* Session::find(ConnectionId connection)
{
    const auto found = std::ranges::find(m_links, connection, &Link::connection);
    return found != m_links.end() ? &*found : nullptr;
}

Session::Link* Session::find(PeerId peer)
{
    const auto found = std::ranges::find(m_links, peer, &Link::peer);
    return peer != PeerId::None && found != m_links.end() ? &*found : nullptr;
}

const Session::Link* Session::find(PeerId peer) const
{
    const auto found = std::ranges::find(m_links, peer, &Link::peer);
    return peer != PeerId::None && found != m_links.end() ? &*found : nullptr;
}

void Session::updatePeers()
{
    m_peers.clear();
    for (const Link& link : m_links)
    {
        if (link.stage == Stage::In)
        {
            m_peers.push_back(link.peer);
        }
    }
}

bool Session::takesSlot(u8 slot) const
{
    return hasSlot(m_players, slot) ||
           std::ranges::any_of(m_links, [slot](const Link& link) { return hasSlot(link.entering, slot); });
}

std::string Session::freeName(std::string_view wanted) const
{
    const std::string base(wanted.empty() ? "Player" : wanted);
    const auto isTaken = [this](std::string_view name)
    {
        return hasName(m_players, name) || std::ranges::any_of(m_links, [name](const Link& link)
                                                               { return hasName(link.entering, name); });
    };
    std::string name = base;
    for (u32 number = 2; isTaken(name); ++number)
    {
        const std::string suffix = std::format(" ({})", number);
        name = cleanText(base, kMaxNameLetters - static_cast<u32>(suffix.size())) + suffix;
    }
    return name;
}

} // namespace kay::net

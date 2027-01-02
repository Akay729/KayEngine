// SPDX-License-Identifier: MIT
#include "kay/net/MemoryNetwork.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::net
{
namespace
{

constexpr u64 kNanosecondsPerMillisecond = 1'000'000;
constexpr u64 kNanosecondsPerSecond = 1'000'000'000;
// What fits in a packet of a real network: a longer message is lost when any of its packets is.
constexpr usize kPacketBytes = 1200;
// How much later a reordered message arrives.
constexpr u64 kReorderNanoseconds = 15 * kNanosecondsPerMillisecond;
// The shortest time in which an end finds out that a packet was lost, and sends it again.
constexpr u64 kResendNanoseconds = 20 * kNanosecondsPerMillisecond;
// More than this on its way to an end, and send refuses, as on a real network.
constexpr usize kMaxWaitingBytes = usize{4} * 1024 * 1024;

u64 nanosecondsOf(f32 milliseconds)
{
    return static_cast<u64>(static_cast<f64>(milliseconds) * static_cast<f64>(kNanosecondsPerMillisecond));
}

// Bytes per second, from those of the last whole second of the network's time.
class Rate
{
public:
    void add(u64 now, usize bytes)
    {
        roll(now);
        m_bytes += bytes;
    }
    [[nodiscard]] f32 perSecond(u64 now) const
    {
        Rate current = *this;
        current.roll(now);
        return current.m_rate;
    }

private:
    void roll(u64 now)
    {
        const u64 elapsed = now - m_start;
        if (elapsed >= kNanosecondsPerSecond)
        {
            m_rate = static_cast<f32>(static_cast<f64>(m_bytes) * static_cast<f64>(kNanosecondsPerSecond) /
                                      static_cast<f64>(elapsed));
            m_bytes = 0;
            m_start = now;
        }
    }

    u64 m_start = 0;
    usize m_bytes = 0;
    f32 m_rate = 0.0f;
};

enum class PacketKind : u8
{
    Request,
    Accepted,
    Message,
    Closed,
};

// What is on its way to a transport.
struct Packet
{
    u64 time = 0;  // when it arrives
    u64 order = 0; // of sending, which decides between those that arrive together
    PacketKind kind = PacketKind::Message;
    Delivery delivery = Delivery::Reliable;
    Lane lane = Lane::Urgent;
    u16 code = 0;
    u16 port = 0;                      // of who sends a Request
    ConnectionId from = {};            // of the other end, in its own transport
    ConnectionId to = {};              // none for a Request
    std::vector<std::byte> bytes = {}; // the message, or the text of a Closed
};

// For a heap with the first to arrive on top.
bool arrivesLater(const Packet& a, const Packet& b)
{
    return a.time != b.time ? a.time > b.time : a.order > b.order;
}

} // namespace

struct MemoryNetwork::State
{
    u64 now = 0;
    u64 packetCount = 0;
    u64 random = 0;
    u32 lastPort = 49151; // those that a system gives to who does not ask for one come after it
    NetworkConditions conditions;
    std::vector<MemoryTransport*> transports;
    // The buffers of the messages that have been read: playing alone allocates nothing once they are there.
    std::vector<std::vector<std::byte>> freeBuffers;

    // SplitMix64: the same numbers on every system, which the distributions of the standard library do not
    // promise. From 0, included, to 1.
    [[nodiscard]] f32 nextRandom()
    {
        random += 0x9e37'79b9'7f4a'7c15u;
        u64 mixed = random;
        mixed = (mixed ^ (mixed >> 30)) * 0xbf58'476d'1ce4'e5b9u;
        mixed = (mixed ^ (mixed >> 27)) * 0x94d0'49bb'1331'11ebu;
        mixed ^= mixed >> 31;
        return static_cast<f32>(mixed >> 40) * 0x1p-24f;
    }
    [[nodiscard]] bool happens(f32 probability) { return probability > 0.0f && nextRandom() < probability; }

    [[nodiscard]] std::vector<std::byte> takeBuffer(std::span<const std::byte> bytes)
    {
        std::vector<std::byte> buffer;
        if (!freeBuffers.empty())
        {
            buffer = std::move(freeBuffers.back());
            freeBuffers.pop_back();
        }
        buffer.assign(bytes.begin(), bytes.end());
        return buffer;
    }
    void giveBack(std::vector<std::byte>&& buffer) { freeBuffers.push_back(std::move(buffer)); }

    [[nodiscard]] MemoryTransport* listenerAt(u16 port) const;
};

class MemoryNetwork::MemoryTransport final : public Transport
{
public:
    MemoryTransport(std::shared_ptr<State> state, const TransportDesc& desc)
        : m_state(std::move(state)), m_timeout(static_cast<u64>(static_cast<f64>(desc.timeoutSeconds) *
                                                                static_cast<f64>(kNanosecondsPerSecond)))
    {
        m_state->transports.push_back(this);
    }

    ~MemoryTransport() override
    {
        m_connections.forEach([this](ConnectionId, Link& link)
                              { post(link, {.kind = PacketKind::Closed, .to = link.peerConnection}); });
        std::erase(m_state->transports, this);
        for (MemoryTransport* const other : m_state->transports)
        {
            other->forget(*this);
        }
    }

    bool listen(const Address& address) override
    {
        KAY_ASSERT_MSG(address.isValid(), "listen wants an address");
        const u16 port = address.port() != 0 ? address.port() : nextPort();
        if (m_state->listenerAt(port) != nullptr)
        {
            logError("Cannot listen at port {}: another program does", port);
            return false;
        }
        m_listening = Address::ipv6(address.bytes(), port);
        return true;
    }
    void stopListening() override { m_listening = {}; }
    Address listeningAddress() const override { return m_listening; }

    ConnectionId connect(const Address& address) override
    {
        KAY_ASSERT_MSG(address.isValid(), "connect wants an address");
        const ConnectionId id = m_connections.emplace();
        Link& link = *m_connections.get(id);
        link.lastHeard = m_state->now;
        // With nobody there the request gets no answer, and the silence ends it.
        link.peer = m_state->listenerAt(address.port());
        post(link, {.kind = PacketKind::Request, .port = m_port, .from = id});
        return id;
    }

    bool accept(ConnectionId connection) override
    {
        Link* const link = m_connections.get(connection);
        if (link == nullptr || link->phase != Phase::Requested || link->peer == nullptr)
        {
            return false;
        }
        link->phase = Phase::Open;
        post(*link, {.kind = PacketKind::Accepted, .from = connection, .to = link->peerConnection});
        // Nothing reaches the other end before the answer.
        link->lastReliable.fill(link->lastReliable[static_cast<usize>(Lane::Urgent)]);
        link->lastUnreliable = link->lastReliable;
        m_opened.push_back(connection);
        return true;
    }

    void close(ConnectionId connection, u16 code, std::string_view text) override
    {
        Link* const link = m_connections.get(connection);
        if (link == nullptr)
        {
            return;
        }
        Packet packet{.kind = PacketKind::Closed, .code = code, .to = link->peerConnection};
        packet.bytes = m_state->takeBuffer(std::as_bytes(std::span(text.substr(0, 100))));
        post(*link, std::move(packet));
        m_connections.remove(connection);
    }

    bool send(ConnectionId connection, Delivery delivery, Lane lane,
              std::span<const std::byte> bytes) override
    {
        KAY_ASSERT_MSG(!bytes.empty() && bytes.size() <= kMaxMessageBytes, "A message of {} bytes",
                       bytes.size());
        Link* const link = m_connections.get(connection);
        if (link == nullptr || link->phase != Phase::Open)
        {
            return false;
        }
        if (link->peer != nullptr && link->peer->m_arrivingBytes + bytes.size() > kMaxWaitingBytes)
        {
            return false;
        }
        link->sent.add(m_state->now, bytes.size());
        Packet packet{.delivery = delivery, .lane = lane, .from = connection, .to = link->peerConnection};
        packet.bytes = m_state->takeBuffer(bytes);
        post(*link, std::move(packet));
        return true;
    }
    void flush() override {}

    void update() override
    {
        m_due = m_state->now;
        m_dueCount = m_state->packetCount;
        // An end that hears nothing gives up. What goes back and forth on a real network to say "I am here"
        // is not sent here: the other end is heard as long as it is there and nobody has pulled the cable.
        m_connections.forEach(
            [this](ConnectionId id, Link& link)
            {
                const bool heard = link.peer != nullptr && !m_unplugged && !link.peer->m_unplugged &&
                                   link.phase == Phase::Open;
                if (heard)
                {
                    link.lastHeard = m_state->now;
                }
                else if (m_state->now - link.lastHeard >= m_timeout)
                {
                    m_silent.push_back(id);
                }
            });
    }

    const TransportEvent* next() override
    {
        if (m_read)
        {
            m_state->giveBack(std::move(m_current.bytes));
            m_read = false;
        }
        while (!m_opened.empty())
        {
            const ConnectionId id = m_opened.front();
            m_opened.erase(m_opened.begin());
            if (m_connections.contains(id))
            {
                m_event = {.kind = TransportEvent::Kind::Connected, .connection = id};
                return &m_event;
            }
        }
        while (!m_arriving.empty() && m_arriving.front().time <= m_due &&
               m_arriving.front().order < m_dueCount)
        {
            std::ranges::pop_heap(m_arriving, arrivesLater);
            m_current = std::move(m_arriving.back());
            m_arriving.pop_back();
            m_arrivingBytes -= m_current.bytes.size();
            m_read = true;
            if (arrive(m_current))
            {
                return &m_event;
            }
            m_state->giveBack(std::move(m_current.bytes));
            m_read = false;
        }
        while (!m_silent.empty())
        {
            const ConnectionId id = m_silent.back();
            m_silent.pop_back();
            if (m_connections.contains(id))
            {
                m_connections.remove(id);
                m_event = {.kind = TransportEvent::Kind::Disconnected,
                           .connection = id,
                           .reason = DisconnectReason::TimedOut};
                return &m_event;
            }
        }
        return nullptr;
    }

    std::optional<ConnectionStatistics> statistics(ConnectionId connection) const override
    {
        const Link* const link = m_connections.get(connection);
        if (link == nullptr)
        {
            return std::nullopt;
        }
        const NetworkConditions& conditions = m_state->conditions;
        return ConnectionStatistics{.pingMilliseconds = 2.0f * conditions.delayMilliseconds,
                                    .loss = conditions.loss,
                                    .sentBytesPerSecond = link->sent.perSecond(m_state->now),
                                    .receivedBytesPerSecond = link->received.perSecond(m_state->now),
                                    .waitingBytes = 0};
    }

    void unplug() { m_unplugged = true; }

private:
    friend struct MemoryNetwork::State;

    enum class Phase : u8
    {
        Asking,    // this end has asked to enter
        Requested, // the other has, and this end has not answered
        Open,
    };
    struct Link
    {
        MemoryTransport* peer = nullptr; // nullptr when there is none, or no longer
        ConnectionId peerConnection;
        Phase phase = Phase::Asking;
        u64 lastHeard = 0;
        // When the last message that keeps its order arrives, on each lane.
        std::array<u64, kLaneCount> lastReliable{};
        std::array<u64, kLaneCount> lastUnreliable{};
        Rate sent;
        Rate received;
    };

    [[nodiscard]] u16 nextPort() const
    {
        do
        {
            m_state->lastPort = m_state->lastPort == 65535 ? 49152 : m_state->lastPort + 1;
        } while (std::ranges::any_of(
            m_state->transports, [port = m_state->lastPort](const MemoryTransport* transport)
            { return transport->m_port == port || transport->m_listening.port() == port; }));
        return static_cast<u16>(m_state->lastPort);
    }

    void forget(const MemoryTransport& gone)
    {
        m_connections.forEach(
            [&gone](ConnectionId, Link& link)
            {
                if (link.peer == &gone)
                {
                    link.peer = nullptr;
                }
            });
    }

    // Sends `packet` to the other end of `link`, through the network as it is now.
    void post(Link& link, Packet&& packet)
    {
        State& state = *m_state;
        const NetworkConditions& conditions = state.conditions;
        const usize lane = static_cast<usize>(packet.lane);
        const bool unreliable = packet.kind == PacketKind::Message && packet.delivery == Delivery::Unreliable;
        const usize pieces = std::max<usize>((packet.bytes.size() + kPacketBytes - 1) / kPacketBytes, 1);
        bool lost = link.peer == nullptr || m_unplugged || link.peer->m_unplugged;
        const u64 delay = nanosecondsOf(conditions.delayMilliseconds);
        u64 time = state.now + delay + nanosecondsOf(conditions.jitterMilliseconds * state.nextRandom());
        for (usize piece = 0; piece < pieces && !lost; ++piece)
        {
            while (state.happens(conditions.loss))
            {
                if (unreliable)
                {
                    lost = true;
                    break;
                }
                // Sent again once this end knows that it has not arrived.
                time += std::max(2 * delay, kResendNanoseconds);
            }
        }
        if (lost)
        {
            state.giveBack(std::move(packet.bytes));
            return;
        }
        if (unreliable)
        {
            time = std::max(time, link.lastUnreliable[lane]);
            link.lastUnreliable[lane] = time;
            time += state.happens(conditions.reordered) ? kReorderNanoseconds : 0;
        }
        else if (packet.kind == PacketKind::Closed)
        {
            // After all that was sent before it, whatever the lane.
            time = std::max({time, link.lastReliable[0], link.lastReliable[1]});
        }
        else
        {
            time = std::max(time, link.lastReliable[lane]);
            link.lastReliable[lane] = time;
        }
        packet.time = time;
        packet.order = state.packetCount++;
        link.peer->m_arrivingBytes += packet.bytes.size();
        link.peer->m_arriving.push_back(std::move(packet));
        std::ranges::push_heap(link.peer->m_arriving, arrivesLater);
    }

    // Takes in a packet; true when there is an event to show for it, in m_event.
    bool arrive(const Packet& packet)
    {
        if (packet.kind == PacketKind::Request)
        {
            return arriveRequest(packet);
        }
        Link* const link = m_connections.get(packet.to);
        if (link == nullptr)
        {
            return false;
        }
        switch (packet.kind)
        {
            case PacketKind::Accepted:
                link->phase = Phase::Open;
                link->peerConnection = packet.from;
                m_event = {.kind = TransportEvent::Kind::Connected, .connection = packet.to};
                return true;
            case PacketKind::Closed:
                m_connections.remove(packet.to);
                m_event = {.kind = TransportEvent::Kind::Disconnected,
                           .connection = packet.to,
                           .reason = DisconnectReason::Closed,
                           .code = packet.code,
                           .text = {reinterpret_cast<const char*>(packet.bytes.data()), packet.bytes.size()}};
                return true;
            default:
                link->received.add(m_state->now, packet.bytes.size());
                m_event = {.kind = TransportEvent::Kind::Message,
                           .connection = packet.to,
                           .bytes = packet.bytes,
                           .delivery = packet.delivery,
                           .lane = packet.lane};
                return true;
        }
    }

    bool arriveRequest(const Packet& packet)
    {
        const auto found = std::ranges::find(m_state->transports, packet.port, &MemoryTransport::m_port);
        MemoryTransport* const asking = found != m_state->transports.end() ? *found : nullptr;
        Link* const other = asking != nullptr ? asking->m_connections.get(packet.from) : nullptr;
        if (other == nullptr || !m_listening.isValid())
        {
            return false;
        }
        const ConnectionId id = m_connections.emplace();
        Link& link = *m_connections.get(id);
        link.peer = asking;
        link.peerConnection = packet.from;
        link.phase = Phase::Requested;
        link.lastHeard = m_state->now;
        other->peerConnection = id;
        m_event = {.kind = TransportEvent::Kind::Request,
                   .connection = id,
                   .address = Address::thisComputer(packet.port)};
        return true;
    }

    std::shared_ptr<State> m_state;
    u64 m_timeout = 0;
    HandlePool<Link, Connection> m_connections;
    Address m_listening;
    bool m_unplugged = false;
    u16 m_port = nextPort();        // the address that the others see when it asks to enter
    std::vector<Packet> m_arriving; // a heap: arrivesLater
    usize m_arrivingBytes = 0;
    // What update has taken in: that arrived by this time, among the packets sent until then.
    u64 m_due = 0;
    u64 m_dueCount = 0;
    std::vector<ConnectionId> m_opened; // accepted here: this end is told too
    std::vector<ConnectionId> m_silent;
    TransportEvent m_event;
    Packet m_current; // of m_event
    bool m_read = false;
};

MemoryNetwork::MemoryTransport* MemoryNetwork::State::listenerAt(u16 port) const
{
    const auto found = std::ranges::find_if(
        transports, [port](const MemoryTransport* transport)
        { return transport->m_listening.isValid() && transport->m_listening.port() == port; });
    return found != transports.end() ? *found : nullptr;
}

MemoryNetwork::MemoryNetwork(u64 seed) : m_state(std::make_shared<State>())
{
    m_state->random = seed;
}

MemoryNetwork::~MemoryNetwork() = default;

std::unique_ptr<Transport> MemoryNetwork::createTransport(const TransportDesc& desc)
{
    return std::make_unique<MemoryTransport>(m_state, desc);
}

void MemoryNetwork::setConditions(const NetworkConditions& conditions)
{
    m_state->conditions = conditions;
}

void MemoryNetwork::advance(u64 nanoseconds)
{
    m_state->now += nanoseconds;
}

void MemoryNetwork::unplug(const Transport& transport)
{
    for (MemoryTransport* const mine : m_state->transports)
    {
        if (mine == &transport)
        {
            mine->unplug();
        }
    }
}

} // namespace kay::net

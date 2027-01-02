// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Handle.h"
#include "kay/core/Types.h"
#include "kay/net/Address.h"

namespace kay::net
{

struct Connection;
// A connection of one Transport: the other end has its own for the same one. It goes stale when the
// connection ends, and is never used again for another.
using ConnectionId = Handle<Connection>;

// The longest message: longer things are cut by who sends them.
inline constexpr usize kMaxMessageBytes = usize{512} * 1024;

enum class Delivery : u8
{
    // It arrives, unless the connection ends, and after the reliable messages sent before it on its lane.
    // When a packet is lost it is sent again, and those after it wait.
    Reliable,
    // It may not arrive, or arrive after one that was sent later: for what the next message says again.
    Unreliable,
};

// Messages of different lanes do not wait for each other.
enum class Lane : u8
{
    Urgent,
    Bulk, // what is long and can wait: it uses what the other lane leaves
};
inline constexpr u32 kLaneCount = 2;

enum class DisconnectReason : u8
{
    Closed,   // the other end closed it, or refused it: TransportEvent::code and text are what it said
    TimedOut, // the other end has not answered for TransportDesc::timeoutSeconds
    Failed,   // anything else, which the log tells
};
[[nodiscard]] std::string_view toString(DisconnectReason reason);

struct TransportEvent
{
    enum class Kind : u8
    {
        // Someone asks to enter, at `address`: answer soon with Transport::accept or close.
        Request,
        // The connection is open: both ends are told, and can send from now on.
        Connected,
        Message,
        // It has ended, and not because this end closed it. No other event of this connection follows.
        Disconnected,
    };

    Kind kind = Kind::Message;
    ConnectionId connection = {};
    Address address = {}; // of a Request
    // Of a Message.
    std::span<const std::byte> bytes = {};
    Delivery delivery = Delivery::Reliable;
    Lane lane = Lane::Urgent;
    // Of a Disconnected.
    DisconnectReason reason = DisconnectReason::Closed;
    u16 code = 0;
    std::string_view text = {};
};

struct ConnectionStatistics
{
    f32 pingMilliseconds = 0.0f; // there and back
    f32 loss = 0.0f;             // of the packets, from 0 to 1, in the last seconds
    f32 sentBytesPerSecond = 0.0f;
    f32 receivedBytesPerSecond = 0.0f;
    u32 waitingBytes = 0; // given to send, and not yet on their way
};

struct TransportDesc
{
    // How long the other end can go without answering before the connection ends. Silence alone does not end
    // it: the ends look for each other every few seconds, and it is from the first question without an
    // answer that the time counts. On a real network that can be 8 seconds after the other end has gone.
    f32 timeoutSeconds = 10.0f;
};

// Carries messages between this program and others. There is one in memory, for a game played alone and for
// the tests (MemoryNetwork), and one on the network (NetworkLibrary); who uses them sees no difference.
//
//     host->listen(Address::everyNetwork(kDefaultPort));
//     guest->connect(Address::thisComputer(kDefaultPort));
//     // at each frame, on both:
//     transport->update();
//     while (const TransportEvent* event = transport->next()) { ... }
//     transport->send(connection, Delivery::Unreliable, Lane::Urgent, bytes);
//     transport->flush();
//
// What comes from the network is never to be trusted: a message can hold anything, whoever sent it.
//
// One thread at a time. Destroying it closes all of its connections.
class Transport
{
public:
    virtual ~Transport() = default;
    Transport(const Transport&) = delete;
    Transport& operator=(const Transport&) = delete;

    // Opens this program to requests. false, logged, when another program uses the port.
    [[nodiscard]] virtual bool listen(const Address& address) = 0;
    // Refuses new requests from now on; the connections that are open stay.
    virtual void stopListening() = 0;
    // Where it listens, with the port that the system chose for a port of 0; no address when it does not.
    [[nodiscard]] virtual Address listeningAddress() const = 0;

    // Asks to enter: the answer is an event, Connected or Disconnected. An invalid id, logged, when the
    // system cannot even try.
    [[nodiscard]] virtual ConnectionId connect(const Address& address) = 0;
    // Says yes to a Request. false when who asked is gone already, and then a Disconnected follows.
    virtual bool accept(ConnectionId connection) = 0;
    // Ends a connection, or refuses a request, and tells the other end why: `code` is for its program, `text`
    // for whoever reads its log, 100 characters at most. The reliable messages already sent still arrive.
    // There are no more events of it on this end. Nothing when the id is stale.
    virtual void close(ConnectionId connection, u16 code = 0, std::string_view text = {}) = 0;

    // false when the connection is not open, or when too many bytes are waiting already: a reliable message
    // is to be given again later. At most kMaxMessageBytes, and not empty.
    virtual bool send(ConnectionId connection, Delivery delivery, Lane lane,
                      std::span<const std::byte> bytes) = 0;
    // Lets what was given to send leave now, in as few packets as it takes: once a frame, after the last
    // send. Without it, it leaves a few milliseconds later.
    virtual void flush() = 0;

    // Takes in what has arrived, which next then gives one by one.
    virtual void update() = 0;
    // The oldest event not seen yet, nullptr when there are no more. It is valid until the next call.
    [[nodiscard]] virtual const TransportEvent* next() = 0;

    // nullopt when the id is stale.
    [[nodiscard]] virtual std::optional<ConnectionStatistics> statistics(ConnectionId connection) const = 0;

protected:
    Transport() = default;
};

// A worse network than the one there is, to see how a game behaves on it: what each packet meets on its way,
// in both directions.
struct NetworkConditions
{
    f32 delayMilliseconds = 0.0f;  // the same for all
    f32 jitterMilliseconds = 0.0f; // added to some, more or less, without changing their order
    f32 loss = 0.0f;               // the part of them that never arrives, from 0 to 1
    f32 reordered = 0.0f;          // the part of them that arrives after some that left later, from 0 to 1

    friend bool operator==(const NetworkConditions&, const NetworkConditions&) = default;
};

} // namespace kay::net

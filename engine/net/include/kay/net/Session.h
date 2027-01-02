// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/net/Address.h"
#include "kay/net/BitStream.h"
#include "kay/net/Transport.h"

namespace kay::net
{

// Of a whole session, and of one computer of it: who shares a screen counts for two.
inline constexpr u32 kMaxPlayers = 16;
inline constexpr u32 kMaxLocalPlayers = 2;

// A computer of a session: every computer calls it with the same number, which is not used again after it
// has left.
enum class PeerId : u16
{
    None = 0,
    Host = 1,
};
// A player of a session, in the same way.
enum class PlayerId : u16
{
    None = 0,
};

struct Player
{
    PlayerId id = PlayerId::None;
    PeerId peer = PeerId::None; // the computer where this player is
    // From 0 to SessionDesc::maxPlayers - 1, the lowest that was free: for the color of a player, or the
    // place where the character appears. Who comes later can take that of who has left.
    u8 slot = 0;
    std::string name = {};

    friend bool operator==(const Player&, const Player&) = default;
};

// Why a player or a computer is no longer in a session, or could not enter it.
enum class EndReason : u8
{
    Left,         // chose to
    HostLeft,     // the host chose to, and the session ends with it
    Removed,      // the host said so: the text is what it wrote
    TimedOut,     // no longer answers
    Unreachable,  // nobody has answered at that address
    Full,         // no place for these players
    Closed,       // the host lets nobody else in
    OtherVersion, // not the same game, or not the same version of it: the text is the version of the host
    OtherContent, // the same version, with other files
    Failed,       // anything else, which the log tells
};
// For a player: "the host has left".
[[nodiscard]] std::string_view toString(EndReason reason);

// What a message of the game is about: each system that sends has its own number, from 0 to kMaxChannels - 1,
// and reads only what carries it.
enum class Channel : u8
{
};
inline constexpr u32 kMaxChannels = 200;
// Those from here on are of the engine's own systems: the world that is shared, the events.
inline constexpr u32 kFirstEngineChannel = 150;

struct SessionEvent
{
    enum class Kind : u8
    {
        // On a guest: it is in. An event PlayerEntered follows for each player there is, its own too.
        Joined,
        // On a guest: it is out, or could not enter, for `reason`. The session is Idle again, without
        // players.
        Ended,
        // On the host: a computer is in, and can be sent to. Its players follow.
        PeerEntered,
        // On the host: after its players, `reason` says why.
        PeerLeft,
        // Everywhere, in the same order: `player` is whole even when it has left already.
        PlayerEntered,
        PlayerLeft,
        // `bytes`, sent by `peer` on `channel`. They can hold anything: read them with a BitReader.
        Message,
    };

    Kind kind = Kind::Message;
    PeerId peer = PeerId::None;
    Player player = {};
    EndReason reason = EndReason::Left;
    std::string_view text = {};
    Channel channel = {};
    std::span<const std::byte> bytes = {};
};

struct SessionDesc
{
    // The game and its version, for example "My game 1.2": only who has the same enters.
    std::string version = {};
    // Of the files of the game: only who has the same enters. 0 is a value like the others.
    u64 contentHash = 0;
    u32 maxPlayers = 4;
    // The players of this computer, from 1 to kMaxLocalPlayers. cleanPlayerName tidies them, and the host
    // changes those that somebody else has already.
    std::vector<std::string> players = {"Player"};
    // How long a computer can go without sending anything before it is out. Every computer sends something
    // five times a second at least, so this is the time it can stay blocked, for example on a loading.
    f32 timeoutSeconds = 10.0f;
};

// The computers and the players of one game. One computer hosts it, the others are its guests and talk only
// to it. Who plays alone hosts too, and lets nobody in: the game is written once.
//
//     Session session(library->createTransport(), desc);
//     session.host();                                            // alone
//     session.open(Address::everyNetwork(kDefaultPort));         // from now on with others
//     // or, on another computer:
//     session.join(*Address::parse("192.168.1.7"));
//     // at each frame:
//     session.update(seconds);
//     while (const SessionEvent* event = session.next()) { ... }
//     session.send(PeerId::Host, kMyChannel, Delivery::Unreliable, Lane::Urgent, bytes);
//     session.flush();
//
// One thread at a time. Destroying it leaves.
class Session
{
public:
    enum class State : u8
    {
        Idle,
        Hosting,
        Joining, // it has asked, and waits for the answer
        Joined,
    };

    Session(std::unique_ptr<Transport> transport, SessionDesc desc);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Starts a session of this computer's players alone. It must be Idle.
    void host();
    // Lets others in, at `address`. false, logged, when another program uses the port. It must be Hosting.
    [[nodiscard]] bool open(const Address& address);
    // Lets nobody else in. Who is in stays.
    void shut();
    [[nodiscard]] bool isOpen() const { return m_transport->listeningAddress().isValid(); }
    // Where others find it, with the port that the system chose for a port of 0.
    [[nodiscard]] Address address() const { return m_transport->listeningAddress(); }

    // Asks to enter: the answer is an event, Joined or Ended. false, logged, when the system cannot even try.
    // It must be Idle.
    [[nodiscard]] bool join(const Address& address);

    // Idle again, whatever it was, and without events: who calls knows. The session of a host ends for
    // everybody.
    void leave();

    // Takes in what has arrived, which next then gives one by one. `seconds` is the time since the last call.
    void update(f64 seconds);
    // The oldest event not seen yet, nullptr when there are no more. It is valid until the next call.
    [[nodiscard]] const SessionEvent* next();
    // Lets what was given to send leave now: once a frame, after the last send.
    void flush();

    // To a computer this one talks to: each of its guests for the host, the host for a guest. false as in
    // Transport::send, and when that computer is not in. At most kMaxGameMessageBytes.
    bool send(PeerId peer, Channel channel, Delivery delivery, Lane lane, std::span<const std::byte> bytes);
    void sendToAll(Channel channel, Delivery delivery, Lane lane, std::span<const std::byte> bytes);
    static constexpr usize kMaxGameMessageBytes = kMaxMessageBytes - 1;

    // The host puts a computer out, with its players: PlayerLeft and PeerLeft follow here too.
    void remove(PeerId peer, std::string_view text = {});

    [[nodiscard]] State state() const { return m_state; }
    [[nodiscard]] bool isHost() const { return m_state == State::Hosting; }
    // The one this computer hosts, or is in.
    [[nodiscard]] const Guid& id() const { return m_id; }
    [[nodiscard]] const SessionDesc& desc() const { return m_desc; }
    [[nodiscard]] u32 maxPlayers() const { return m_maxPlayers; }

    // This computer: None until it is in.
    [[nodiscard]] PeerId localPeer() const { return m_localPeer; }
    // All that are in, in the order of their slots.
    [[nodiscard]] std::span<const Player> players() const { return m_players; }
    [[nodiscard]] const Player* player(PlayerId id) const;
    // The computers this one talks to, in the order they came.
    [[nodiscard]] std::span<const PeerId> peers() const { return m_peers; }
    // Between that computer and the host, there and back: every computer knows that of all, a second old at
    // most. 0 for the host, and until it has been measured.
    [[nodiscard]] f32 pingMilliseconds(PeerId peer) const;
    // Of the connection with a computer of peers().
    [[nodiscard]] std::optional<ConnectionStatistics> statistics(PeerId peer) const;

private:
    enum class Message : u8;
    enum class Stage : u8
    {
        Greeting, // the guest has still to say who it is, or the host to answer
        Welcomed, // the host has let it in, and waits for its first word
        In,
    };
    struct Link
    {
        ConnectionId connection = {};
        PeerId peer = PeerId::None;
        Stage stage = Stage::Greeting;
        bool connected = false;
        f64 since = 0.0; // all in the time of the session
        f64 heard = 0.0;
        f64 sent = 0.0;
        std::vector<Player> entering = {}; // Welcomed: they have their places already
    };
    struct Ping
    {
        PeerId peer = PeerId::None;
        f32 milliseconds = 0.0f;
    };

    void take(const TransportEvent& event);
    void takeRequest(const TransportEvent& event);
    // These are false for what is not a message of a session, or not now.
    bool takeMessage(Link& link, std::span<const std::byte> bytes);
    bool takeHello(Link& link, BitReader& reader);
    bool takeWelcome(Link& link, BitReader& reader);
    bool takePlayersEntered(BitReader& reader);
    bool takePlayersLeft(BitReader& reader);
    bool takePings(BitReader& reader);
    void sayHello(Link& link);
    void enter(Link& link);

    void checkSilence();
    // Ends a connection because this end wants so: the other is told why.
    void refuse(ConnectionId connection, EndReason reason, std::string_view text = {});
    // After a connection has ended, whoever wanted it. On a guest the session ends with it.
    void lost(ConnectionId connection, EndReason reason, std::string_view text);
    void clear();

    // False when the place or the number are of somebody else.
    bool addPlayer(Player player);
    void removePlayers(PeerId peer, EndReason reason);
    void push(SessionEvent event);
    void updatePeers();
    [[nodiscard]] Link* find(ConnectionId connection);
    [[nodiscard]] Link* find(PeerId peer);
    [[nodiscard]] const Link* find(PeerId peer) const;
    [[nodiscard]] bool takesSlot(u8 slot) const;
    [[nodiscard]] std::string freeName(std::string_view wanted) const;

    [[nodiscard]] BitWriter begin(Message message);
    void post(Link& link, Delivery delivery, BitWriter& writer) { post(link, delivery, writer.finish()); }
    void post(Link& link, Delivery delivery, std::span<const std::byte> bytes);
    void postToOthers(PeerId except, BitWriter& writer);

    std::unique_ptr<Transport> m_transport;
    SessionDesc m_desc;
    State m_state = State::Idle;
    Guid m_id;
    u32 m_maxPlayers = 0;
    PeerId m_localPeer = PeerId::None;
    u16 m_lastPeer = 0;
    u16 m_lastPlayer = 0;
    std::vector<Player> m_players;
    std::vector<Link> m_links;
    std::vector<PeerId> m_peers; // those of the links that are in
    std::vector<Ping> m_pings;
    f64 m_time = 0.0;
    f64 m_pingsSent = 0.0;

    struct Queued
    {
        SessionEvent event = {};
        std::string text = {};
    };
    std::vector<Queued> m_events;
    usize m_nextEvent = 0;
    SessionEvent m_message; // of the game, to be shown when m_events is over; from nobody when there is none
    Queued m_shown;
    std::vector<std::byte> m_bytes; // of the message being written
};

// A name as the others see it: letters of UTF-8 that can be drawn on one line, kMaxNameLetters at most,
// without spaces around. Empty when nothing is left.
[[nodiscard]] std::string cleanPlayerName(std::string_view name);
inline constexpr u32 kMaxNameLetters = 24;

} // namespace kay::net

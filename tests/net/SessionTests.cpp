// SPDX-License-Identifier: MIT
#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "NetFixture.h"
#include "ScopedLogLevel.h"
#include "kay/net/Session.h"

using namespace kay;
using namespace kay::net;
using kay::tests::TestNetwork;
using Kind = SessionEvent::Kind;

namespace
{

constexpr Channel kTestChannel{3};

// A SessionEvent that stays.
struct Seen
{
    SessionEvent event = {};
    std::string text = {};
    std::string bytes = {};
};

// Computers that share a network, and go on together.
class TestParty
{
public:
    explicit TestParty(TestNetwork::Kind kind = TestNetwork::Kind::Memory) : m_network(kind) {}

    TestNetwork& network() { return m_network; }

    Session& add(const SessionDesc& desc)
    {
        m_computers.push_back(
            {.session = std::make_unique<Session>(m_network.createTransport(), desc), .seen = {}});
        return *m_computers.back().session;
    }
    Session& host(SessionDesc desc)
    {
        Session& session = add(desc);
        session.host();
        REQUIRE(session.open(Address::thisComputer(0)));
        return session;
    }
    // One more computer, which has asked to enter the first.
    Session& guest(const SessionDesc& desc)
    {
        Session& session = add(desc);
        REQUIRE(session.join(at(0).address()));
        return session;
    }
    Session& at(usize computer) { return *m_computers[computer].session; }
    std::vector<Seen>& seen(usize computer) { return m_computers[computer].seen; }

    // A frame of everybody.
    void step()
    {
        m_network.step();
        const f64 now = m_network.seconds();
        for (Computer& computer : m_computers)
        {
            if (!computer.stuck)
            {
                computer.session->update(now - m_last);
                while (const SessionEvent* const event = computer.session->next())
                {
                    computer.seen.push_back(
                        {.event = *event,
                         .text = std::string(event->text),
                         .bytes = {reinterpret_cast<const char*>(event->bytes.data()), event->bytes.size()}});
                }
                computer.session->flush();
            }
        }
        m_last = now;
    }
    void run(f64 seconds)
    {
        for (const f64 end = m_network.seconds() + seconds; m_network.seconds() < end;)
        {
            step();
        }
    }
    template <typename Condition>
    void until(Condition&& condition)
    {
        const f64 end = m_network.seconds() + 30.0;
        while (!condition() && m_network.seconds() < end)
        {
            step();
        }
        REQUIRE(condition());
    }
    void untilJoined(usize computer)
    {
        until([&] { return at(computer).state() == Session::State::Joined; });
        // And the host knows it.
        until([&] { return at(0).players().size() == at(computer).players().size(); });
    }
    void untilEnded(usize computer)
    {
        until([&] { return at(computer).state() == Session::State::Idle; });
    }
    // One that no longer does anything, as when its program is blocked.
    void setStuck(usize computer, bool stuck) { m_computers[computer].stuck = stuck; }

    u32 count(usize computer, Kind kind)
    {
        return static_cast<u32>(std::ranges::count_if(seen(computer), [kind](const Seen& seen)
                                                      { return seen.event.kind == kind; }));
    }
    const Seen& last(usize computer) { return seen(computer).back(); }

private:
    struct Computer
    {
        std::unique_ptr<Session> session;
        std::vector<Seen> seen;
        bool stuck = false;
    };
    TestNetwork m_network;
    std::vector<Computer> m_computers;
    f64 m_last = 0.0;
};

SessionDesc descOf(std::vector<std::string> players)
{
    SessionDesc desc;
    desc.version = "Test 1.0";
    desc.contentHash = 77;
    desc.players = std::move(players);
    return desc;
}

std::vector<std::string> namesOf(const Session& session)
{
    std::vector<std::string> names;
    for (const Player& player : session.players())
    {
        names.push_back(player.name);
    }
    return names;
}

using Names = std::vector<std::string>;

std::span<const std::byte> bytesOf(std::string_view text)
{
    return std::as_bytes(std::span(text));
}

std::vector<Player> playersOf(const Session& session)
{
    return {session.players().begin(), session.players().end()};
}

} // namespace

TEST_CASE("net::Session: who plays alone hosts, and nobody can enter")
{
    TestParty party;
    Session& alone = party.add(descOf({"Anna", "Bruno"}));
    CHECK((alone.state() == Session::State::Idle));
    CHECK(alone.players().empty());
    alone.host();
    CHECK(alone.isHost());
    CHECK_FALSE(alone.isOpen());
    CHECK((alone.localPeer() == PeerId::Host));
    CHECK(alone.id().isValid());
    party.step();
    // The same events as for anybody else.
    REQUIRE(party.seen(0).size() == 2);
    CHECK((party.seen(0)[0].event.kind == Kind::PlayerEntered));
    CHECK((party.seen(0)[0].event.player == alone.players()[0]));
    CHECK((party.seen(0)[1].event.player.name == "Bruno"));
    CHECK((namesOf(alone) == Names{"Anna", "Bruno"}));
    CHECK(alone.players()[1].slot == 1);
    CHECK(alone.peers().empty());

    alone.leave();
    CHECK((alone.state() == Session::State::Idle));
    CHECK(alone.players().empty());
    CHECK_FALSE(alone.id().isValid());
    alone.host();
    CHECK(alone.players().size() == 2);
}

TEST_CASE("net::Session: guests enter, leave and come back, and everybody has the same list")
{
    for (const TestNetwork::Kind kind : {TestNetwork::Kind::Memory, TestNetwork::Kind::Sockets})
    {
        CAPTURE(static_cast<int>(kind));
        TestParty party(kind);
        Session& host = party.host(descOf({"Anna"}));
        Session& bruno = party.guest(descOf({"Bruno"}));
        CHECK((bruno.state() == Session::State::Joining));
        party.untilJoined(1);
        Session& others = party.guest(descOf({"Carla", "Dario"}));
        party.untilJoined(2);
        party.until([&] { return bruno.players().size() == 4; });

        CHECK((namesOf(host) == Names{"Anna", "Bruno", "Carla", "Dario"}));
        CHECK((playersOf(bruno) == playersOf(host)));
        CHECK((playersOf(others) == playersOf(host)));
        CHECK((bruno.id() == host.id()));
        CHECK(bruno.maxPlayers() == 4);
        CHECK((host.peers().size() == 2));
        CHECK((others.players()[2].peer == others.localPeer()));
        CHECK((bruno.players()[2].peer == others.localPeer()));
        CHECK(std::ranges::equal(others.peers(), std::array{PeerId::Host}));

        // What each has been told, and in which order.
        CHECK((party.seen(1)[0].event.kind == Kind::Joined));
        CHECK((party.seen(1)[1].event.player.name == "Anna"));
        CHECK(party.count(1, Kind::PlayerEntered) == 4);
        CHECK((party.seen(0)[1].event.kind == Kind::PeerEntered));
        CHECK((party.seen(0)[2].event.player.name == "Bruno"));
        CHECK(party.count(2, Kind::PlayerEntered) == 4);

        bruno.leave();
        party.until([&] { return others.players().size() == 3; });
        CHECK((namesOf(others) == Names{"Anna", "Carla", "Dario"}));
        CHECK((party.last(2).event.kind == Kind::PlayerLeft));
        CHECK((party.last(2).event.player.name == "Bruno"));
        CHECK((party.last(2).event.reason == EndReason::Left));
        CHECK((party.last(0).event.kind == Kind::PeerLeft));
        CHECK((party.last(0).event.reason == EndReason::Left));

        // In the place that is free, but as somebody else.
        const PlayerId before = party.seen(0)[2].event.player.id;
        REQUIRE(bruno.join(host.address()));
        party.untilJoined(1);
        party.until([&] { return others.players().size() == 4; });
        CHECK((namesOf(others) == Names{"Anna", "Bruno", "Carla", "Dario"}));
        CHECK((host.players()[1].id != before));
        CHECK((host.player(before) == nullptr));
        CHECK((host.player(host.players()[1].id) == &host.players()[1]));

        host.leave();
        party.untilEnded(1);
        party.untilEnded(2);
        CHECK((party.last(1).event.kind == Kind::Ended));
        CHECK((party.last(1).event.reason == EndReason::HostLeft));
        CHECK(bruno.players().empty());
    }
}

TEST_CASE("net::Session: the host says no, and the guest knows why")
{
    TestParty party;
    SessionDesc desc = descOf({"Anna", "Bruno"});
    desc.maxPlayers = 3;
    Session& host = party.host(desc);

    SUBCASE("full")
    {
        party.guest(descOf({"Carla", "Dario"})); // one place only
        party.untilEnded(1);
        CHECK((party.last(1).event.reason == EndReason::Full));
        party.guest(descOf({"Carla"}));
        party.untilJoined(2);
        party.guest(descOf({"Dario"}));
        party.untilEnded(3);
        CHECK((party.last(3).event.reason == EndReason::Full));
        // And those that were in have heard nothing of it.
        CHECK(party.count(2, Kind::PlayerEntered) == 3);
        CHECK(host.peers().size() == 1);
    }
    SUBCASE("another version")
    {
        SessionDesc other = descOf({"Carla"});
        other.version = "Test 1.1";
        party.guest(other);
        party.untilEnded(1);
        CHECK((party.last(1).event.reason == EndReason::OtherVersion));
        CHECK((party.last(1).text == "Test 1.0"));
    }
    SUBCASE("other files")
    {
        SessionDesc other = descOf({"Carla"});
        other.contentHash = 78;
        party.guest(other);
        party.untilEnded(1);
        CHECK((party.last(1).event.reason == EndReason::OtherContent));
    }
    SUBCASE("closed after the guest has asked")
    {
        party.guest(descOf({"Carla"}));
        host.shut();
        party.untilEnded(1);
        CHECK((party.last(1).event.reason != EndReason::Failed));
    }
    SUBCASE("nobody there")
    {
        Session& guest = party.add(descOf({"Carla"}));
        REQUIRE(guest.join(Address::thisComputer(1)));
        party.untilEnded(1);
        CHECK((party.last(1).event.reason == EndReason::Unreachable));
        // It can try again.
        REQUIRE(guest.join(host.address()));
        party.untilJoined(1);
    }
    CHECK(party.count(0, Kind::PeerLeft) == 0);
}

TEST_CASE("net::Session: the host puts a computer out")
{
    TestParty party;
    Session& host = party.host(descOf({"Anna"}));
    party.guest(descOf({"Bruno"}));
    party.untilJoined(1);
    party.guest(descOf({"Carla"}));
    party.untilJoined(2);

    host.remove(party.at(1).localPeer(), "enough");
    CHECK((namesOf(host) == Names{"Anna", "Carla"}));
    party.untilEnded(1);
    CHECK((party.last(1).event.reason == EndReason::Removed));
    CHECK((party.last(1).text == "enough"));
    party.until([&] { return party.at(2).players().size() == 2; });
    CHECK((party.last(2).event.reason == EndReason::Removed));
    CHECK((party.last(0).event.kind == Kind::PeerLeft));
    host.remove(static_cast<PeerId>(99)); // nobody: nothing
}

TEST_CASE("net::Session: the messages of the game reach who they are for, after the players they come from")
{
    for (const TestNetwork::Kind kind : {TestNetwork::Kind::Memory, TestNetwork::Kind::Sockets})
    {
        CAPTURE(static_cast<int>(kind));
        TestParty party(kind);
        party.network().setConditions({.delayMilliseconds = 20.0f, .jitterMilliseconds = 8.0f, .loss = 0.2f});
        Session& host = party.host(descOf({"Anna"}));
        Session& bruno = party.guest(descOf({"Bruno"}));
        CHECK_FALSE(bruno.send(PeerId::Host, kTestChannel, Delivery::Reliable, Lane::Bulk, bytesOf("early")));
        // The very first thing, on the lane that does not wait for the other.
        party.until([&] { return bruno.state() == Session::State::Joined; });
        REQUIRE(bruno.send(PeerId::Host, kTestChannel, Delivery::Reliable, Lane::Bulk, bytesOf("hello")));
        party.until([&] { return party.count(0, Kind::Message) == 1; });
        const Seen& message = party.last(0);
        CHECK((message.bytes == "hello"));
        CHECK((message.event.channel == kTestChannel));
        CHECK((message.event.peer == bruno.localPeer()));
        CHECK(party.count(0, Kind::PlayerEntered) == 2);

        party.guest(descOf({"Carla"}));
        party.untilJoined(2);
        host.sendToAll(Channel{0}, Delivery::Reliable, Lane::Urgent, bytesOf("everybody"));
        REQUIRE(host.send(bruno.localPeer(), Channel{199}, Delivery::Reliable, Lane::Urgent, {}));
        party.until([&] { return party.count(1, Kind::Message) == 2 && party.count(2, Kind::Message) == 1; });
        CHECK((party.last(2).bytes == "everybody"));
        CHECK((party.last(1).bytes.empty()));
        CHECK((party.last(1).event.channel == Channel{199}));
        // Guests do not talk to each other.
        CHECK_FALSE(bruno.send(party.at(2).localPeer(), kTestChannel, Delivery::Reliable, Lane::Urgent,
                               bytesOf("psst")));
    }
}

TEST_CASE("net::Session: who disappears is put out, and who only stops for a while is not")
{
    TestParty party;
    SessionDesc desc = descOf({"Anna"});
    desc.timeoutSeconds = 2.0f;
    party.host(desc);
    desc.players = {"Bruno"};
    party.guest(desc);
    party.untilJoined(1);
    desc.players = {"Carla"};
    party.guest(desc);
    party.untilJoined(2);

    // Nobody says anything of the game: it is the sessions that keep in touch.
    party.run(10.0);
    CHECK(party.at(0).players().size() == 3);

    party.setStuck(1, true);
    party.run(1.5);
    CHECK(party.at(0).players().size() == 3);
    party.setStuck(1, false);
    party.run(3.0);
    CHECK(party.at(2).players().size() == 3);

    party.setStuck(1, true);
    const f64 start = party.network().seconds();
    party.until([&] { return party.at(0).players().size() == 2; });
    CHECK(party.network().seconds() - start < 2.5);
    CHECK((party.last(0).event.reason == EndReason::TimedOut));
    party.until([&] { return party.at(2).players().size() == 2; });
    CHECK((party.last(2).event.reason == EndReason::TimedOut));
    party.setStuck(1, false);
    party.untilEnded(1);
    CHECK((party.last(1).event.reason == EndReason::TimedOut));

    // The host itself, blocked for much longer than that in one frame, finds everybody where they were: only
    // the others can decide that it is gone.
    party.setStuck(0, true);
    party.untilEnded(2);
    CHECK((party.last(2).event.reason == EndReason::TimedOut));
}

TEST_CASE("net::Session: after many have come and gone everybody has the same list")
{
    for (const u64 seed : {1u, 2u, 3u})
    {
        CAPTURE(seed);
        TestParty party;
        party.network().setConditions(
            {.delayMilliseconds = 25.0f, .jitterMilliseconds = 10.0f, .loss = 0.1f, .reordered = 0.1f});
        SessionDesc desc = descOf({"Host"});
        desc.maxPlayers = 6;
        Session& host = party.host(desc);
        for (int i = 0; i < 5; ++i)
        {
            desc.players = i == 0 ? Names{"Same", "Same"} : Names{"Same"};
            party.add(desc);
        }
        std::mt19937 random(static_cast<u32>(seed));
        for (int action = 0; action < 400; ++action)
        {
            const usize computer = 1 + random() % 5;
            Session& session = party.at(computer);
            if (session.state() == Session::State::Idle)
            {
                REQUIRE(session.join(host.address()));
            }
            else if (random() % 3 == 0)
            {
                session.leave(); // while it waits for the answer, too
            }
            else if (random() % 4 == 0 && !host.peers().empty())
            {
                host.remove(host.peers()[random() % host.peers().size()]);
            }
            party.run(0.005 * static_cast<f64>(random() % 30));
        }
        party.run(3.0);
        CHECK(party.count(0, Kind::PeerEntered) > 100);
        CHECK(party.count(0, Kind::PeerEntered) == party.count(0, Kind::PeerLeft) + host.peers().size());
        usize joined = 0;
        for (usize computer = 1; computer <= 5; ++computer)
        {
            const Session& session = party.at(computer);
            CHECK((session.state() != Session::State::Joining));
            if (session.state() == Session::State::Joined)
            {
                joined += 1;
                CHECK((playersOf(session) == playersOf(host)));
            }
        }
        CHECK(joined == host.peers().size());
        for (usize i = 0; i + 1 < host.players().size(); ++i)
        {
            CHECK(host.players()[i].slot < host.players()[i + 1].slot);
        }
    }
}

TEST_CASE("net::Session: the time to the host is known to all")
{
    TestParty party;
    party.network().setConditions({.delayMilliseconds = 30.0f});
    Session& host = party.host(descOf({"Anna"}));
    Session& bruno = party.guest(descOf({"Bruno"}));
    party.untilJoined(1);
    party.guest(descOf({"Carla"}));
    party.untilJoined(2);
    party.run(5.0);
    for (usize computer = 0; computer < 3; ++computer)
    {
        CAPTURE(computer);
        CHECK(party.at(computer).pingMilliseconds(bruno.localPeer()) >= 55.0f);
        CHECK(party.at(computer).pingMilliseconds(bruno.localPeer()) <= 90.0f);
        CHECK(party.at(computer).pingMilliseconds(PeerId::Host) == 0.0f);
    }
    CHECK(host.statistics(bruno.localPeer()).has_value());
    CHECK(bruno.statistics(PeerId::Host).has_value());
    CHECK_FALSE(bruno.statistics(party.at(2).localPeer()).has_value());
}

TEST_CASE("net::Session: names are tidied, and no two players have the same")
{
    CHECK((cleanPlayerName("  Anna \n") == "Anna"));
    CHECK((cleanPlayerName("Zo\xc3\xab \xe2\x98\x85") == "Zo\xc3\xab \xe2\x98\x85"));
    CHECK((cleanPlayerName("a\x01\x7f\xe2\x80\xae"
                           "b") == "ab")); // the mark that turns the text
    CHECK((cleanPlayerName("\xff\xc3") == ""));
    CHECK((cleanPlayerName("\xc0\xaf\xed\xa0\x80x") == "x")); // too long, and half of a pair
    CHECK((cleanPlayerName(std::string(40, 'a')) == std::string(24, 'a')));

    TestParty party;
    Session& host = party.host(descOf({"Anna", "Anna"}));
    party.guest(descOf({"Anna", "\t"}));
    party.untilJoined(1);
    CHECK((namesOf(party.at(1)) == Names{"Anna", "Anna (2)", "Anna (3)", "Player"}));
    CHECK((playersOf(party.at(1)) == playersOf(host)));
}

TEST_CASE("net::Session: what is not a guest does no harm")
{
    TestParty party;
    Session& host = party.host(descOf({"Anna"}));
    party.guest(descOf({"Bruno"}));
    party.untilJoined(1);

    // A program of ours that says nothing, one that says something else, and one that begins well.
    const std::unique_ptr<Transport> stranger = party.network().createTransport();
    SUBCASE("silent")
    {
        static_cast<void>(stranger->connect(host.address()));
        party.run(20.0);
    }
    SUBCASE("something else")
    {
        const tests::ScopedLogLevel quiet(LogLevel::Error);
        u32 random = 1;
        for (int i = 0; i < 200; ++i)
        {
            const ConnectionId connection = stranger->connect(host.address());
            bool over = false; // in 5 seconds at most, those of a word that means nothing yet
            for (int frame = 0; frame < 1200 && !over; ++frame)
            {
                party.step();
                stranger->update();
                while (const TransportEvent* const event = stranger->next())
                {
                    if (event->kind == TransportEvent::Kind::Connected)
                    {
                        std::array<std::byte, 40> bytes{};
                        for (std::byte& byte : bytes)
                        {
                            random = random * 1664525u + 1013904223u;
                            byte = static_cast<std::byte>(random >> 24);
                        }
                        bytes[0] = static_cast<std::byte>(i % 20); // every kind of message, and some of none
                        static_cast<void>(stranger->send(connection, Delivery::Reliable, Lane::Urgent,
                                                         std::span(bytes).first(1 + random % 40)));
                    }
                    over = over || event->kind == TransportEvent::Kind::Disconnected;
                }
            }
            CHECK(over);
        }
    }
    CHECK((namesOf(host) == Names{"Anna", "Bruno"}));
    CHECK((namesOf(party.at(1)) == Names{"Anna", "Bruno"}));
    CHECK(party.count(0, Kind::PeerEntered) == 1);
    CHECK(party.count(1, Kind::PlayerEntered) == 2);
}

TEST_CASE("net::Session: a game that goes on allocates nothing")
{
    TestParty party;
    Session& host = party.host(descOf({"Anna"}));
    Session& guest = party.guest(descOf({"Bruno"}));
    party.untilJoined(1);
    const std::array<std::byte, 600> state{};
    u32 received = 0;
    const auto frame = [&](Session& session)
    {
        session.update(0.005);
        while (const SessionEvent* const event = session.next())
        {
            received += event->kind == Kind::Message ? 1u : 0u;
        }
        session.sendToAll(kTestChannel, Delivery::Unreliable, Lane::Urgent, state);
        session.flush();
    };
    const auto frames = [&](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            party.network().step();
            frame(host);
            frame(guest);
        }
    };
    frames(600);
    received = 0;
    const tests::AllocationCounter counter;
    frames(600);
    CHECK(counter.count() == 0);
    CHECK(received >= 1100);
}

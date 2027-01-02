// SPDX-License-Identifier: MIT
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "NetFixture.h"
#include "ScopedLogLevel.h"
#include "kay/math/Reflection.h"
#include "kay/net/BitStream.h"
#include "kay/net/Session.h"
#include "kay/net/SharedEvents.h"

namespace kay::tests
{

struct OpenDoor
{
    u32 door = 0;
    bool kicked = false;
};

struct DoorOpened
{
    u32 door = 0;
    std::string by = {};
    math::Vec3 position{0.0f};
};

KAY_DESCRIBED(OpenDoor);
KAY_DESCRIBED(DoorOpened);

KAY_REFLECT(OpenDoor, "tests.OpenDoor", 1, KAY_FIELD(door, .min = 0, .max = 9), KAY_FIELD(kicked))
KAY_REFLECT(DoorOpened, "tests.DoorOpened", 1, KAY_FIELD(door), KAY_FIELD(by),
            KAY_FIELD(position, .step = 0.01))

} // namespace kay::tests

using namespace kay;
using namespace kay::net;
using namespace kay::tests;

namespace
{

// A game of doors: who wants to open one asks, and everybody hears it open.
struct Doors
{
    SharedEvents events;
    std::unique_ptr<Session> session = {};
    std::vector<std::pair<PlayerId, u32>> asked = {};
    std::vector<DoorOpened> heard = {};
    std::vector<SessionEvent::Kind> seen = {};

    Doors()
    {
        events.addCommand<OpenDoor>(
            [this](PlayerId player, const OpenDoor& command)
            {
                asked.emplace_back(player, command.door);
                const Player* const who = session != nullptr ? session->player(player) : nullptr;
                events.sendEvent(
                    DoorOpened{.door = command.door, .by = who != nullptr ? who->name : "nobody"});
            });
        events.addEvent<DoorOpened>([this](const DoorOpened& event) { heard.push_back(event); });
    }
    ~Doors() { events.setSession(nullptr); }

    void start(std::unique_ptr<Transport> transport, std::vector<std::string> players)
    {
        SessionDesc desc;
        desc.contentHash = events.hash();
        desc.players = std::move(players);
        session = std::make_unique<Session>(std::move(transport), desc);
        events.setSession(session.get());
    }
    void update(f64 seconds)
    {
        session->update(seconds);
        while (const SessionEvent* const event = session->next())
        {
            if (!events.take(*event))
            {
                seen.push_back(event->kind);
            }
        }
        session->flush();
    }
    PlayerId player(std::string_view name) const
    {
        for (const Player& player : session->players())
        {
            if (player.name == name)
            {
                return player.id;
            }
        }
        return PlayerId::None;
    }
};

struct DoorsParty
{
    explicit DoorsParty(TestNetwork::Kind kind) : network(kind)
    {
        host.start(network.createTransport(), {"Anna"});
        host.session->host();
        REQUIRE(host.session->open(Address::thisComputer(0)));
        guest.start(network.createTransport(), {"Bruno", "Carla"});
        REQUIRE(guest.session->join(host.session->address()));
        other.start(network.createTransport(), {"Dino"});
        REQUIRE(other.session->join(host.session->address()));
        REQUIRE(until(
            [this] { return guest.session->players().size() == 4 && other.session->players().size() == 4; }));
    }

    template <typename Done>
    bool until(Done done)
    {
        for (u32 i = 0; i < 1000; ++i)
        {
            network.step();
            const f64 now = network.seconds();
            for (Doors* const computer : {&host, &guest, &other})
            {
                computer->update(now - last);
            }
            last = now;
            if (done())
            {
                return true;
            }
        }
        return false;
    }

    TestNetwork network;
    f64 last = 0.0;
    Doors host;
    Doors guest;
    Doors other;
};

} // namespace

TEST_CASE("net::SharedEvents: a command reaches the host alone, and an event everybody")
{
    auto kind = TestNetwork::Kind::Memory;
    SUBCASE("in memory") {}
    SUBCASE("on sockets")
    {
        kind = TestNetwork::Kind::Sockets;
    }
    DoorsParty party(kind);
    const PlayerId carla = party.guest.player("Carla");
    REQUIRE((carla != PlayerId::None));
    CHECK(party.guest.events.sendCommand(carla, OpenDoor{.door = 7}));
    CHECK(party.guest.heard.empty()); // the host decides
    REQUIRE(party.until([&] { return !party.guest.heard.empty() && !party.other.heard.empty(); }));
    REQUIRE(party.host.asked.size() == 1);
    CHECK((party.host.asked[0] == std::pair(carla, 7u)));
    CHECK(party.guest.asked.empty());
    CHECK(party.other.asked.empty());
    for (const Doors* const computer : {&party.host, &party.guest, &party.other})
    {
        REQUIRE(computer->heard.size() == 1);
        CHECK(computer->heard[0].door == 7);
        CHECK((computer->heard[0].by == "Carla"));
    }

    // The host's own player asks in the same way, and is answered within the call.
    CHECK(party.host.events.sendCommand(party.host.player("Anna"), OpenDoor{.door = 2}));
    REQUIRE(party.host.heard.size() == 2);
    CHECK((party.host.heard[1].by == "Anna"));
    REQUIRE(party.until([&] { return party.guest.heard.size() == 2 && party.other.heard.size() == 2; }));

    // To one alone.
    party.host.events.sendEventTo(party.other.session->localPeer(), DoorOpened{.door = 3});
    party.host.events.sendEventTo(PeerId::Host, DoorOpened{.door = 4});
    party.host.events.sendEvent(DoorOpened{.door = 5});
    REQUIRE(party.until([&] { return party.guest.heard.size() == 3 && party.other.heard.size() == 4; }));
    CHECK(party.guest.heard[2].door == 5);
    CHECK(party.other.heard[2].door == 3);
    CHECK(party.other.heard[3].door == 5);
    CHECK(party.host.heard[2].door == 4);
}

TEST_CASE("net::SharedEvents: who plays alone asks and hears too, and a session that is not begun does not")
{
    Doors alone;
    CHECK(alone.events.isHost());
    CHECK(alone.events.sendCommand(PlayerId::None, OpenDoor{.door = 1}));
    REQUIRE(alone.heard.size() == 1);
    CHECK((alone.heard[0].by == "nobody"));

    TestNetwork network(TestNetwork::Kind::Memory);
    Doors outside;
    outside.start(network.createTransport(), {"Elio"});
    CHECK_FALSE(outside.events.isHost());
    CHECK_FALSE(outside.events.sendCommand(PlayerId::None, OpenDoor{.door = 1}));
    CHECK(outside.asked.empty());
}

TEST_CASE("net::SharedEvents: who sends for somebody else, or what is no command, is put out")
{
    const ExpectedErrors expected;
    const auto sendRaw = [](DoorsParty& party, u64 index, PlayerId player, u32 door)
    {
        std::vector<std::byte> bytes;
        BitWriter writer(bytes);
        writer.bits(index, 2); // of the two messages of Doors
        writer.bits(static_cast<u64>(player), 16);
        writer.bits(door, 4);
        writer.boolean(false);
        party.guest.session->send(PeerId::Host, Channel{kFirstEngineChannel + 1}, Delivery::Reliable,
                                  Lane::Urgent, writer.finish());
    };
    const auto isPutOut = [](DoorsParty& party)
    {
        return party.until([&] { return party.guest.session->state() == Session::State::Idle; }) &&
               party.until([&] { return party.other.session->players().size() == 2; });
    };
    SUBCASE("as it should be")
    {
        DoorsParty party(TestNetwork::Kind::Memory);
        sendRaw(party, 0, party.guest.player("Bruno"), 9);
        CHECK(party.until([&] { return party.other.heard.size() == 1; }));
    }
    SUBCASE("for the player of another computer")
    {
        DoorsParty party(TestNetwork::Kind::Memory);
        sendRaw(party, 0, party.guest.player("Dino"), 9);
        CHECK(isPutOut(party));
        CHECK(party.host.asked.empty());
    }
    SUBCASE("a door that cannot be")
    {
        DoorsParty party(TestNetwork::Kind::Memory);
        sendRaw(party, 0, party.guest.player("Bruno"), 12);
        CHECK(isPutOut(party));
        CHECK(party.host.asked.empty());
    }
    SUBCASE("an event, which only the host sends")
    {
        DoorsParty party(TestNetwork::Kind::Memory);
        sendRaw(party, 1, party.guest.player("Bruno"), 1);
        CHECK(isPutOut(party));
        CHECK(party.other.heard.empty());
    }
    SUBCASE("a message that there is not")
    {
        DoorsParty party(TestNetwork::Kind::Memory);
        sendRaw(party, 3, party.guest.player("Bruno"), 1);
        CHECK(isPutOut(party));
    }
}

TEST_CASE("net::SharedEvents: other messages, or another order, are another game")
{
    const auto noCommand = [](PlayerId, const OpenDoor&) {};
    const auto noEvent = [](const DoorOpened&) {};
    SharedEvents one;
    one.addCommand<OpenDoor>(noCommand);
    one.addEvent<DoorOpened>(noEvent);
    SharedEvents same;
    same.addCommand<OpenDoor>(noCommand);
    same.addEvent<DoorOpened>(noEvent);
    SharedEvents turned;
    turned.addEvent<DoorOpened>(noEvent);
    turned.addCommand<OpenDoor>(noCommand);
    SharedEvents fewer;
    fewer.addCommand<OpenDoor>(noCommand);
    CHECK(one.hash() == same.hash());
    CHECK(one.hash() != turned.hash());
    CHECK(one.hash() != fewer.hash());
}

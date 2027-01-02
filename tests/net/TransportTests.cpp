// SPDX-License-Identifier: MIT
#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <memory>
#include <random>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#ifndef _WIN32
#    include <arpa/inet.h>
#    include <netinet/in.h>
#    include <sys/socket.h>
#    include <unistd.h>
#endif

#include "AllocationCounter.h"
#include "NetFixture.h"
#include "ScopedLogLevel.h"

using namespace kay;
using namespace kay::net;
using kay::tests::addressOf;
using kay::tests::connectTwo;
using kay::tests::ExpectedErrors;
using kay::tests::SeenEvent;
using kay::tests::takeEvents;
using kay::tests::TestConnection;
using kay::tests::TestNetwork;
using kay::tests::waitForEvent;
using EventKind = TransportEvent::Kind;

namespace
{

std::span<const std::byte> bytesOf(std::string_view text)
{
    return std::as_bytes(std::span(text));
}

std::string textOf(const SeenEvent& seen)
{
    return {reinterpret_cast<const char*>(seen.bytes.data()), seen.bytes.size()};
}

// Runs the test on both.
TestNetwork::Kind eachNetwork()
{
    TestNetwork::Kind kind = TestNetwork::Kind::Memory;
    SUBCASE("in memory") {}
    SUBCASE("on the sockets")
    {
        kind = TestNetwork::Kind::Sockets;
    }
    return kind;
}

// A message that says which one it is, and that can be checked: the number, then bytes that follow from it.
std::vector<std::byte> numbered(u32 number, usize size)
{
    std::vector<std::byte> bytes(std::max(size, sizeof(number)));
    std::memcpy(bytes.data(), &number, sizeof(number));
    for (usize i = sizeof(number); i < bytes.size(); ++i)
    {
        bytes[i] = static_cast<std::byte>((number * 31u + i * 7u) & 0xffu);
    }
    return bytes;
}

u32 numberOf(const SeenEvent& seen)
{
    u32 number = 0;
    REQUIRE((seen.bytes.size() >= sizeof(number)));
    std::memcpy(&number, seen.bytes.data(), sizeof(number));
    return number;
}

} // namespace

TEST_CASE("net::Transport: two ends find each other and talk")
{
    TestNetwork network(eachNetwork());
    const std::unique_ptr<Transport> host = network.createTransport();
    const std::unique_ptr<Transport> guest = network.createTransport();
    CHECK_FALSE(host->listeningAddress().isValid());
    REQUIRE(host->listen(Address::everyNetwork(0)));
    CHECK(host->listeningAddress().port() != 0);

    const ConnectionId atGuest = guest->connect(addressOf(*host));
    REQUIRE(atGuest.isValid());
    CHECK_FALSE(guest->send(atGuest, Delivery::Reliable, Lane::Urgent, bytesOf("too early")));

    const SeenEvent request = waitForEvent(network, *host);
    REQUIRE((request.event.kind == EventKind::Request));
    CHECK(request.event.address.isIpv4());
    CHECK((request.event.address.bytes() == Address::thisComputer(1).bytes()));
    const ConnectionId atHost = request.event.connection;
    CHECK_FALSE(host->send(atHost, Delivery::Reliable, Lane::Urgent, bytesOf("too early")));
    REQUIRE(host->accept(atHost));

    SeenEvent seen = waitForEvent(network, *host);
    CHECK((seen.event.kind == EventKind::Connected));
    CHECK((seen.event.connection == atHost));
    seen = waitForEvent(network, *guest);
    CHECK((seen.event.kind == EventKind::Connected));
    CHECK((seen.event.connection == atGuest));

    REQUIRE(guest->send(atGuest, Delivery::Reliable, Lane::Urgent, bytesOf("hello")));
    guest->flush();
    seen = waitForEvent(network, *host);
    CHECK((seen.event.kind == EventKind::Message));
    CHECK((seen.event.connection == atHost));
    CHECK((seen.event.delivery == Delivery::Reliable));
    CHECK((seen.event.lane == Lane::Urgent));
    CHECK((textOf(seen) == "hello"));

    REQUIRE(host->send(atHost, Delivery::Unreliable, Lane::Bulk, bytesOf("welcome")));
    host->flush();
    seen = waitForEvent(network, *guest);
    CHECK((seen.event.kind == EventKind::Message));
    CHECK((seen.event.delivery == Delivery::Unreliable));
    CHECK((seen.event.lane == Lane::Bulk));
    CHECK((textOf(seen) == "welcome"));

    const std::optional<ConnectionStatistics> statistics = guest->statistics(atGuest);
    REQUIRE(statistics.has_value());
    CHECK(statistics->loss >= 0.0f);
    CHECK(statistics->loss <= 1.0f);
    CHECK(statistics->pingMilliseconds < 1000.0f);
}

TEST_CASE("net::Transport: the host can say no, and why")
{
    TestNetwork network(eachNetwork());
    const std::unique_ptr<Transport> host = network.createTransport();
    const std::unique_ptr<Transport> guest = network.createTransport();
    REQUIRE(host->listen(Address::thisComputer(0)));
    const ConnectionId atGuest = guest->connect(addressOf(*host));
    const SeenEvent request = waitForEvent(network, *host);
    host->close(request.event.connection, 7, "the game is full");

    const SeenEvent seen = waitForEvent(network, *guest);
    CHECK((seen.event.kind == EventKind::Disconnected));
    CHECK((seen.event.connection == atGuest));
    CHECK((seen.event.reason == DisconnectReason::Closed));
    CHECK(seen.event.code == 7);
    CHECK((seen.text == "the game is full"));
    CHECK_FALSE(guest->statistics(atGuest).has_value());
    CHECK_FALSE(host->accept(request.event.connection));
}

TEST_CASE("net::Transport: who closes without a word is not given any")
{
    TestNetwork network(eachNetwork());
    TestConnection ends = connectTwo(network);
    ends.host->close(ends.atHost, 2);
    const SeenEvent seen = waitForEvent(network, *ends.guest);
    CHECK((seen.event.kind == EventKind::Disconnected));
    CHECK(seen.event.code == 2);
    CHECK((seen.text == ""));
}

TEST_CASE("net::Transport: what was sent before the end arrives before it")
{
    TestNetwork network(eachNetwork());
    TestConnection ends = connectTwo(network);
    for (u32 i = 0; i < 20; ++i)
    {
        REQUIRE(ends.guest->send(ends.atGuest, Delivery::Reliable, i % 2 == 0 ? Lane::Urgent : Lane::Bulk,
                                 numbered(i, 1000)));
    }
    ends.guest->close(ends.atGuest, 3, "goodbye");
    // Of this end there is nothing more to know.
    CHECK_FALSE(ends.guest->send(ends.atGuest, Delivery::Reliable, Lane::Urgent, bytesOf("late")));
    CHECK_FALSE(ends.guest->statistics(ends.atGuest).has_value());
    ends.guest->close(ends.atGuest);

    std::set<u32> arrived;
    SeenEvent seen = waitForEvent(network, *ends.host);
    for (; seen.event.kind == EventKind::Message; seen = waitForEvent(network, *ends.host))
    {
        arrived.insert(numberOf(seen));
    }
    CHECK(arrived.size() == 20);
    CHECK((seen.event.kind == EventKind::Disconnected));
    CHECK((seen.event.reason == DisconnectReason::Closed));
    CHECK(seen.event.code == 3);
    CHECK((seen.text == "goodbye"));
    for (int i = 0; i < 20; ++i)
    {
        network.step();
        CHECK(takeEvents(*ends.guest).empty());
        CHECK(takeEvents(*ends.host).empty());
    }
}

TEST_CASE("net::Transport: destroying an end closes its connections")
{
    TestNetwork network(eachNetwork());
    TestConnection ends = connectTwo(network);
    ends.host.reset();
    const SeenEvent seen = waitForEvent(network, *ends.guest);
    CHECK((seen.event.kind == EventKind::Disconnected));
    CHECK((seen.event.reason == DisconnectReason::Closed));
}

TEST_CASE("net::Transport: the longest message arrives whole")
{
    TestNetwork network(eachNetwork());
    const TestConnection ends = connectTwo(network);
    const std::vector<std::byte> message = numbered(1, kMaxMessageBytes);
    REQUIRE(ends.host->send(ends.atHost, Delivery::Reliable, Lane::Bulk, message));
    ends.host->flush();
    const SeenEvent seen = waitForEvent(network, *ends.guest);
    CHECK((seen.event.kind == EventKind::Message));
    CHECK((seen.bytes == message));
}

TEST_CASE("net::Transport: on a bad network the reliable messages keep their order and the others get lost")
{
    TestNetwork network(eachNetwork());
    const TestConnection ends = connectTwo(network);
    network.setConditions(
        {.delayMilliseconds = 10.0f, .jitterMilliseconds = 10.0f, .loss = 0.2f, .reordered = 0.2f});
    constexpr u32 kCount = 300;
    constexpr u32 kUnreliable = 1'000'000;
    std::array<std::vector<u32>, kLaneCount> reliable;
    std::vector<u32> unreliable;
    const auto take = [&]
    {
        for (const SeenEvent& seen : takeEvents(*ends.guest))
        {
            REQUIRE((seen.event.kind == EventKind::Message));
            const u32 number = numberOf(seen);
            CHECK((seen.bytes == numbered(number, seen.bytes.size())));
            if (seen.event.delivery == Delivery::Reliable)
            {
                reliable[static_cast<usize>(seen.event.lane)].push_back(number);
            }
            else
            {
                unreliable.push_back(number - kUnreliable);
            }
        }
    };
    for (u32 i = 0; i < kCount; ++i)
    {
        REQUIRE(ends.host->send(ends.atHost, Delivery::Reliable, Lane::Urgent, numbered(i, 4 + i % 50)));
        REQUIRE(ends.host->send(ends.atHost, Delivery::Reliable, Lane::Bulk, numbered(i, 200)));
        REQUIRE(
            ends.host->send(ends.atHost, Delivery::Unreliable, Lane::Urgent, numbered(kUnreliable + i, 60)));
        ends.host->flush();
        take();
        network.step();
    }
    const f64 start = network.seconds();
    while ((reliable[0].size() < kCount || reliable[1].size() < kCount) && network.seconds() - start < 30.0)
    {
        ends.host->update();
        take();
        network.step();
    }
    for (const std::vector<u32>& lane : reliable)
    {
        CHECK(lane.size() == kCount);
        CHECK(std::ranges::is_sorted(lane));
    }
    CAPTURE(unreliable.size());
    CHECK(unreliable.size() > kCount / 2);
    CHECK(unreliable.size() < kCount);
    CHECK_FALSE(std::ranges::is_sorted(unreliable));
    CHECK((std::set<u32>(unreliable.begin(), unreliable.end()).size() == unreliable.size()));
}

TEST_CASE("net::Transport: an end that disappears is found out by its silence")
{
    TestNetwork network(eachNetwork());
    const TestConnection ends = connectTwo(network, 0.5f);
    if (network.isMemory())
    {
        network.memory().unplug(*ends.guest);
    }
    else
    {
        network.setConditions({.loss = 1.0f});
    }
    // Both keep talking: nobody is told that what they say is lost.
    const f64 start = network.seconds();
    std::vector<SeenEvent> atHost;
    std::vector<SeenEvent> atGuest;
    while ((atHost.empty() || atGuest.empty()) && network.seconds() - start < 20.0)
    {
        ends.host->send(ends.atHost, Delivery::Reliable, Lane::Urgent, bytesOf("are you there?"));
        ends.guest->send(ends.atGuest, Delivery::Unreliable, Lane::Urgent, bytesOf("are you there?"));
        network.step();
        std::ranges::move(takeEvents(*ends.host), std::back_inserter(atHost));
        std::ranges::move(takeEvents(*ends.guest), std::back_inserter(atGuest));
    }
    for (const std::vector<SeenEvent>* const seen : {&atHost, &atGuest})
    {
        REQUIRE(seen->size() == 1);
        CHECK((seen->front().event.kind == EventKind::Disconnected));
        CHECK((seen->front().event.reason == DisconnectReason::TimedOut));
    }
}

TEST_CASE("net::Transport: silence alone does not end a connection")
{
    TestNetwork network(eachNetwork());
    const TestConnection ends = connectTwo(network, 0.5f);
    const f64 start = network.seconds();
    while (network.seconds() - start < 1.5)
    {
        CHECK(takeEvents(*ends.host).empty());
        CHECK(takeEvents(*ends.guest).empty());
        network.step();
    }
    REQUIRE(ends.host->send(ends.atHost, Delivery::Reliable, Lane::Urgent, bytesOf("still here")));
    ends.host->flush();
    CHECK((textOf(waitForEvent(network, *ends.guest)) == "still here"));
}

TEST_CASE("net::Transport: where nobody listens nobody answers")
{
    TestNetwork network(eachNetwork());
    const std::unique_ptr<Transport> host = network.createTransport();
    const std::unique_ptr<Transport> guest = network.createTransport(0.5f);
    REQUIRE(host->listen(Address::thisComputer(0)));
    const Address address = addressOf(*host);
    host->stopListening();
    CHECK_FALSE(host->listeningAddress().isValid());

    const ConnectionId connection = guest->connect(address);
    const SeenEvent seen = waitForEvent(network, *guest, 10.0);
    CHECK((seen.event.kind == EventKind::Disconnected));
    CHECK((seen.event.connection == connection));
    CHECK((seen.event.reason == DisconnectReason::TimedOut));
    CHECK(takeEvents(*host).empty());
}

TEST_CASE("net::Transport: a port is of one end at a time")
{
    TestNetwork network(eachNetwork());
    const std::unique_ptr<Transport> first = network.createTransport();
    const std::unique_ptr<Transport> second = network.createTransport();
    REQUIRE(first->listen(Address::thisComputer(0)));
    {
        const ExpectedErrors expected;
        CHECK_FALSE(second->listen(addressOf(*first)));
    }
    CHECK_FALSE(second->listeningAddress().isValid());
    const Address address = addressOf(*first);
    first->stopListening();
    CHECK(second->listen(address));
}

TEST_CASE("net::Transport: the host tells its guests apart")
{
    TestNetwork network(eachNetwork());
    const std::unique_ptr<Transport> host = network.createTransport();
    REQUIRE(host->listen(Address::thisComputer(0)));
    std::array<std::unique_ptr<Transport>, 3> guests;
    std::array<ConnectionId, 3> atGuest;
    for (usize i = 0; i < guests.size(); ++i)
    {
        guests[i] = network.createTransport();
        atGuest[i] = guests[i]->connect(addressOf(*host));
    }
    std::vector<ConnectionId> atHost;
    while (atHost.size() < guests.size())
    {
        const SeenEvent seen = waitForEvent(network, *host);
        if (seen.event.kind == EventKind::Request)
        {
            CHECK(host->accept(seen.event.connection));
        }
        else
        {
            CHECK((seen.event.kind == EventKind::Connected));
            atHost.push_back(seen.event.connection);
        }
    }
    // Each says its number; the answer goes to who said it.
    for (usize i = 0; i < guests.size(); ++i)
    {
        REQUIRE((waitForEvent(network, *guests[i]).event.kind == EventKind::Connected));
        REQUIRE(
            guests[i]->send(atGuest[i], Delivery::Reliable, Lane::Urgent, numbered(static_cast<u32>(i), 4)));
        guests[i]->flush();
    }
    for (usize i = 0; i < guests.size(); ++i)
    {
        const SeenEvent seen = waitForEvent(network, *host);
        REQUIRE((seen.event.kind == EventKind::Message));
        REQUIRE(host->send(seen.event.connection, Delivery::Reliable, Lane::Urgent,
                           numbered(numberOf(seen) + 100, 4)));
        host->flush();
    }
    for (usize i = 0; i < guests.size(); ++i)
    {
        CHECK(numberOf(waitForEvent(network, *guests[i])) == i + 100);
    }

    // One leaves: the others stay.
    guests[1]->close(atGuest[1]);
    const SeenEvent left = waitForEvent(network, *host);
    CHECK((left.event.kind == EventKind::Disconnected));
    CHECK_FALSE(host->statistics(left.event.connection).has_value());
    CHECK(std::ranges::count_if(atHost,
                                [&host](ConnectionId id) { return host->statistics(id).has_value(); }) == 2);
}

TEST_CASE("net::Transport: with too much waiting to leave send refuses, and later accepts again")
{
    TestNetwork network(eachNetwork());
    const TestConnection ends = connectTwo(network);
    const std::vector<std::byte> message = numbered(0, usize{256} * 1024);
    u32 sent = 0;
    while (sent < 1000 && ends.host->send(ends.atHost, Delivery::Reliable, Lane::Bulk, message))
    {
        ++sent;
    }
    CHECK(sent > 4);
    CHECK(sent < 1000);
    CHECK((waitForEvent(network, *ends.guest).bytes == message));
    const f64 start = network.seconds();
    bool accepted = false;
    while (!accepted && network.seconds() - start < 20.0)
    {
        network.step();
        static_cast<void>(takeEvents(*ends.guest));
        accepted = ends.host->send(ends.atHost, Delivery::Reliable, Lane::Bulk, message);
    }
    CHECK(accepted);
}

#ifndef _WIN32
TEST_CASE("net::Transport: a program that sends anything does no harm")
{
    TestNetwork network(TestNetwork::Kind::Sockets);
    const TestConnection ends = connectTwo(network);
    // What a listener makes of it goes to the log.
    const ExpectedErrors expected;
    const int socket = ::socket(AF_INET, SOCK_DGRAM, 0);
    REQUIRE((socket >= 0));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(ends.host->listeningAddress().port());
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::mt19937 random(7);
    std::vector<unsigned char> packet;
    for (u32 i = 0; i < 4000; ++i)
    {
        packet.resize(random() % 1400);
        std::ranges::generate(packet, [&random] { return static_cast<unsigned char>(random()); });
        if (!packet.empty())
        {
            // The first byte says what a packet is: each of them gets its share.
            packet[0] = static_cast<unsigned char>(i);
        }
        ::sendto(socket, packet.data(), packet.size(), 0, reinterpret_cast<const sockaddr*>(&address),
                 sizeof(address));
        if (i % 64 == 0)
        {
            network.step();
        }
    }
    ::close(socket);
    CHECK(takeEvents(*ends.host).empty());
    REQUIRE(ends.guest->send(ends.atGuest, Delivery::Reliable, Lane::Urgent, bytesOf("still here")));
    ends.guest->flush();
    CHECK((textOf(waitForEvent(network, *ends.host)) == "still here"));
}
#endif

TEST_CASE("net::MemoryNetwork: what is sent is there at the next update, and not before")
{
    TestNetwork network(TestNetwork::Kind::Memory);
    const TestConnection ends = connectTwo(network);
    // Two ends that answer each other at once do not keep each other busy for ever in the same frame.
    REQUIRE(ends.guest->send(ends.atGuest, Delivery::Reliable, Lane::Urgent, bytesOf("a")));
    ends.host->update();
    REQUIRE(ends.guest->send(ends.atGuest, Delivery::Reliable, Lane::Urgent, bytesOf("b")));
    const TransportEvent* event = ends.host->next();
    REQUIRE((event != nullptr));
    CHECK((event->bytes[0] == std::byte{'a'}));
    CHECK((ends.host->next() == nullptr));
    ends.host->update();
    event = ends.host->next();
    REQUIRE((event != nullptr));
    CHECK((event->bytes[0] == std::byte{'b'}));
}

TEST_CASE("net::MemoryNetwork: a delay is that of its own time, and a seed makes the same network again")
{
    const auto run = [](u64 seed)
    {
        MemoryNetwork network(seed);
        const std::unique_ptr<Transport> host = network.createTransport();
        const std::unique_ptr<Transport> guest = network.createTransport();
        REQUIRE(host->listen(Address::thisComputer(0)));
        const ConnectionId atGuest = guest->connect(addressOf(*host));
        host->update();
        const ConnectionId atHost = host->next()->connection;
        REQUIRE(host->accept(atHost));
        CHECK((takeEvents(*guest).size() == 1));
        network.setConditions({.delayMilliseconds = 50.0f, .loss = 0.3f});
        std::vector<u32> arrived;
        for (u32 i = 0; i < 100; ++i)
        {
            REQUIRE(guest->send(atGuest, Delivery::Unreliable, Lane::Urgent, numbered(i, 4)));
        }
        network.advance(49'999'999);
        CHECK(takeEvents(*host).size() == 1); // that it is connected
        network.advance(1);
        for (const SeenEvent& seen : takeEvents(*host))
        {
            arrived.push_back(numberOf(seen));
        }
        return arrived;
    };
    const std::vector<u32> first = run(1);
    CHECK(first.size() > 50);
    CHECK(first.size() < 90);
    CHECK((run(1) == first));
    CHECK((run(2) != first));
}

TEST_CASE("net::MemoryNetwork: playing alone allocates nothing once it goes")
{
    TestNetwork network(TestNetwork::Kind::Memory);
    const TestConnection ends = connectTwo(network);
    const std::vector<std::byte> message = numbered(1, 600);
    const auto frame = [&]
    {
        u32 count = 0;
        for (int i = 0; i < 4; ++i)
        {
            count += ends.guest->send(ends.atGuest, Delivery::Unreliable, Lane::Urgent, message) ? 1u : 0u;
            count += ends.host->send(ends.atHost, Delivery::Reliable, Lane::Urgent, message) ? 1u : 0u;
        }
        for (Transport* const end : {ends.host.get(), ends.guest.get()})
        {
            end->flush();
            end->update();
            while (end->next() != nullptr)
            {
                ++count;
            }
        }
        network.step();
        return count;
    };
    for (int i = 0; i < 10; ++i)
    {
        static_cast<void>(frame());
    }
    kay::tests::AllocationCounter counter;
    u32 count = 0;
    for (int i = 0; i < 100; ++i)
    {
        count += frame();
    }
    counter.stop();
    INFO(counter.report());
    CHECK(counter.count() == 0);
    CHECK(count == 1600);
}

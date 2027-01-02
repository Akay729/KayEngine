// SPDX-License-Identifier: MIT
// On the real network of this computer, where it does not matter whether there is another: the questions
// reach its own programs all the same.
#include <chrono>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#ifdef __linux__
#    include <arpa/inet.h>
#    include <netinet/in.h>
#    include <sys/socket.h>
#    include <unistd.h>
#endif

#include "NetFixture.h"
#include "kay/core/Guid.h"
#include "kay/net/LocalGames.h"
#include "kay/net/Session.h"

using namespace kay;
using namespace kay::net;
using kay::tests::TestNetwork;

namespace
{

// Not that of a game that is being played, nor of another run of the tests.
u16 testPort()
{
    return static_cast<u16>(20000 + createGuid().low % 10000);
}

GameInfo infoOf(std::string name, u16 port)
{
    GameInfo info;
    info.session = createGuid();
    info.port = port;
    info.name = std::move(name);
    info.details = "the cellar";
    info.version = "Test 1.0";
    info.contentHash = 0x123456789abcdef0u;
    info.players = 2;
    info.maxPlayers = 4;
    return info;
}

// Goes on until `condition`, or for `seconds`.
template <typename Step, typename Condition>
bool runUntil(f64 seconds, Step&& step, Condition&& condition)
{
    const Stopwatch clock;
    while (!condition() && clock.elapsedSeconds() < seconds)
    {
        step();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return condition();
}

} // namespace

TEST_CASE("net::LocalGames: the games of this computer are found, and followed until they end")
{
    const u16 port = testPort();
    GameInfo first = infoOf("Anna's", 1001);
    const GameInfo second = infoOf("Bruno's\n", 1002);
    std::optional<LocalGameAnnouncer> anna = LocalGameAnnouncer::start(port);
    std::optional<LocalGameAnnouncer> bruno = LocalGameAnnouncer::start(port);
    std::optional<LocalGameSearch> search = LocalGameSearch::start(port);
    std::optional<LocalGameSearch> other = LocalGameSearch::start(port);
    REQUIRE(anna.has_value());
    REQUIRE(bruno.has_value());
    REQUIRE(search.has_value());
    REQUIRE(other.has_value());
    CHECK(search->games().empty());
    const auto step = [&]
    {
        anna->update(first);
        if (bruno)
        {
            bruno->update(second);
        }
        search->update();
        other->update();
    };
    REQUIRE(runUntil(10.0, step, [&] { return search->games().size() == 2 && other->games().size() == 2; }));
    for (const LocalGameSearch::Game& game : search->games())
    {
        const bool isFirst = game.info.session == first.session;
        GameInfo expected = isFirst ? first : second;
        expected.name = isFirst ? "Anna's" : "Bruno's"; // on one line
        CHECK((game.info == expected));
        CHECK(game.address.port() == expected.port);
        CHECK(game.address.isIpv4());
        CHECK(game.pingMilliseconds >= 0.0f);
        CHECK(game.pingMilliseconds < 1000.0f);
    }

    first.players = 3;
    const auto playersOfFirst = [&]
    {
        for (const LocalGameSearch::Game& game : search->games())
        {
            if (game.info.session == first.session)
            {
                return game.info.players;
            }
        }
        return 0u;
    };
    CHECK(runUntil(10.0, step, [&] { return playersOfFirst() == 3; }));

    bruno.reset();
    CHECK(runUntil(15.0, step, [&] { return search->games().size() == 1; }));
    CHECK((search->games()[0].info.session == first.session));
}

TEST_CASE("net::LocalGames: a game that has been found can be entered")
{
    const u16 port = testPort();
    TestNetwork network(TestNetwork::Kind::Sockets);
    SessionDesc desc;
    desc.version = "Test 1.0";
    desc.players = {"Anna"};
    Session host(network.createTransport(), desc);
    host.host();
    REQUIRE(host.open(Address::everyNetwork(0)));
    std::optional<LocalGameAnnouncer> announcer = LocalGameAnnouncer::start(port);
    REQUIRE(announcer.has_value());

    desc.players = {"Bruno"};
    Session guest(network.createTransport(), desc);
    std::optional<LocalGameSearch> search = LocalGameSearch::start(port);
    REQUIRE(search.has_value());
    const auto drain = [](Session& session)
    {
        session.update(0.002);
        while (session.next() != nullptr)
        {
        }
        session.flush();
    };
    const auto step = [&]
    {
        GameInfo info = infoOf(host.players()[0].name, host.address().port());
        info.session = host.id();
        announcer->update(info);
        search->update();
        drain(host);
        drain(guest);
    };
    REQUIRE(runUntil(10.0, step, [&] { return !search->games().empty(); }));
    REQUIRE(guest.join(search->games()[0].address));
    REQUIRE(runUntil(10.0, step, [&] { return guest.state() != Session::State::Joining; }));
    CHECK((guest.state() == Session::State::Joined));
    CHECK((guest.id() == search->games()[0].info.session));
    CHECK(guest.players().size() == 2);
}

TEST_CASE("net::LocalGames: a long name is cut between two letters, and the answer still fits")
{
    const u16 port = testPort();
    std::optional<LocalGameAnnouncer> announcer = LocalGameAnnouncer::start(port);
    std::optional<LocalGameSearch> search = LocalGameSearch::start(port);
    REQUIRE(announcer.has_value());
    REQUIRE(search.has_value());
    GameInfo info = infoOf(std::string(79, 'a') + "\xc3\xa8", 1003);
    info.details = std::string(300, 'b');
    info.version = std::string(300, 'c');
    const auto step = [&]
    {
        announcer->update(info);
        search->update();
    };
    REQUIRE(runUntil(10.0, step, [&] { return !search->games().empty(); }));
    CHECK((search->games()[0].info.name == std::string(79, 'a')));
    CHECK((search->games()[0].info.details == std::string(80, 'b')));
    CHECK((search->games()[0].info.version == std::string(80, 'c')));
}

#ifdef __linux__
TEST_CASE("net::LocalGames: only a question gets an answer, and never a longer one")
{
    const u16 port = testPort();
    std::optional<LocalGameAnnouncer> announcer = LocalGameAnnouncer::start(port);
    REQUIRE(announcer.has_value());
    const GameInfo info = infoOf(std::string(80, 'a'), 1004);
    const int socket = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK, 0);
    REQUIRE(socket >= 0);
    sockaddr_in name{};
    name.sin_family = AF_INET;
    name.sin_port = htons(port);
    name.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::mt19937 random(5);
    std::set<usize> answers;
    for (int i = 0; i < 2000; ++i)
    {
        std::vector<char> bytes(random() % 600);
        for (char& byte : bytes)
        {
            byte = static_cast<char>(random());
        }
        // The right words, half of the times.
        constexpr char kStart[] = {'K', 'A', 'Y', '?', 1, 0};
        for (usize at = 0; i % 2 == 0 && at < std::min(bytes.size(), sizeof(kStart)); ++at)
        {
            bytes[at] = kStart[at];
        }
        if (i % 100 == 0)
        {
            bytes.resize(400);
        }
        ::sendto(socket, bytes.data(), bytes.size(), 0, reinterpret_cast<const sockaddr*>(&name),
                 sizeof(name));
        announcer->update(info);
        char answer[2000];
        for (ssize_t size = 0; (size = ::recv(socket, answer, sizeof(answer), 0)) >= 0;)
        {
            answers.insert(static_cast<usize>(size));
        }
    }
    ::close(socket);
    REQUIRE(answers.size() == 1);
    CHECK(*answers.begin() <= 400);
}
#endif

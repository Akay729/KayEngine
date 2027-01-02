// SPDX-License-Identifier: MIT
// Two programs that talk to each other: this one hosts, and starts itself again
// as the guest.
#include <array>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include <doctest/doctest.h>

#include "NetFixture.h"
#include "kay/core/Environment.h"
#include "kay/platform/Process.h"

using namespace kay;
using namespace kay::net;
using kay::tests::SeenEvent;
using kay::tests::TestNetwork;
using kay::tests::waitForEvent;

#ifdef __linux__
namespace
{

constexpr const char* kAddressVariable = "KAY_TEST_HOST_ADDRESS";
constexpr const char* kNetworkVariable = "KAY_TEST_NETWORK";

// Far worse than that of a house, and on both programs.
constexpr NetworkConditions kBadNetwork{
    .delayMilliseconds = 40.0f, .jitterMilliseconds = 10.0f, .loss = 0.1f, .reordered = 0.1f};

// Messages the host sends one behind the other.
constexpr int kCounted = 60;

std::span<const std::byte> bytesOf(std::string_view text)
{
    return std::as_bytes(std::span(text));
}

std::string textOf(const SeenEvent& seen)
{
    return {reinterpret_cast<const char*>(seen.bytes.data()), seen.bytes.size()};
}

} // namespace

TEST_CASE("net: the guest of another program" * doctest::skip())
{
    const std::optional<std::string> written = environmentVariable(kAddressVariable);
    if (!written)
    {
        return; // run by hand, not by the test below
    }
    const std::optional<Address> address = Address::parse(*written);
    REQUIRE(address.has_value());
    TestNetwork network(TestNetwork::Kind::Sockets);
    if (environmentVariable(kNetworkVariable) == "bad")
    {
        network.setConditions(kBadNetwork);
    }
    const std::unique_ptr<Transport> guest = network.createTransport();
    const ConnectionId connection = guest->connect(*address);
    REQUIRE((waitForEvent(network, *guest).event.kind == TransportEvent::Kind::Connected));
    REQUIRE(guest->send(connection, Delivery::Reliable, Lane::Urgent, bytesOf("who is there?")));
    guest->flush();
    const SeenEvent answer = waitForEvent(network, *guest);
    for (int i = 0; i < kCounted; ++i)
    {
        CHECK((textOf(waitForEvent(network, *guest)) == std::to_string(i)));
    }
    REQUIRE(guest->send(connection, Delivery::Reliable, Lane::Urgent, bytesOf("hello, " + textOf(answer))));
    guest->flush();
    // The host ends it, when it has read the answer.
    const SeenEvent end = waitForEvent(network, *guest);
    CHECK((end.event.kind == TransportEvent::Kind::Disconnected));
    CHECK((end.text == "goodbye"));
}

TEST_CASE("net: two programs talk to each other")
{
    bool bad = false;
    SUBCASE("on the network of this computer") {}
    SUBCASE("on a bad one")
    {
        bad = true;
    }
    CAPTURE(bad);
    TestNetwork network(TestNetwork::Kind::Sockets);
    if (bad)
    {
        network.setConditions(kBadNetwork);
    }
    const std::unique_ptr<Transport> host = network.createTransport();
    REQUIRE(host->listen(Address::thisComputer(0)));

    std::error_code error;
    const std::filesystem::path program = std::filesystem::read_symlink("/proc/self/exe", error);
    REQUIRE_FALSE(error);
    // Through env, as in core/CrashHandlerTests.cpp.
    const std::array<std::string, 6> arguments{
        "/usr/bin/env",
        std::format("{}={}", kAddressVariable, host->listeningAddress().text()),
        std::format("{}={}", kNetworkVariable, bad ? "bad" : "good"),
        program.string(),
        "--no-skip",
        "--test-case=net: the guest of another program"};
    std::optional<platform::Process> guest = platform::Process::start(arguments);
    REQUIRE(guest.has_value());

    const SeenEvent request = waitForEvent(network, *host);
    REQUIRE((request.event.kind == TransportEvent::Kind::Request));
    const ConnectionId connection = request.event.connection;
    REQUIRE(host->accept(connection));
    REQUIRE((waitForEvent(network, *host).event.kind == TransportEvent::Kind::Connected));
    CHECK((textOf(waitForEvent(network, *host)) == "who is there?"));
    REQUIRE(host->send(connection, Delivery::Reliable, Lane::Urgent, bytesOf("the host")));
    for (int i = 0; i < kCounted; ++i)
    {
        REQUIRE(host->send(connection, Delivery::Reliable, Lane::Urgent, bytesOf(std::to_string(i))));
    }
    host->flush();
    CHECK((textOf(waitForEvent(network, *host)) == "hello, the host"));
    host->close(connection, 0, "goodbye");

    guest->wait();
    INFO(guest->output());
    CHECK(guest->exitCode() == 0);
}
#endif

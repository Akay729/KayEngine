// SPDX-License-Identifier: MIT
// The same tests on the two transports: a network that runs them in memory, with its own time, and the real
// one, between two sockets of this computer.
#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/net/Address.h"
#include "kay/net/MemoryNetwork.h"
#include "kay/net/NetworkLibrary.h"
#include "kay/net/Transport.h"

namespace kay::tests
{

// A TransportEvent that stays.
struct SeenEvent
{
    net::TransportEvent event = {};
    std::vector<std::byte> bytes = {};
    std::string text = {};
};

class TestNetwork
{
public:
    enum class Kind
    {
        Memory,
        Sockets,
    };

    explicit TestNetwork(Kind kind)
    {
        if (kind == Kind::Memory)
        {
            m_memory = std::make_unique<net::MemoryNetwork>();
        }
        else
        {
            m_sockets = net::NetworkLibrary::create();
            REQUIRE((m_sockets != nullptr));
        }
    }

    [[nodiscard]] bool isMemory() const { return m_memory != nullptr; }
    [[nodiscard]] net::MemoryNetwork& memory() { return *m_memory; }

    [[nodiscard]] std::unique_ptr<net::Transport> createTransport(f32 timeoutSeconds = 10.0f)
    {
        const net::TransportDesc desc{.timeoutSeconds = timeoutSeconds};
        return isMemory() ? m_memory->createTransport(desc) : m_sockets->createTransport(desc);
    }

    void setConditions(const net::NetworkConditions& conditions)
    {
        if (isMemory())
        {
            m_memory->setConditions(conditions);
        }
        else
        {
            m_sockets->setConditions(conditions);
        }
    }

    // Lets a little time pass: of the network in memory, or of the clock.
    void step()
    {
        if (isMemory())
        {
            m_memory->advance(5'000'000);
            m_steps += 1;
        }
        else
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    // Since the network was made.
    [[nodiscard]] f64 seconds() const
    {
        return isMemory() ? static_cast<f64>(m_steps) * 0.005 : m_stopwatch.elapsedSeconds();
    }

private:
    std::unique_ptr<net::MemoryNetwork> m_memory;
    std::unique_ptr<net::NetworkLibrary> m_sockets;
    u64 m_steps = 0;
    Stopwatch m_stopwatch;
};

// Every event there is now.
[[nodiscard]] inline std::vector<SeenEvent> takeEvents(net::Transport& transport)
{
    std::vector<SeenEvent> seen;
    transport.update();
    while (const net::TransportEvent* const event = transport.next())
    {
        seen.push_back({.event = *event,
                        .bytes = {event->bytes.begin(), event->bytes.end()},
                        .text = std::string(event->text)});
    }
    return seen;
}

// The next event of `transport`, which must come within `timeoutSeconds`.
[[nodiscard]] inline SeenEvent waitForEvent(TestNetwork& network, net::Transport& transport,
                                            f64 timeoutSeconds = 20.0)
{
    const f64 start = network.seconds();
    while (network.seconds() - start < timeoutSeconds)
    {
        transport.update();
        if (const net::TransportEvent* const event = transport.next())
        {
            return {.event = *event,
                    .bytes = {event->bytes.begin(), event->bytes.end()},
                    .text = std::string(event->text)};
        }
        network.step();
    }
    FAIL("No event has come");
    return {};
}

// Two ends, and the connection that joins them, open.
struct TestConnection
{
    std::unique_ptr<net::Transport> host;
    std::unique_ptr<net::Transport> guest;
    net::ConnectionId atHost;
    net::ConnectionId atGuest;
};

[[nodiscard]] inline net::Address addressOf(const net::Transport& host)
{
    return net::Address::thisComputer(host.listeningAddress().port());
}

[[nodiscard]] inline TestConnection connectTwo(TestNetwork& network, f32 timeoutSeconds = 10.0f)
{
    using Kind = net::TransportEvent::Kind;
    TestConnection ends;
    ends.host = network.createTransport(timeoutSeconds);
    ends.guest = network.createTransport(timeoutSeconds);
    REQUIRE(ends.host->listen(net::Address::thisComputer(0)));
    ends.atGuest = ends.guest->connect(addressOf(*ends.host));
    REQUIRE(ends.atGuest.isValid());
    const SeenEvent request = waitForEvent(network, *ends.host);
    REQUIRE((request.event.kind == Kind::Request));
    ends.atHost = request.event.connection;
    REQUIRE(ends.host->accept(ends.atHost));
    REQUIRE((waitForEvent(network, *ends.host).event.kind == Kind::Connected));
    REQUIRE((waitForEvent(network, *ends.guest).event.kind == Kind::Connected));
    return ends;
}

} // namespace kay::tests

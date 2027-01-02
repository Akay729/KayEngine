// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "kay/core/Types.h"
#include "kay/net/Address.h"

namespace kay::net
{

// A socket of the system for short messages on the local network, of version 4 only, apart from the
// transport. It never waits. On Windows it wants a NetworkLibrary, which starts the sockets of the system.
class UdpSocket
{
public:
    // At every address of this computer, on `port`, or on one the system chooses for 0. With `shared`, other
    // programs can use the same port: each receives what is sent to everybody.
    [[nodiscard]] static std::optional<UdpSocket> open(u16 port, bool shared);
    ~UdpSocket();
    UdpSocket(UdpSocket&& other) noexcept;
    UdpSocket& operator=(UdpSocket&& other) noexcept;

    // false when the system refuses it: there may be no network there.
    bool send(const Address& to, std::span<const std::byte> bytes) const;

    struct Received
    {
        Address from;
        usize size = 0;
    };
    // The next message, written to `bytes`, and cut when it does not fit; nullopt when there are no more.
    [[nodiscard]] std::optional<Received> receive(std::span<std::byte> bytes) const;

private:
#ifdef _WIN32
    using Native = u64;
#else
    using Native = int;
#endif
    static constexpr Native kNone = static_cast<Native>(-1);

    explicit UdpSocket(Native socket) : m_socket(socket) {}
    void close();

    Native m_socket = kNone;
};

// Where a message reaches every computer of each network this one is on, and the programs of this computer.
[[nodiscard]] std::vector<Address> broadcastAddresses(u16 port);

} // namespace kay::net

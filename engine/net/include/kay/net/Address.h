// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "kay/core/Types.h"

namespace kay::net
{

// Where the engine's programs listen, unless the game chooses another port.
inline constexpr u16 kDefaultPort = 27182;

// Where a program can be reached on the network: an IP address, of version 4 or 6, and a port.
//
//     const std::optional<Address> host = Address::parse("192.168.1.7"); // at kDefaultPort
//     transport.connect(*host);
class Address
{
public:
    // No address: what isValid says no to.
    Address() = default;

    [[nodiscard]] static Address ipv4(u8 first, u8 second, u8 third, u8 fourth, u16 port);
    // The 16 bytes as they travel, the first one first.
    [[nodiscard]] static Address ipv6(const std::array<u8, 16>& bytes, u16 port);
    // This computer, as its own programs reach it: 127.0.0.1.
    [[nodiscard]] static Address thisComputer(u16 port) { return ipv4(127, 0, 0, 1, port); }
    // Every network of this computer, to listen on. Port 0 asks the system for one that is free.
    [[nodiscard]] static Address everyNetwork(u16 port) { return ipv6({}, port); }

    // What a player writes: "192.168.1.7", "192.168.1.7:5000", "fe80::1", "[fe80::1]:5000", with spaces
    // around or not. nullopt when it is none of these: the name of a computer is not one.
    [[nodiscard]] static std::optional<Address> parse(std::string_view text, u16 defaultPort = kDefaultPort);
    // As parse reads it, always with the port: "192.168.1.7:27182", "[fe80::1]:27182"; "none" without one.
    [[nodiscard]] std::string text() const;

    [[nodiscard]] bool isValid() const { return m_valid; }
    [[nodiscard]] bool isIpv4() const;
    [[nodiscard]] u16 port() const { return m_port; }
    // An address of version 4 is the one of version 6 that stands for it, ::ffff:192.168.1.7.
    [[nodiscard]] const std::array<u8, 16>& bytes() const { return m_bytes; }

    friend bool operator==(const Address&, const Address&) = default;

private:
    std::array<u8, 16> m_bytes{};
    u16 m_port = 0;
    bool m_valid = false;
};

} // namespace kay::net

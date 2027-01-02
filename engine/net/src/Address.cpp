// SPDX-License-Identifier: MIT
#include "kay/net/Address.h"

#include <algorithm>
#include <charconv>
#include <format>

#include "Sockets.h"

namespace kay::net
{
namespace
{

constexpr std::array<u8, 12> kIpv4Prefix = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};

std::string_view withoutSpaces(std::string_view text)
{
    constexpr std::string_view kSpaces = " \t\r\n";
    const usize begin = text.find_first_not_of(kSpaces);
    if (begin == std::string_view::npos)
    {
        return {};
    }
    return text.substr(begin, text.find_last_not_of(kSpaces) - begin + 1);
}

std::optional<u16> parsePort(std::string_view text)
{
    u16 port = 0;
    const char* const end = text.data() + text.size();
    const auto [last, error] = std::from_chars(text.data(), end, port);
    if (error != std::errc{} || last != end || port == 0)
    {
        return std::nullopt;
    }
    return port;
}

// inet_pton wants the zero at the end.
std::optional<std::array<char, INET6_ADDRSTRLEN>> terminated(std::string_view text)
{
    std::array<char, INET6_ADDRSTRLEN> copy{};
    if (text.empty() || text.size() >= copy.size())
    {
        return std::nullopt;
    }
    std::ranges::copy(text, copy.begin());
    return copy;
}

} // namespace

Address Address::ipv4(u8 first, u8 second, u8 third, u8 fourth, u16 port)
{
    std::array<u8, 16> bytes{};
    std::ranges::copy(kIpv4Prefix, bytes.begin());
    bytes[12] = first;
    bytes[13] = second;
    bytes[14] = third;
    bytes[15] = fourth;
    return ipv6(bytes, port);
}

Address Address::ipv6(const std::array<u8, 16>& bytes, u16 port)
{
    Address address;
    address.m_bytes = bytes;
    address.m_port = port;
    address.m_valid = true;
    return address;
}

std::optional<Address> Address::parse(std::string_view text, u16 defaultPort)
{
    std::string_view host = withoutSpaces(text);
    u16 port = defaultPort;
    std::string_view portText;
    bool hasPort = false;
    if (host.starts_with('['))
    {
        const usize end = host.find(']');
        if (end == std::string_view::npos)
        {
            return std::nullopt;
        }
        portText = host.substr(end + 1);
        host = host.substr(1, end - 1);
        hasPort = !portText.empty();
        if (hasPort && !portText.starts_with(':'))
        {
            return std::nullopt;
        }
        portText = hasPort ? portText.substr(1) : portText;
    }
    // One ':' is that of a port; with more of them it is an address of version 6.
    else if (const usize colon = host.find(':'); colon != std::string_view::npos && colon == host.rfind(':'))
    {
        portText = host.substr(colon + 1);
        host = host.substr(0, colon);
        hasPort = true;
    }
    if (hasPort)
    {
        const std::optional<u16> parsed = parsePort(portText);
        if (!parsed)
        {
            return std::nullopt;
        }
        port = *parsed;
    }

    const std::optional<std::array<char, INET6_ADDRSTRLEN>> name = terminated(host);
    if (!name)
    {
        return std::nullopt;
    }
    std::array<u8, 4> four{};
    if (inet_pton(AF_INET, name->data(), four.data()) == 1)
    {
        return ipv4(four[0], four[1], four[2], four[3], port);
    }
    std::array<u8, 16> sixteen{};
    if (inet_pton(AF_INET6, name->data(), sixteen.data()) == 1)
    {
        return ipv6(sixteen, port);
    }
    return std::nullopt;
}

bool Address::isIpv4() const
{
    return m_valid && std::equal(kIpv4Prefix.begin(), kIpv4Prefix.end(), m_bytes.begin());
}

std::string Address::text() const
{
    if (!m_valid)
    {
        return "none";
    }
    if (isIpv4())
    {
        return std::format("{}.{}.{}.{}:{}", m_bytes[12], m_bytes[13], m_bytes[14], m_bytes[15], m_port);
    }
    std::array<char, INET6_ADDRSTRLEN> name{};
    inet_ntop(AF_INET6, m_bytes.data(), name.data(), static_cast<socklen_t>(name.size()));
    return std::format("[{}]:{}", name.data(), m_port);
}

} // namespace kay::net

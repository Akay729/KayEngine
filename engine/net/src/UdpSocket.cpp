// SPDX-License-Identifier: MIT
#include "UdpSocket.h"

#include <array>
#include <cerrno>
#include <cstring>
#include <utility>

#include "Sockets.h"
#include "kay/core/Assert.h"

#ifndef _WIN32
#    include <fcntl.h>
#    include <ifaddrs.h>
#    include <net/if.h>
#endif

namespace kay::net
{

namespace
{

Address fromSystem(const sockaddr_in& name)
{
    std::array<u8, 4> bytes{};
    std::memcpy(bytes.data(), &name.sin_addr, bytes.size());
    return Address::ipv4(bytes[0], bytes[1], bytes[2], bytes[3], ntohs(name.sin_port));
}

} // namespace

std::optional<UdpSocket> UdpSocket::open(u16 port, bool shared)
{
    UdpSocket opened(static_cast<Native>(::socket(AF_INET, SOCK_DGRAM, 0)));
    if (opened.m_socket == kNone)
    {
        return std::nullopt;
    }
    const int yes = 1;
    const auto set = [&opened, &yes](int option)
    {
        return ::setsockopt(opened.m_socket, SOL_SOCKET, option, reinterpret_cast<const char*>(&yes),
                            sizeof(yes)) == 0;
    };
#ifdef _WIN32
    unsigned long nonBlocking = 1;
    const bool never = ::ioctlsocket(opened.m_socket, FIONBIO, &nonBlocking) == 0;
#else
    const bool never = ::fcntl(opened.m_socket, F_SETFL, O_NONBLOCK) == 0 &&
                       ::fcntl(opened.m_socket, F_SETFD, FD_CLOEXEC) == 0;
#endif
    sockaddr_in name{};
    name.sin_family = AF_INET;
    name.sin_port = htons(port);
    name.sin_addr.s_addr = htonl(INADDR_ANY);
    if (!never || !set(SO_BROADCAST) || (shared && !set(SO_REUSEADDR)) ||
        ::bind(opened.m_socket, reinterpret_cast<const sockaddr*>(&name), sizeof(name)) != 0)
    {
        return std::nullopt;
    }
    return opened;
}

UdpSocket::~UdpSocket()
{
    close();
}

UdpSocket::UdpSocket(UdpSocket&& other) noexcept : m_socket(std::exchange(other.m_socket, kNone)) {}

UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept
{
    if (this != &other)
    {
        close();
        m_socket = std::exchange(other.m_socket, kNone);
    }
    return *this;
}

void UdpSocket::close()
{
    if (m_socket != kNone)
    {
#ifdef _WIN32
        ::closesocket(m_socket);
#else
        ::close(m_socket);
#endif
        m_socket = kNone;
    }
}

bool UdpSocket::send(const Address& to, std::span<const std::byte> bytes) const
{
    KAY_ASSERT_MSG(to.isValid() && to.isIpv4(), "An address of version 4, not {}", to.text());
    sockaddr_in name{};
    name.sin_family = AF_INET;
    name.sin_port = htons(to.port());
    std::memcpy(&name.sin_addr, &to.bytes()[12], sizeof(name.sin_addr));
#ifdef _WIN32
    const auto size = static_cast<int>(bytes.size());
#else
    const usize size = bytes.size();
#endif
    return ::sendto(m_socket, reinterpret_cast<const char*>(bytes.data()), size, 0,
                    reinterpret_cast<const sockaddr*>(&name),
                    sizeof(name)) == static_cast<std::ptrdiff_t>(bytes.size());
}

std::optional<UdpSocket::Received> UdpSocket::receive(std::span<std::byte> bytes) const
{
    sockaddr_in name{};
    socklen_t nameSize = sizeof(name);
#ifdef _WIN32
    const auto size = static_cast<int>(bytes.size());
#else
    const usize size = bytes.size();
#endif
    // One that never arrived can come back as an error of the next read, once for each: they are not
    // messages.
    for (int i = 0; i < 16; ++i)
    {
        const auto read = ::recvfrom(m_socket, reinterpret_cast<char*>(bytes.data()), size, 0,
                                     reinterpret_cast<sockaddr*>(&name), &nameSize);
        if (read >= 0)
        {
            return Received{.from = fromSystem(name), .size = static_cast<usize>(read)};
        }
#ifdef _WIN32
        if (::WSAGetLastError() == WSAEWOULDBLOCK)
#else
        if (errno == EWOULDBLOCK)
#endif
        {
            break;
        }
    }
    return std::nullopt;
}

std::vector<Address> broadcastAddresses(u16 port)
{
    // The programs of this computer, whatever network it is on, or on none.
    std::vector<Address> addresses{Address::ipv4(127, 255, 255, 255, port)};
#ifdef _WIN32
    // Of the network that the system prefers: the others want GetAdaptersAddresses (M18).
    addresses.push_back(Address::ipv4(255, 255, 255, 255, port));
#else
    ifaddrs* first = nullptr;
    if (::getifaddrs(&first) != 0)
    {
        return addresses;
    }
    for (const ifaddrs* network = first; network != nullptr; network = network->ifa_next)
    {
        constexpr u32 kWanted = IFF_UP | IFF_BROADCAST;
        if (network->ifa_addr == nullptr || network->ifa_addr->sa_family != AF_INET ||
            (network->ifa_flags & kWanted) != kWanted || network->ifa_broadaddr == nullptr)
        {
            continue;
        }
        sockaddr_in name{};
        std::memcpy(&name, network->ifa_broadaddr, sizeof(name));
        name.sin_port = htons(port);
        addresses.push_back(fromSystem(name));
    }
    ::freeifaddrs(first);
#endif
    return addresses;
}

} // namespace kay::net

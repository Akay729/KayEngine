// SPDX-License-Identifier: MIT
#include "kay/net/NetworkLibrary.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "Sockets.h"
#include "Steam.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::net
{
namespace
{

// More than this waiting to leave on a connection, and send refuses.
constexpr int32 kMaxWaitingBytes = 4 * 1024 * 1024;

// Comes first in the words said at the end of a connection: where there are none the library puts its own, in
// English and of no use to a player.
constexpr char kOurText = ':';

// The library calls it from its own thread too. What ends a connection reaches the game as an event, with its
// reason: the log of the library is for what no event tells.
void writeToLog(ESteamNetworkingSocketsDebugOutputType type, const char* message)
{
    if (type <= k_ESteamNetworkingSocketsDebugOutputType_Error)
    {
        logError("GameNetworkingSockets: {}", message);
    }
    else if (type == k_ESteamNetworkingSocketsDebugOutputType_Warning)
    {
        logWarn("GameNetworkingSockets: {}", message);
    }
    else
    {
        logDebug("GameNetworkingSockets: {}", message);
    }
}

SteamNetworkingIPAddr toLibrary(const Address& address)
{
    SteamNetworkingIPAddr result;
    result.Clear();
    result.SetIPv6(address.bytes().data(), address.port());
    return result;
}

// The port where a socket of the system could be opened at `address` now: its own, or a free one that the
// system chooses for a port of 0. nullopt when there is none. To ask before the library does, which wants to
// be told a port, and makes a lot of noise when another program has it.
std::optional<u16> probePort(const Address& address)
{
    sockaddr_in four{};
    four.sin_family = AF_INET;
    four.sin_port = htons(address.port());
    std::memcpy(&four.sin_addr, &address.bytes()[12], sizeof(four.sin_addr));
    sockaddr_in6 six{};
    six.sin6_family = AF_INET6;
    six.sin6_port = htons(address.port());
    std::memcpy(&six.sin6_addr, address.bytes().data(), sizeof(six.sin6_addr));
    const bool isFour = address.isIpv4();
    const auto socket = ::socket(isFour ? AF_INET : AF_INET6, SOCK_DGRAM, 0);
    if (!isFour)
    {
        // For the addresses of version 4 too, as the library does.
        const int onlySix = 0;
        ::setsockopt(socket, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&onlySix),
                     sizeof(onlySix));
    }
    sockaddr* const name = isFour ? reinterpret_cast<sockaddr*>(&four) : reinterpret_cast<sockaddr*>(&six);
    socklen_t size = isFour ? sizeof(four) : sizeof(six);
    const bool free = ::bind(socket, name, size) == 0 && ::getsockname(socket, name, &size) == 0;
#ifdef _WIN32
    ::closesocket(socket);
#else
    ::close(socket);
#endif
    return free ? std::optional(ntohs(isFour ? four.sin_port : six.sin6_port)) : std::nullopt;
}

// How long listen waits for its port: the library lets go of the one of a listener that has just stopped a
// moment later, on its thread.
constexpr auto kPortTry = std::chrono::milliseconds(5);
constexpr int kPortTries = 20;

Address fromLibrary(const SteamNetworkingIPAddr& address)
{
    std::array<u8, 16> bytes{};
    std::memcpy(bytes.data(), address.m_ipv6, bytes.size());
    return Address::ipv6(bytes, address.m_port);
}

} // namespace

struct NetworkLibrary::Impl
{
    std::vector<SocketTransport*> transports;

    // What the library calls, from RunCallbacks, when a connection of any transport changes its state.
    static void statusChanged(SteamNetConnectionStatusChangedCallback_t* change);
};

class NetworkLibrary::SocketTransport final : public Transport
{
public:
    SocketTransport(Impl& library, const TransportDesc& desc)
        : m_library(&library), m_sockets(SteamNetworkingSockets()), m_group(m_sockets->CreatePollGroup())
    {
        const auto timeout = static_cast<int32>(desc.timeoutSeconds * 1000.0f);
        m_options[0].SetInt32(k_ESteamNetworkingConfig_TimeoutInitial, timeout);
        m_options[1].SetInt32(k_ESteamNetworkingConfig_TimeoutConnected, timeout);
        m_options[2].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,
                            reinterpret_cast<void*>(&Impl::statusChanged));
        // Of every connection of the library, so that one of a transport that is gone finds nobody and not
        // something else.
        m_options[3].SetInt64(k_ESteamNetworkingConfig_ConnectionUserData,
                              static_cast<int64>(reinterpret_cast<intptr_t>(&library)));
        m_options[4].SetInt32(k_ESteamNetworkingConfig_SendBufferSize, kMaxWaitingBytes);
        m_library->transports.push_back(this);
    }

    ~SocketTransport() override
    {
        releaseMessage();
        for (const Event& event : m_events)
        {
            if (event.message != nullptr)
            {
                event.message->Release();
            }
        }
        m_connections.forEach([this](ConnectionId, const Link& link)
                              { m_sockets->CloseConnection(link.handle, 0, nullptr, true); });
        stopListening();
        m_sockets->DestroyPollGroup(m_group);
        std::erase(m_library->transports, this);
    }

    bool listen(const Address& address) override
    {
        KAY_ASSERT_MSG(address.isValid(), "listen wants an address");
        stopListening();
        for (int i = 0; i < kPortTries; ++i)
        {
            if (const std::optional<u16> port = probePort(address))
            {
                const Address chosen = Address::ipv6(address.bytes(), *port);
                m_listener = m_sockets->CreateListenSocketIP(
                    toLibrary(chosen), static_cast<int>(m_options.size()), m_options.data());
                if (m_listener != k_HSteamListenSocket_Invalid)
                {
                    m_listening = chosen;
                    return true;
                }
            }
            std::this_thread::sleep_for(kPortTry);
        }
        logError("Cannot listen at {}: another program may be using the port", address.text());
        return false;
    }

    void stopListening() override
    {
        if (m_listener == k_HSteamListenSocket_Invalid)
        {
            return;
        }
        m_sockets->CloseListenSocket(m_listener);
        m_listener = k_HSteamListenSocket_Invalid;
        m_listening = {};
    }
    Address listeningAddress() const override { return m_listening; }

    ConnectionId connect(const Address& address) override
    {
        KAY_ASSERT_MSG(address.isValid(), "connect wants an address");
        const HSteamNetConnection handle = m_sockets->ConnectByIPAddress(
            toLibrary(address), static_cast<int>(m_options.size()), m_options.data());
        if (handle == k_HSteamNetConnection_Invalid)
        {
            logError("Cannot connect to {}", address.text());
            return {};
        }
        return add(handle);
    }

    bool accept(ConnectionId connection) override
    {
        const Link* const link = m_connections.get(connection);
        return link != nullptr && m_sockets->AcceptConnection(link->handle) == k_EResultOK;
    }

    void close(ConnectionId connection, u16 code, std::string_view text) override
    {
        const Link* const link = m_connections.get(connection);
        if (link == nullptr)
        {
            return;
        }
        const int reason =
            k_ESteamNetConnectionEnd_App_Min +
            std::min<int>(code, k_ESteamNetConnectionEnd_App_Max - k_ESteamNetConnectionEnd_App_Min);
        const std::string terminated = kOurText + std::string(text.substr(0, 100));
        m_sockets->CloseConnection(link->handle, reason, terminated.c_str(), true);
        m_connections.remove(connection);
    }

    bool send(ConnectionId connection, Delivery delivery, Lane lane,
              std::span<const std::byte> bytes) override
    {
        KAY_ASSERT_MSG(!bytes.empty() && bytes.size() <= kMaxMessageBytes, "A message of {} bytes",
                       bytes.size());
        const Link* const link = m_connections.get(connection);
        if (link == nullptr || !link->open)
        {
            return false;
        }
        SteamNetworkingMessage_t* message =
            SteamNetworkingUtils()->AllocateMessage(static_cast<int>(bytes.size()));
        std::memcpy(message->m_pData, bytes.data(), bytes.size());
        message->m_conn = link->handle;
        message->m_nFlags = delivery == Delivery::Reliable ? k_nSteamNetworkingSend_Reliable
                                                           : k_nSteamNetworkingSend_Unreliable;
        message->m_idxLane = static_cast<uint16>(lane);
        int64 result = 0;
        m_sockets->SendMessages(1, &message, &result, true);
        return result > 0;
    }

    void flush() override
    {
        m_connections.forEach([this](ConnectionId, const Link& link)
                              { m_sockets->FlushMessagesOnConnection(link.handle); });
    }

    void update() override
    {
        // For all the transports of the library: each keeps its own events.
        m_sockets->RunCallbacks();
        receive([this](SteamNetworkingMessage_t** messages, int count)
                { return m_sockets->ReceiveMessagesOnPollGroup(m_group, messages, count); });
    }

    const TransportEvent* next() override
    {
        releaseMessage();
        while (m_nextEvent < m_events.size())
        {
            Event& event = m_events[m_nextEvent++];
            m_message = std::exchange(event.message, nullptr);
            // Closed by this end after the event came.
            if (!m_connections.contains(event.shown.connection))
            {
                releaseMessage();
                continue;
            }
            m_shown = event.shown;
            if (m_shown.kind == TransportEvent::Kind::Disconnected)
            {
                m_connections.remove(m_shown.connection);
                m_text = std::move(event.text);
                m_shown.text = m_text;
            }
            return &m_shown;
        }
        m_events.clear();
        m_nextEvent = 0;
        return nullptr;
    }

    std::optional<ConnectionStatistics> statistics(ConnectionId connection) const override
    {
        const Link* const link = m_connections.get(connection);
        SteamNetConnectionRealTimeStatus_t status;
        if (link == nullptr ||
            m_sockets->GetConnectionRealTimeStatus(link->handle, &status, 0, nullptr) != k_EResultOK)
        {
            return std::nullopt;
        }
        // Both are negative until something has been measured.
        const f32 delivered =
            std::min(status.m_flConnectionQualityLocal < 0.0f ? 1.0f : status.m_flConnectionQualityLocal,
                     status.m_flConnectionQualityRemote < 0.0f ? 1.0f : status.m_flConnectionQualityRemote);
        return ConnectionStatistics{
            .pingMilliseconds = static_cast<f32>(std::max(status.m_nPing, 0)),
            .loss = 1.0f - delivered,
            .sentBytesPerSecond = status.m_flOutBytesPerSec,
            .receivedBytesPerSecond = status.m_flInBytesPerSec,
            .waitingBytes = static_cast<u32>(status.m_cbPendingReliable + status.m_cbPendingUnreliable)};
    }

    // From Impl::statusChanged. False when the connection is of another transport.
    bool changed(const SteamNetConnectionStatusChangedCallback_t& change)
    {
        ConnectionId id = find(change.m_hConn);
        const SteamNetConnectionInfo_t& info = change.m_info;
        if (!id && m_listener != k_HSteamListenSocket_Invalid && info.m_hListenSocket == m_listener &&
            info.m_eState == k_ESteamNetworkingConnectionState_Connecting)
        {
            id = add(change.m_hConn);
            m_events.push_back({.shown = {.kind = TransportEvent::Kind::Request,
                                          .connection = id,
                                          .address = fromLibrary(info.m_addrRemote)}});
            return true;
        }
        if (!id)
        {
            return false;
        }
        switch (info.m_eState)
        {
            case k_ESteamNetworkingConnectionState_Connected:
                open(id);
                break;
            case k_ESteamNetworkingConnectionState_ClosedByPeer:
            case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
                end(id, info);
                break;
            default:
                break;
        }
        return true;
    }

private:
    struct Link
    {
        HSteamNetConnection handle = k_HSteamNetConnection_Invalid;
        bool open = false;
    };
    struct Event
    {
        TransportEvent shown = {};
        SteamNetworkingMessage_t* message = nullptr; // whose bytes `shown` has
        std::string text = {};                       // of a Disconnected
    };

    ConnectionId add(HSteamNetConnection handle)
    {
        constexpr std::array<int, kLaneCount> kPriorities = {0, 1}; // the lower goes first
        m_sockets->SetConnectionPollGroup(handle, m_group);
        m_sockets->ConfigureConnectionLanes(handle, static_cast<int>(kLaneCount), kPriorities.data(),
                                            nullptr);
        return m_connections.emplace(Link{.handle = handle});
    }

    [[nodiscard]] ConnectionId find(HSteamNetConnection handle) const
    {
        ConnectionId found;
        m_connections.forEach(
            [&found, handle](ConnectionId id, const Link& link)
            {
                if (link.handle == handle)
                {
                    found = id;
                }
            });
        return found;
    }

    void open(ConnectionId id)
    {
        Link& link = *m_connections.get(id);
        if (!link.open)
        {
            link.open = true;
            m_events.push_back({.shown = {.kind = TransportEvent::Kind::Connected, .connection = id}});
        }
    }

    void end(ConnectionId id, const SteamNetConnectionInfo_t& info)
    {
        Link& link = *m_connections.get(id);
        // What came before the end is read before it.
        receive([this, &link](SteamNetworkingMessage_t** messages, int count)
                { return m_sockets->ReceiveMessagesOnConnection(link.handle, messages, count); });
        link.open = false;
        Event event{.shown = {.kind = TransportEvent::Kind::Disconnected, .connection = id}};
        const int reason = info.m_eEndReason;
        if (info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer &&
            reason >= k_ESteamNetConnectionEnd_App_Min && reason <= k_ESteamNetConnectionEnd_App_Max)
        {
            event.shown.code = static_cast<u16>(reason - k_ESteamNetConnectionEnd_App_Min);
            const std::string_view sent = info.m_szEndDebug;
            event.text = sent.starts_with(kOurText) ? sent.substr(1) : std::string_view();
        }
        else if (reason == k_ESteamNetConnectionEnd_Misc_Timeout ||
                 reason == k_ESteamNetConnectionEnd_Remote_Timeout)
        {
            event.shown.reason = DisconnectReason::TimedOut;
        }
        else if (info.m_eState != k_ESteamNetworkingConnectionState_ClosedByPeer)
        {
            event.shown.reason = DisconnectReason::Failed;
            logWarn("A connection has failed: {} ({})", info.m_szEndDebug, reason);
        }
        m_events.push_back(std::move(event));
        // The library frees it only now.
        m_sockets->CloseConnection(link.handle, 0, nullptr, false);
        link.handle = k_HSteamNetConnection_Invalid;
    }

    template <typename Fn>
    void receive(Fn&& take)
    {
        std::array<SteamNetworkingMessage_t*, 64> messages{};
        for (int count = take(messages.data(), static_cast<int>(messages.size())); count > 0;
             count = take(messages.data(), static_cast<int>(messages.size())))
        {
            for (SteamNetworkingMessage_t* const message :
                 std::span(messages).first(static_cast<usize>(count)))
            {
                const ConnectionId id = find(message->m_conn);
                // Empty messages and other lanes are not the engine's: the other end is another program.
                if (!id || message->m_cbSize <= 0 || message->m_idxLane >= kLaneCount)
                {
                    message->Release();
                    continue;
                }
                // The first one can come before the library has said that the connection is open.
                open(id);
                TransportEvent shown{.kind = TransportEvent::Kind::Message, .connection = id};
                shown.bytes = {static_cast<const std::byte*>(message->m_pData),
                               static_cast<usize>(message->m_cbSize)};
                shown.delivery = (message->m_nFlags & k_nSteamNetworkingSend_Reliable) != 0
                                     ? Delivery::Reliable
                                     : Delivery::Unreliable;
                shown.lane = static_cast<Lane>(message->m_idxLane);
                m_events.push_back({.shown = shown, .message = message});
            }
        }
    }

    void releaseMessage()
    {
        if (SteamNetworkingMessage_t* const message = std::exchange(m_message, nullptr); message != nullptr)
        {
            message->Release();
        }
    }

    Impl* m_library = nullptr;
    ISteamNetworkingSockets* m_sockets = nullptr;
    std::array<SteamNetworkingConfigValue_t, 5> m_options{};
    HSteamNetPollGroup m_group = k_HSteamNetPollGroup_Invalid;
    HSteamListenSocket m_listener = k_HSteamListenSocket_Invalid;
    Address m_listening;
    HandlePool<Link, Connection> m_connections; // a few: they are searched one by one
    std::vector<Event> m_events;
    usize m_nextEvent = 0;
    TransportEvent m_shown;
    SteamNetworkingMessage_t* m_message = nullptr; // of m_shown
    std::string m_text;                            // of m_shown
};

void NetworkLibrary::Impl::statusChanged(SteamNetConnectionStatusChangedCallback_t* change)
{
    auto* const library = reinterpret_cast<Impl*>(static_cast<intptr_t>(change->m_info.m_nUserData));
    for (SocketTransport* const transport : library->transports)
    {
        if (transport->changed(*change))
        {
            return;
        }
    }
    // A connection that its transport has closed, or one asked of a listener that is gone.
    if (change->m_info.m_eState == k_ESteamNetworkingConnectionState_Connecting)
    {
        SteamNetworkingSockets()->CloseConnection(change->m_hConn, 0, nullptr, false);
    }
}

NetworkLibrary::NetworkLibrary() : m_impl(std::make_unique<Impl>()) {}

std::unique_ptr<NetworkLibrary> NetworkLibrary::create()
{
    KAY_ASSERT_MSG(SteamNetworkingSockets() == nullptr, "One NetworkLibrary at a time");
    SteamNetworkingUtils()->SetDebugOutputFunction(k_ESteamNetworkingSocketsDebugOutputType_Warning,
                                                   writeToLog);
    SteamNetworkingErrMsg error;
    if (!GameNetworkingSockets_Init(nullptr, error))
    {
        logError("Cannot start the network: {}", error);
        return nullptr;
    }
    std::unique_ptr<NetworkLibrary> library(new NetworkLibrary());
    library->setConditions({});
    return library;
}

NetworkLibrary::~NetworkLibrary()
{
    KAY_ASSERT_MSG(m_impl->transports.empty(), "The transports are destroyed before their NetworkLibrary");
    GameNetworkingSockets_Kill();
}

std::unique_ptr<Transport> NetworkLibrary::createTransport(const TransportDesc& desc)
{
    return std::make_unique<SocketTransport>(*m_impl, desc);
}

void NetworkLibrary::setConditions(const NetworkConditions& conditions)
{
    // On the packets that leave and on those that arrive: two programs with the same conditions would meet
    // them twice, so each has those of what it sends.
    ISteamNetworkingUtils* const utils = SteamNetworkingUtils();
    utils->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_FakePacketLag_Send,
                                     static_cast<int32>(conditions.delayMilliseconds));
    utils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketJitter_Send_Avg,
                                     conditions.jitterMilliseconds * 0.5f);
    utils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketJitter_Send_Max,
                                     conditions.jitterMilliseconds);
    utils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketLoss_Send, conditions.loss * 100.0f);
    utils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketReorder_Send,
                                     conditions.reordered * 100.0f);
}

} // namespace kay::net

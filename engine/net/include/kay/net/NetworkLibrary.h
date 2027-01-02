// SPDX-License-Identifier: MIT
#pragma once

#include <memory>

#include "kay/net/Transport.h"

namespace kay::net
{

// The state that GameNetworkingSockets keeps for the whole process: its thread, its sockets, and where its
// messages go, which is the engine's log. A program that plays with others makes one, one at a time, checked
// by an assert; who plays alone has no need of it. ARCHITECTURE.md §8 says why this state is global.
//
// What its transports send is encrypted: who is on the way cannot read it. Without a service that knows the
// players, nothing proves who the other end is.
class NetworkLibrary
{
public:
    // nullptr, logged, when the system gives no sockets or no cryptography.
    [[nodiscard]] static std::unique_ptr<NetworkLibrary> create();
    ~NetworkLibrary();
    NetworkLibrary(const NetworkLibrary&) = delete;
    NetworkLibrary& operator=(const NetworkLibrary&) = delete;

    // A transport on the network, in UDP. The library must outlive it (assert).
    [[nodiscard]] std::unique_ptr<Transport> createTransport(const TransportDesc& desc = {});

    // A worse network for every transport of the program, on top of the real one.
    void setConditions(const NetworkConditions& conditions);

private:
    struct Impl;
    class SocketTransport;
    NetworkLibrary();
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::net

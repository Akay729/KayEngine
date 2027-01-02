// SPDX-License-Identifier: MIT
#pragma once

#include <memory>

#include "kay/core/Types.h"
#include "kay/net/Transport.h"

namespace kay::net
{

// A network inside the program: its transports reach each other, and nothing else does. A game played alone
// runs on one, with the same code as on a real network. The tests have a time of their own and a bad network
// that is the same at every run.
//
//     MemoryNetwork network;
//     const std::unique_ptr<Transport> host = network.createTransport();
//     const std::unique_ptr<Transport> guest = network.createTransport();
//
// With the conditions of a new one, what is sent is there at the next update of the other end.
class MemoryNetwork
{
public:
    // The same seed gives the same losses and delays.
    explicit MemoryNetwork(u64 seed = 1);
    ~MemoryNetwork();
    MemoryNetwork(const MemoryNetwork&) = delete;
    MemoryNetwork& operator=(const MemoryNetwork&) = delete;

    // It can outlive the MemoryNetwork. Every address is this computer: only the port counts.
    [[nodiscard]] std::unique_ptr<Transport> createTransport(const TransportDesc& desc = {});

    // For what is sent from now on.
    void setConditions(const NetworkConditions& conditions);
    // Lets time pass: the delays and the timeouts are in this time, which otherwise stands still.
    void advance(u64 nanoseconds);
    // Nothing leaves `transport` or reaches it any more, as with a cable pulled out: neither end is told, and
    // both find out by the timeout.
    void unplug(const Transport& transport);

private:
    struct State;
    class MemoryTransport;
    std::shared_ptr<State> m_state;
};

} // namespace kay::net

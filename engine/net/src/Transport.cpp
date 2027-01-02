// SPDX-License-Identifier: MIT
#include "kay/net/Transport.h"

namespace kay::net
{

std::string_view toString(DisconnectReason reason)
{
    switch (reason)
    {
        case DisconnectReason::Closed:
            return "closed";
        case DisconnectReason::TimedOut:
            return "timed out";
        case DisconnectReason::Failed:
            return "failed";
    }
    return "unknown";
}

} // namespace kay::net

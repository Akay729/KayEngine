// SPDX-License-Identifier: MIT
#include "kay/physics/Surface.h"

#include <algorithm>
#include <span>

#include "kay/core/Hash.h"

namespace kay::physics
{

SurfaceId surfaceId(std::string_view name)
{
    if (name.empty())
    {
        return SurfaceId::None;
    }
    // Half of a good hash is still good: a content has tens of names.
    return SurfaceId{std::max(static_cast<u32>(hash64(std::as_bytes(std::span(name)))), 1u)};
}

} // namespace kay::physics

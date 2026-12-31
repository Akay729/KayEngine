// SPDX-License-Identifier: MIT
#include "kay/physics/CollisionLayer.h"

#include <array>

#include "kay/core/Assert.h"

namespace kay::physics
{

std::string_view toString(CollisionLayer layer)
{
    switch (layer)
    {
        case CollisionLayer::Static:
            return "static";
        case CollisionLayer::Dynamic:
            return "dynamic";
        case CollisionLayer::Character:
            return "character";
        case CollisionLayer::Trigger:
            return "trigger";
        case CollisionLayer::Query:
            return "query";
    }
    KAY_UNREACHABLE();
}

bool collide(CollisionLayer a, CollisionLayer b)
{
    constexpr LayerMask kMoving = LayerMask(CollisionLayer::Dynamic) | CollisionLayer::Character;
    // By layer, those it touches.
    constexpr std::array<LayerMask, kCollisionLayerCount> kTouched = {
        kMoving,                                                    // Static
        kMoving | CollisionLayer::Static | CollisionLayer::Trigger, // Dynamic
        kMoving | CollisionLayer::Static | CollisionLayer::Trigger, // Character
        kMoving,                                                    // Trigger
        LayerMask(),                                                // Query
    };
    return kTouched[static_cast<usize>(a)].contains(b);
}

} // namespace kay::physics

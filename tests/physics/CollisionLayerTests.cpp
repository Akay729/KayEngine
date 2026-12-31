// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include "kay/physics/CollisionLayer.h"

using namespace kay;
using physics::CollisionLayer;
using physics::LayerMask;

TEST_CASE("physics::CollisionLayer: who touches whom does not depend on the order")
{
    for (u32 a = 0; a < physics::kCollisionLayerCount; ++a)
    {
        for (u32 b = 0; b < physics::kCollisionLayerCount; ++b)
        {
            CAPTURE(a);
            CAPTURE(b);
            CHECK(physics::collide(static_cast<CollisionLayer>(a), static_cast<CollisionLayer>(b)) ==
                  physics::collide(static_cast<CollisionLayer>(b), static_cast<CollisionLayer>(a)));
        }
        // Nothing meets what is there only for the queries, and what never moves does not meet itself.
        CHECK_FALSE(physics::collide(static_cast<CollisionLayer>(a), CollisionLayer::Query));
    }
    CHECK_FALSE(physics::collide(CollisionLayer::Static, CollisionLayer::Static));
    CHECK_FALSE(physics::collide(CollisionLayer::Static, CollisionLayer::Trigger));
    CHECK_FALSE(physics::collide(CollisionLayer::Trigger, CollisionLayer::Trigger));
    CHECK(physics::collide(CollisionLayer::Static, CollisionLayer::Dynamic));
    CHECK(physics::collide(CollisionLayer::Static, CollisionLayer::Character));
    CHECK(physics::collide(CollisionLayer::Dynamic, CollisionLayer::Dynamic));
    CHECK(physics::collide(CollisionLayer::Character, CollisionLayer::Trigger));
}

TEST_CASE("physics::CollisionLayer: a mask is a set")
{
    constexpr LayerMask kNone;
    constexpr LayerMask kTwo = LayerMask(CollisionLayer::Static) | CollisionLayer::Trigger;
    CHECK_FALSE(kNone.contains(CollisionLayer::Static));
    CHECK(kTwo.contains(CollisionLayer::Static));
    CHECK(kTwo.contains(CollisionLayer::Trigger));
    CHECK_FALSE(kTwo.contains(CollisionLayer::Dynamic));
    CHECK((kTwo.without(CollisionLayer::Trigger) == LayerMask(CollisionLayer::Static)));
    CHECK((physics::kSolidLayers == physics::kAllLayers.without(CollisionLayer::Trigger)));
    CHECK(physics::kSolidLayers.contains(CollisionLayer::Query));
}

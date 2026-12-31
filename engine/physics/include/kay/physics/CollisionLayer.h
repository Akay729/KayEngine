// SPDX-License-Identifier: MIT
#pragma once

#include <string_view>

#include "kay/core/Types.h"

namespace kay::physics
{

// What a body is for: it decides which bodies it touches (collide), and which queries find it (LayerMask).
enum class CollisionLayer : u8
{
    Static,    // walls, floors, the furniture that never moves
    Dynamic,   // what moves: the objects that fall, and those that the game carries around, such as a door
    Character, // the player and the other characters
    Trigger,   // a volume that notices who is inside and stops nobody
    Query,     // only queries find it: nothing collides with it
};
inline constexpr u32 kCollisionLayerCount = 5;

// "static", "dynamic", "character", "trigger", "query".
[[nodiscard]] std::string_view toString(CollisionLayer layer);

// Whether the bodies of two layers touch each other in a step. The same for (a, b) and (b, a).
[[nodiscard]] bool collide(CollisionLayer a, CollisionLayer b);

// A set of layers.
class LayerMask
{
public:
    constexpr LayerMask() = default;
    // NOLINTNEXTLINE(google-explicit-constructor): a layer is the set that holds only it.
    constexpr LayerMask(CollisionLayer layer) : m_bits(1u << static_cast<u32>(layer)) {}

    [[nodiscard]] constexpr bool contains(CollisionLayer layer) const
    {
        return (m_bits & (1u << static_cast<u32>(layer))) != 0;
    }
    [[nodiscard]] friend constexpr LayerMask operator|(LayerMask a, LayerMask b)
    {
        a.m_bits |= b.m_bits;
        return a;
    }
    [[nodiscard]] constexpr LayerMask without(CollisionLayer layer) const
    {
        LayerMask mask = *this;
        mask.m_bits &= ~(1u << static_cast<u32>(layer));
        return mask;
    }
    [[nodiscard]] constexpr bool operator==(const LayerMask&) const = default;

private:
    u32 m_bits = 0;
};

inline constexpr LayerMask kAllLayers = LayerMask(CollisionLayer::Static) | CollisionLayer::Dynamic |
                                        CollisionLayer::Character | CollisionLayer::Trigger |
                                        CollisionLayer::Query;
// What a hand or a bullet meets: everything but the triggers.
inline constexpr LayerMask kSolidLayers = kAllLayers.without(CollisionLayer::Trigger);

} // namespace kay::physics

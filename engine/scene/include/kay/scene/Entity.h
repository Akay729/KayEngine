// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Assert.h"
#include "kay/core/Types.h"

namespace kay::scene
{

// The name of an entity of a World: an index and a generation, 32 bits each. The entity itself is nothing
// more: what it is and does is in its components. Destroying it raises the generation of its index, so the
// handles to it become stale, and never name the entity that takes the index next. The default one, of
// generation 0, is invalid. An Entity means something only to the world that made it.
class Entity
{
public:
    constexpr Entity() = default;

    // A valid handle: `generation` is not 0.
    [[nodiscard]] static constexpr Entity fromParts(u32 index, u32 generation)
    {
        KAY_ASSERT(generation != 0);
        Entity entity;
        entity.m_index = index;
        entity.m_generation = generation;
        return entity;
    }
    // The one whose bits() are `bits`; the invalid one for 0.
    [[nodiscard]] static constexpr Entity fromBits(u64 bits)
    {
        Entity entity;
        entity.m_index = static_cast<u32>(bits);
        entity.m_generation = static_cast<u32>(bits >> 32);
        return entity;
    }

    [[nodiscard]] constexpr u32 index() const { return m_index; }
    [[nodiscard]] constexpr u32 generation() const { return m_generation; }
    // Both in one number, different for every entity: the generation in the high half.
    [[nodiscard]] constexpr u64 bits() const { return u64{m_generation} << 32 | m_index; }
    // False for the default one. A valid handle can still be stale: only its world can tell (World::isAlive).
    [[nodiscard]] constexpr bool isValid() const { return m_generation != 0; }

    friend constexpr bool operator==(Entity, Entity) = default;

private:
    u32 m_index = 0;
    u32 m_generation = 0;
};

} // namespace kay::scene

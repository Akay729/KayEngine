// SPDX-License-Identifier: MIT
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "kay/core/Memory.h"
#include "kay/core/Types.h"
#include "kay/scene/Entity.h"

namespace kay::scene
{

// The part of a ComponentStore that does not depend on the type: which entities have the component, and where
// it is in the array. It is what a tool that lists the components of a world sees of them.
class ComponentStoreBase
{
public:
    virtual ~ComponentStoreBase() = default;
    ComponentStoreBase(const ComponentStoreBase&) = delete;
    ComponentStoreBase& operator=(const ComponentStoreBase&) = delete;

    // The name given to World::registerComponent.
    [[nodiscard]] const std::string& name() const { return m_name; }
    [[nodiscard]] u32 size() const { return static_cast<u32>(m_entities.size()); }
    [[nodiscard]] bool contains(Entity entity) const { return position(entity) != kNoPosition; }
    // The entities that have the component, in the order of the array.
    [[nodiscard]] std::span<const Entity> entities() const { return m_entities; }
    // Changes every time that a component is added, replaced or removed, not when its values change: a system
    // that remembers it knows whether it has to look for new components.
    [[nodiscard]] u64 version() const { return m_version; }
    // The memory of the arrays, not the one that the components hold on their own.
    [[nodiscard]] virtual u64 heapBytes() const = 0;

protected:
    static constexpr u32 kNoPosition = 0xFFFFFFFF;

    explicit ComponentStoreBase(std::string_view name) : m_name(name) {}

    // Where the component of `entity` is in the array; kNoPosition when it has none, or is stale.
    [[nodiscard]] u32 position(Entity entity) const
    {
        if (entity.index() >= m_positions.size())
        {
            return kNoPosition;
        }
        const u32 found = m_positions[entity.index()];
        return found != kNoPosition && m_entities[found] == entity ? found : kNoPosition;
    }

    std::vector<Entity> m_entities; // the owner of each component of the array
    std::vector<u32> m_positions;   // by index of entity, into m_entities
    u64 m_version = 0;

private:
    friend class World;
    // Nothing happens when `entity` does not have it.
    virtual void remove(Entity entity) = 0;

    std::string m_name;
};

// The components of one type of a World: a sparse set, that is an array without holes, in the order in which
// they were added, and for each entity its position there. Going through all of them reads memory in order;
// finding that of an entity, adding and removing one cost the same whatever their number. Removing one moves
// the last of the array into its place.
//
// Only the world adds and removes. A pointer to a component is valid until one of the same type is added or
// removed.
template <typename T>
class ComponentStore final : public ComponentStoreBase
{
    static_assert(std::is_same_v<T, std::remove_cvref_t<T>>, "a component is a plain type");
    static_assert(!std::is_same_v<T, bool>, "wrap a bool in a struct: std::vector<bool> has no elements");
    static_assert(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>,
                  "the array moves its components");

public:
    explicit ComponentStore(std::string_view name) : ComponentStoreBase(name) {}

    // nullptr when `entity` does not have it, or is invalid or stale.
    [[nodiscard]] T* find(Entity entity)
    {
        const u32 found = position(entity);
        return found != kNoPosition ? &m_values[found] : nullptr;
    }
    [[nodiscard]] const T* find(Entity entity) const
    {
        const u32 found = position(entity);
        return found != kNoPosition ? &m_values[found] : nullptr;
    }
    // One for each of entities(), in the same order.
    [[nodiscard]] std::span<T> values() { return m_values; }
    [[nodiscard]] std::span<const T> values() const { return m_values; }

    [[nodiscard]] u64 heapBytes() const override
    {
        return kay::heapBytes(m_entities) + kay::heapBytes(m_positions) + kay::heapBytes(m_values);
    }

private:
    friend class World;

    T& set(Entity entity, T value)
    {
        ++m_version;
        if (T* const existing = find(entity))
        {
            *existing = std::move(value);
            return *existing;
        }
        if (entity.index() >= m_positions.size())
        {
            m_positions.resize(usize{entity.index()} + 1, kNoPosition);
        }
        m_positions[entity.index()] = size();
        m_entities.push_back(entity);
        return m_values.emplace_back(std::move(value));
    }

    void remove(Entity entity) override
    {
        const u32 removed = position(entity);
        if (removed == kNoPosition)
        {
            return;
        }
        ++m_version;
        m_positions[entity.index()] = kNoPosition;
        if (const u32 last = size() - 1; removed != last)
        {
            m_values[removed] = std::move(m_values[last]);
            m_entities[removed] = m_entities[last];
            m_positions[m_entities[removed].index()] = removed;
        }
        m_values.pop_back();
        m_entities.pop_back();
    }

    std::vector<T> m_values;
};

} // namespace kay::scene

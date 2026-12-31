// SPDX-License-Identifier: MIT
#include "kay/scene/World.h"

#include <algorithm>

#include "kay/core/Memory.h"
#include "kay/scene/Components.h"

namespace kay::scene
{

World::World()
{
    registerComponent<Hierarchy>("Hierarchy");
    registerComponent<Transform>("Transform");
}

Entity World::create()
{
    checkNoQuery();
    const Entity entity = reserve();
    createReserved();
    return entity;
}

Entity World::reserve()
{
    // The free slots first, from the last freed; then, as if the slots went on, new ones.
    const i64 unreserved = m_unreserved.fetch_sub(1, std::memory_order_relaxed);
    if (unreserved > 0)
    {
        const u32 index = m_free[static_cast<usize>(unreserved - 1)];
        return Entity::fromParts(index, m_slots[index].generation);
    }
    return Entity::fromParts(static_cast<u32>(m_slots.size()) + static_cast<u32>(-unreserved), 1);
}

void World::createReserved()
{
    const i64 unreserved = m_unreserved.load(std::memory_order_relaxed);
    const usize stillFree = static_cast<usize>(std::max(unreserved, i64{0}));
    for (usize i = stillFree; i < m_free.size(); ++i)
    {
        m_slots[m_free[i]].alive = true;
    }
    m_entityCount += static_cast<u32>(m_free.size() - stillFree);
    m_free.resize(stillFree);
    if (unreserved < 0)
    {
        const u32 added = static_cast<u32>(-unreserved);
        m_slots.resize(m_slots.size() + added, Slot{.generation = 1, .alive = true});
        m_entityCount += added;
    }
    m_unreserved.store(static_cast<i64>(stillFree), std::memory_order_relaxed);
}

void World::destroy(Entity entity)
{
    checkNoQuery();
    if (!isAlive(entity))
    {
        return;
    }
    // From the leaves up: down to an entity without children, which goes, then to its parent again.
    const ComponentStore<Hierarchy>& hierarchy = store<Hierarchy>();
    Entity current = entity;
    while (true)
    {
        const Hierarchy* const links = hierarchy.find(current);
        if (links != nullptr && links->m_firstChild.isValid())
        {
            current = links->m_firstChild;
            continue;
        }
        const Entity next = links != nullptr ? links->m_parent : Entity{};
        unlink(current);
        for (const RegisteredType& type : m_types)
        {
            type.store->remove(current);
        }
        Slot& slot = m_slots[current.index()];
        slot.alive = false;
        --m_entityCount;
        // After 4 billion entities a slot is not used again: its first handles would name a new entity.
        if (++slot.generation != 0)
        {
            m_free.push_back(current.index());
            m_unreserved.fetch_add(1, std::memory_order_relaxed);
        }
        if (current == entity)
        {
            return;
        }
        current = next;
    }
}

void World::unlink(Entity entity)
{
    ComponentStore<Hierarchy>& hierarchy = store<Hierarchy>();
    Hierarchy* const links = hierarchy.find(entity);
    if (links == nullptr || !links->m_parent.isValid())
    {
        return;
    }
    Hierarchy& parent = *hierarchy.find(links->m_parent);
    if (links->m_previousSibling.isValid())
    {
        hierarchy.find(links->m_previousSibling)->m_nextSibling = links->m_nextSibling;
    }
    else
    {
        parent.m_firstChild = links->m_nextSibling;
    }
    if (links->m_nextSibling.isValid())
    {
        hierarchy.find(links->m_nextSibling)->m_previousSibling = links->m_previousSibling;
    }
    else
    {
        parent.m_lastChild = links->m_previousSibling;
    }
    links->m_parent = {};
    links->m_previousSibling = {};
    links->m_nextSibling = {};
}

void World::setParent(Entity child, Entity parent)
{
    checkNoQuery();
    KAY_ASSERT_MSG(isAlive(child), "World::setParent: invalid or stale child");
    KAY_ASSERT_MSG(!parent.isValid() || isAlive(parent), "World::setParent: stale parent");
    if (this->parent(child) == parent)
    {
        return;
    }
    for (Entity above = parent; above.isValid(); above = this->parent(above))
    {
        KAY_ASSERT_MSG(above != child, "World::setParent: the parent is the child or depends on it");
    }
    ComponentStore<Hierarchy>& hierarchy = store<Hierarchy>();
    unlink(child);
    if (parent.isValid())
    {
        // Both first, then the references: adding a component moves the others.
        for (const Entity entity : {child, parent})
        {
            if (!hierarchy.contains(entity))
            {
                hierarchy.set(entity, Hierarchy{});
            }
        }
        Hierarchy& links = *hierarchy.find(child);
        Hierarchy& parentLinks = *hierarchy.find(parent);
        links.m_parent = parent;
        links.m_previousSibling = parentLinks.m_lastChild;
        if (parentLinks.m_lastChild.isValid())
        {
            hierarchy.find(parentLinks.m_lastChild)->m_nextSibling = child;
        }
        else
        {
            parentLinks.m_firstChild = child;
        }
        parentLinks.m_lastChild = child;
    }
    if (Transform* const transform = get<Transform>(child))
    {
        transform->m_changed = true;
    }
}

Entity World::parent(Entity entity) const
{
    const Hierarchy* const links = get<Hierarchy>(entity);
    return links != nullptr ? links->m_parent : Entity{};
}

u64 World::systemMemoryBytes() const
{
    u64 bytes = heapBytes(m_slots) + heapBytes(m_free) + heapBytes(m_types);
    for (const RegisteredType& type : m_types)
    {
        bytes += type.store->heapBytes();
    }
    return bytes;
}

} // namespace kay::scene

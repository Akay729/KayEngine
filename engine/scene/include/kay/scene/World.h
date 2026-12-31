// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <memory>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/scene/ComponentStore.h"
#include "kay/scene/Entity.h"

namespace kay::scene
{

// Component: the place of an entity among the others, which it depends on and which depend on it. Only the
// world writes it (World::setParent, World::destroy): an entity without it has no parent and no children.
class Hierarchy
{
public:
    // The invalid entity stands for none.
    [[nodiscard]] Entity parent() const { return m_parent; }
    [[nodiscard]] Entity firstChild() const { return m_firstChild; }
    [[nodiscard]] Entity lastChild() const { return m_lastChild; }
    // Among the children of the same parent, in the order in which they were given to it.
    [[nodiscard]] Entity previousSibling() const { return m_previousSibling; }
    [[nodiscard]] Entity nextSibling() const { return m_nextSibling; }

private:
    friend class World;

    Entity m_parent;
    Entity m_firstChild;
    Entity m_lastChild;
    Entity m_previousSibling;
    Entity m_nextSibling;
};

namespace detail
{

// Its address tells the types of components apart, without RTTI: it is a constant, and each type has its own.
template <typename T>
inline constexpr char kComponentKey = 0;

// The store of a component as a query sees it: a `const` type gives it for reading.
template <typename Component>
using StoreOf =
    std::conditional_t<std::is_const_v<Component>, const ComponentStore<std::remove_const_t<Component>>,
                       ComponentStore<Component>>;

// The entities that have every one of `Components`: it goes through the store with the fewest, the first
// listed among equals, and looks for each entity in the others.
template <typename... Components>
class Query
{
    static_assert(sizeof...(Components) > 0, "a query needs a component");

public:
    explicit Query(StoreOf<Components>&... stores) : m_stores(&stores...)
    {
        ((m_smallest = m_smallest == nullptr || stores.size() < m_smallest->size() ? &stores : m_smallest),
         ...);
    }

    // The entities it goes through, those without some of the components included.
    [[nodiscard]] u32 size() const { return m_smallest->size(); }

    // Calls fn for the entities from `begin` to `end`, excluded.
    template <typename Fn>
    void visit(u32 begin, u32 end, Fn& fn) const
    {
        const std::span<const Entity> entities = m_smallest->entities();
        for (u32 i = begin; i < end; ++i)
        {
            const Entity entity = entities[i];
            const std::tuple<Components*...> found{component<Components>(i, entity)...};
            if ((... && (std::get<Components*>(found) != nullptr)))
            {
                if constexpr (std::is_invocable_v<Fn&, Entity, Components&...>)
                {
                    fn(entity, *std::get<Components*>(found)...);
                }
                else
                {
                    fn(*std::get<Components*>(found)...);
                }
            }
        }
    }

private:
    template <typename Component>
    [[nodiscard]] Component* component(u32 position, Entity entity) const
    {
        StoreOf<Component>* const store = std::get<StoreOf<Component>*>(m_stores);
        return store == m_smallest ? &store->values()[position] : store->find(entity);
    }

    std::tuple<StoreOf<Components>*...> m_stores;
    const ComponentStoreBase* m_smallest = nullptr;
};

} // namespace detail

// Entities and their components: an ECS written for the engine (ARCHITECTURE.md §8). An entity is a handle; a
// component is a plain struct, kept with the others of its type in one array (ComponentStore); a system is a
// function that goes through the entities with certain components, and the program calls the systems in the
// order it wants.
//
//     scene::World world;
//     world.registerComponent<Velocity>("Velocity"); // each type once, at the start
//     const scene::Entity ball = world.create();
//     world.add(ball, scene::Transform(...));
//     world.add(ball, Velocity{...});
//     // a system: it reads what it asks for as const, and may write the rest
//     world.each<const Velocity, scene::Transform>(
//         [&](const Velocity& velocity, scene::Transform& transform) { ... });
//
// While a query runs, no entity is created or destroyed, and no component added or removed (assert): the
// system writes those changes into a CommandBuffer, and applies it when the query has ended.
//
// For one thread at a time, except parallelEach, whose function runs on several: there it may write the
// components it is given, and read those of others that no query is writing. Adding to an entity that is
// invalid or stale is a programming error (assert); destroying it, or looking for its components, is not.
class World
{
public:
    // The world registers the two components that it writes itself, Hierarchy and Transform.
    World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // Component types. `name` is for logs and tools.
    template <typename T>
    void registerComponent(std::string_view name)
    {
        KAY_ASSERT_MSG(findStore<T>() == nullptr, "component {} is registered twice", name);
        m_types.push_back({&detail::kComponentKey<T>, std::make_unique<ComponentStore<T>>(name)});
    }
    template <typename T>
    [[nodiscard]] bool isRegistered() const
    {
        return findStore<T>() != nullptr;
    }
    // Calls fn(const ComponentStoreBase&) for every type, in the order in which they were registered.
    template <typename Fn>
    void forEachComponentType(Fn&& fn) const
    {
        for (const RegisteredType& type : m_types)
        {
            fn(std::as_const(*type.store));
        }
    }

    // Entities.
    //
    // A new entity, without components.
    [[nodiscard]] Entity create();
    // Destroys the entity with its components, and its descendants with theirs.
    void destroy(Entity entity);
    [[nodiscard]] bool isAlive(Entity entity) const
    {
        return entity.index() < m_slots.size() && m_slots[entity.index()].alive &&
               m_slots[entity.index()].generation == entity.generation();
    }
    [[nodiscard]] u32 entityCount() const { return m_entityCount; }

    // Components. Their type must be registered.
    //
    // Gives a component to the entity, in place of the one it has of that type. The reference is valid until
    // a component of the same type is added or removed.
    template <typename T>
    T& add(Entity entity, T component)
    {
        static_assert(!std::is_same_v<T, Hierarchy>, "World::setParent writes the hierarchy");
        checkNoQuery();
        KAY_ASSERT_MSG(isAlive(entity), "World::add: invalid or stale entity");
        return store<T>().set(entity, std::move(component));
    }
    // Nothing happens when it does not have it.
    template <typename T>
    void remove(Entity entity)
    {
        static_assert(!std::is_same_v<T, Hierarchy>, "World::setParent writes the hierarchy");
        checkNoQuery();
        static_cast<ComponentStoreBase&>(store<T>()).remove(entity);
    }
    // nullptr when the entity does not have it, or is invalid or stale. Valid until a component of the same
    // type is added or removed.
    template <typename T>
    [[nodiscard]] T* get(Entity entity)
    {
        return store<T>().find(entity);
    }
    template <typename T>
    [[nodiscard]] const T* get(Entity entity) const
    {
        return store<T>().find(entity);
    }
    template <typename T>
    [[nodiscard]] bool has(Entity entity) const
    {
        return store<T>().contains(entity);
    }
    // The components of a type: for the systems that look for them entity by entity, since get() looks for
    // the type at every call.
    template <typename T>
    [[nodiscard]] ComponentStore<T>& store()
    {
        ComponentStore<T>* const found = findStore<T>();
        KAY_ASSERT_MSG(found != nullptr, "World: this type of component is not registered");
        return *found;
    }
    template <typename T>
    [[nodiscard]] const ComponentStore<T>& store() const
    {
        const ComponentStore<T>* const found = findStore<T>();
        KAY_ASSERT_MSG(found != nullptr, "World: this type of component is not registered");
        return *found;
    }

    // The hierarchy.
    //
    // Makes `child`, with its descendants, depend on `parent`, or on nothing when `parent` is invalid. A
    // child is destroyed with its parent, and its Transform is relative to the parent's: it keeps its value,
    // so the child moves. `parent` cannot be `child` nor one of its descendants (assert).
    void setParent(Entity child, Entity parent);
    // Invalid for an entity that depends on nothing, or that is invalid or stale.
    [[nodiscard]] Entity parent(Entity entity) const;

    // Queries: fn(Entity, Components&...), or fn(Components&...), for every entity that has all of
    // `Components`. A system asks as `const` for those it only reads. The entities come in the order of the
    // component that the fewest have, the first listed among equals: that in which they were given it, as
    // long as none has been removed.
    template <typename... Components, typename Fn>
    void each(Fn&& fn)
    {
        run(detail::Query<Components...>(store<std::remove_const_t<Components>>()...), fn);
    }
    template <typename... Components, typename Fn>
    void each(Fn&& fn) const
    {
        static_assert((... && std::is_const_v<Components>), "a const World gives components for reading");
        run(detail::Query<Components...>(store<std::remove_const_t<Components>>()...), fn);
    }
    // The same on all the threads of `jobs`, in batches of at least `minBatch` entities, each visited once;
    // it returns when all have been. fn runs on several threads at the same time: see above for what it may
    // touch. No memory is allocated, so a frame can call it.
    template <typename... Components, typename Fn>
    void parallelEach(JobSystem& jobs, u32 minBatch, Fn&& fn)
    {
        const OpenQuery open(m_openQueries);
        const detail::Query<Components...> query(store<std::remove_const_t<Components>>()...);
        // One reference in the function: std::function keeps it without allocating.
        const auto visit = [&query, &fn](u32 begin, u32 end)
        {
            query.visit(begin, end, fn);
        };
        jobs.parallelFor(query.size(), minBatch,
                         [&visit](u32 begin, u32 end, u32 /*thread*/) { visit(begin, end); });
    }

    // The memory of the entities and of the arrays of components, that reserved included; not the memory
    // that the components hold on their own, such as the text of a name.
    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    friend class CommandBuffer;

    struct Slot
    {
        u32 generation = 1; // of the entity, or of the next one while the slot is free
        bool alive = false;
    };
    struct RegisteredType
    {
        const char* key = nullptr; // &detail::kComponentKey<T>
        std::unique_ptr<ComponentStoreBase> store;
    };
    // Counts a query while it runs, for checkNoQuery. The functions of parallelEach may run queries too.
    class OpenQuery
    {
    public:
        explicit OpenQuery(std::atomic<u32>& count) : m_count(count) { m_count.fetch_add(1); }
        ~OpenQuery() { m_count.fetch_sub(1); }
        OpenQuery(const OpenQuery&) = delete;
        OpenQuery& operator=(const OpenQuery&) = delete;

    private:
        std::atomic<u32>& m_count;
    };

    template <typename T>
    [[nodiscard]] ComponentStore<T>* findStore() const
    {
        for (const RegisteredType& type : m_types)
        {
            if (type.key == &detail::kComponentKey<T>)
            {
                return static_cast<ComponentStore<T>*>(type.store.get());
            }
        }
        return nullptr;
    }

    template <typename... Components, typename Fn>
    void run(const detail::Query<Components...>& query, Fn& fn) const
    {
        const OpenQuery open(m_openQueries);
        query.visit(0, query.size(), fn);
    }

    void checkNoQuery() const
    {
        KAY_ASSERT_MSG(m_openQueries.load() == 0,
                       "World: a query is running: write the change into a CommandBuffer");
    }

    // The handle of an entity to be, from any thread, while others read the world or reserve too: it is not
    // alive until createReserved.
    [[nodiscard]] Entity reserve();
    // Brings to life the entities reserved so far.
    void createReserved();
    // Takes the entity out of the children of its parent.
    void unlink(Entity entity);

    std::vector<Slot> m_slots;
    std::vector<u32> m_free; // the indices to give again, the last first
    // How many of m_free have not been reserved; below 0, how many slots have to be added for the others.
    std::atomic<i64> m_unreserved = 0;
    u32 m_entityCount = 0;
    std::vector<RegisteredType> m_types; // few: looking for one goes through them
    mutable std::atomic<u32> m_openQueries = 0;
};

} // namespace kay::scene

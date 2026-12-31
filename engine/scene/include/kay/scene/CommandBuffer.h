// SPDX-License-Identifier: MIT
#pragma once

#include <type_traits>
#include <utility>
#include <vector>

#include "kay/core/LinearArena.h"
#include "kay/core/Types.h"
#include "kay/scene/World.h"

namespace kay::scene
{

// The changes that a system wants while its query runs, when the world cannot change: entities to create and
// to destroy, components to add and to remove. They happen in order at apply(), once the query has ended.
//
//     scene::CommandBuffer commands(world); // kept from frame to frame, with its memory
//     world.each<const Weapon>([&](scene::Entity entity, const Weapon& weapon) {
//         const scene::Entity bullet = commands.create();
//         commands.add(bullet, scene::Transform(...));
//         ...
//     });
//     commands.apply();
//
// For one thread at a time: a system that uses World::parallelEach keeps one for each thread
// (JobSystem::threadIndex) and applies them one after the other. Which thread visits an entity changes from
// run to run, and so does then the order of the changes.
class CommandBuffer
{
public:
    explicit CommandBuffer(World& world) : m_world(&world) {}
    // The changes not applied are lost, except the entities created: they come to life without components, at
    // the next change of the world.
    ~CommandBuffer();
    CommandBuffer(const CommandBuffer&) = delete;
    CommandBuffer& operator=(const CommandBuffer&) = delete;

    // The handle of the new entity, for the commands that follow and for the components that name it. It is
    // alive after apply().
    [[nodiscard]] Entity create() { return m_world->reserve(); }
    // As the functions of World with the same name. A command on an entity that is no longer alive at
    // apply(), because of another command for example, does nothing.
    void destroy(Entity entity);
    void setParent(Entity child, Entity parent);
    template <typename T>
    void add(Entity entity, T component)
    {
        static_assert(!std::is_same_v<T, Hierarchy>, "setParent writes the hierarchy");
        T* const value = ::new (m_values.allocate(sizeof(T), alignof(T))) T(std::move(component));
        m_commands.push_back({[](World* world, Entity target, void* stored)
                              {
                                  T& moved = *static_cast<T*>(stored);
                                  if (world != nullptr && world->isAlive(target))
                                  {
                                      world->add(target, std::move(moved));
                                  }
                                  moved.~T();
                              },
                              entity, value});
    }
    template <typename T>
    void remove(Entity entity)
    {
        m_commands.push_back({[](World* world, Entity target, void* /*stored*/)
                              {
                                  if (world != nullptr)
                                  {
                                      world->remove<T>(target);
                                  }
                              },
                              entity, nullptr});
    }

    // Makes the changes, in the order in which they were asked for, and forgets them. No query can be running
    // (assert). It allocates nothing when the world and the buffer have already held as much.
    void apply();
    // The commands not applied yet; create() is not one.
    [[nodiscard]] u32 size() const { return static_cast<u32>(m_commands.size()); }

private:
    struct Command
    {
        // Makes the change to `target` with the value stored for it, and destroys the value; without a world,
        // it only destroys it.
        void (*run)(World* world, Entity target, void* stored);
        Entity target;
        void* stored;
    };

    World* m_world;
    std::vector<Command> m_commands;
    LinearArena m_values;
};

} // namespace kay::scene

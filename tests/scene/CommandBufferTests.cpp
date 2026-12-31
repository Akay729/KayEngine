// SPDX-License-Identifier: MIT
// Tests for kay::scene::CommandBuffer: the changes asked for while a query runs, made when it has ended.

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/scene/CommandBuffer.h"
#include "kay/scene/World.h"

namespace
{

using kay::u32;
using kay::usize;
using kay::scene::CommandBuffer;
using kay::scene::Entity;
using kay::scene::World;

struct Count
{
    u32 value = 0;
};
// Too long to be inside of the string: LeakSanitizer sees the values that nobody destroys.
struct Text
{
    std::string text = "a text too long to be stored inside of the string itself";
};
// Names another entity.
struct Target
{
    Entity entity;
};

void registerTestComponents(World& world)
{
    world.registerComponent<Count>("Count");
    world.registerComponent<Text>("Text");
    world.registerComponent<Target>("Target");
}

} // namespace

TEST_CASE("CommandBuffer: the changes of a query happen when it has ended")
{
    World world;
    registerTestComponents(world);
    std::vector<Entity> entities;
    for (u32 i = 0; i < 6; ++i)
    {
        entities.push_back(world.create());
        world.add(entities.back(), Count{i});
    }

    CommandBuffer commands(world);
    std::vector<Entity> created;
    u32 visited = 0;
    world.each<const Count>(
        [&](Entity entity, const Count& count)
        {
            ++visited;
            if (count.value % 2 == 0)
            {
                commands.destroy(entity);
                return;
            }
            const Entity child = commands.create();
            CHECK(child.isValid());
            CHECK_FALSE(world.isAlive(child));
            commands.add(child, Count{count.value * 10});
            commands.add(child, Target{entity});
            commands.setParent(child, entity);
            commands.remove<Count>(entity);
            commands.add(entity, Text{});
            commands.add(entity, Target{child});
            created.push_back(child);
        });
    // Nothing has changed yet.
    CHECK(visited == 6);
    CHECK(world.entityCount() == 6);
    CHECK(world.store<Count>().size() == 6);
    CHECK(commands.size() == 3 + 3 * 6);

    commands.apply();
    CHECK(commands.size() == 0);
    CHECK(world.entityCount() == 6);
    REQUIRE(created.size() == 3);
    for (usize i = 0; i < 3; ++i)
    {
        const Entity kept = entities[2 * i + 1];
        CHECK_FALSE(world.isAlive(entities[2 * i]));
        CHECK(world.isAlive(kept));
        CHECK(world.isAlive(created[i]));
        CHECK((world.parent(created[i]) == kept));
        CHECK_FALSE(world.has<Count>(kept));
        CHECK(world.has<Text>(kept));
        CHECK((world.get<Target>(kept)->entity == created[i]));
        CHECK((world.get<Target>(created[i])->entity == kept));
        CHECK(world.get<Count>(created[i])->value == (2 * i + 1) * 10);
    }
    commands.apply(); // nothing left to do
    CHECK(world.entityCount() == 6);
}

TEST_CASE("CommandBuffer: a command on an entity destroyed before it does nothing")
{
    World world;
    registerTestComponents(world);
    const Entity entity = world.create();
    const Entity other = world.create();
    CommandBuffer commands(world);
    commands.destroy(entity);
    commands.destroy(entity); // two systems can both want it
    commands.add(entity, Text{});
    commands.remove<Text>(entity);
    commands.setParent(entity, other);
    commands.setParent(other, entity);
    commands.apply();
    CHECK_FALSE(world.isAlive(entity));
    CHECK(world.isAlive(other));
    CHECK_FALSE(world.parent(other).isValid());
    CHECK(world.store<Text>().size() == 0);
}

TEST_CASE("CommandBuffer: one that is not applied changes nothing but the entities it created")
{
    World world;
    registerTestComponents(world);
    const Entity entity = world.create();
    Entity created;
    {
        CommandBuffer commands(world);
        created = commands.create();
        commands.add(created, Text{});
        commands.destroy(entity);
    }
    CHECK(world.isAlive(entity));
    CHECK_FALSE(world.isAlive(created));
    const Entity next = world.create();
    CHECK((next != created));
    CHECK(world.isAlive(created));
    CHECK_FALSE(world.has<Text>(created));
    CHECK(world.entityCount() == 3);
}

TEST_CASE("CommandBuffer: the threads of a parallel query each write their own")
{
    kay::JobSystemDesc desc;
    desc.threadCount = 4;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(desc);
    REQUIRE(jobs.has_value());
    World world;
    registerTestComponents(world);
    constexpr u32 kCount = 10'000;
    std::vector<Entity> entities;
    for (u32 i = 0; i < kCount; ++i)
    {
        entities.push_back(world.create());
        world.add(entities.back(), Count{i});
    }
    // Some indices to use again: the threads take those and new ones.
    for (u32 i = 0; i < 1000; ++i)
    {
        world.destroy(entities[i]);
    }

    std::vector<std::unique_ptr<CommandBuffer>> commands;
    for (u32 i = 0; i < jobs->threadCount(); ++i)
    {
        commands.push_back(std::make_unique<CommandBuffer>(world));
    }
    world.parallelEach<const Count>(*jobs, 32,
                                    [&](Entity entity, const Count& count)
                                    {
                                        CommandBuffer& mine = *commands[jobs->threadIndex()];
                                        const Entity copy = mine.create();
                                        mine.add(copy, Target{entity});
                                        mine.add(copy, Count{count.value + kCount});
                                        mine.remove<Count>(entity);
                                    });
    for (const std::unique_ptr<CommandBuffer>& buffer : commands)
    {
        buffer->apply();
    }

    // One copy for each: no handle was given twice.
    CHECK(world.entityCount() == 2 * (kCount - 1000));
    CHECK(world.store<Count>().size() == kCount - 1000);
    std::vector<u32> copies(2 * kCount, 0);
    u32 wrong = 0;
    world.each<const Target, const Count>(
        [&](Entity copy, const Target& target, const Count& count)
        {
            wrong += world.isAlive(copy) && world.isAlive(target.entity) && !world.has<Count>(target.entity)
                         ? 0u
                         : 1u;
            ++copies[count.value];
        });
    CHECK(wrong == 0);
    for (u32 i = 1000; i < kCount; ++i)
    {
        wrong += copies[i + kCount] == 1 ? 0u : 1u;
    }
    CHECK(wrong == 0);
}

TEST_CASE("CommandBuffer: a frame like the one before allocates nothing")
{
    World world;
    registerTestComponents(world);
    for (u32 i = 0; i < 1000; ++i)
    {
        world.add(world.create(), Count{i});
    }
    CommandBuffer commands(world);
    // Every entity gives its place to a new one.
    const auto frame = [&]
    {
        world.each<const Count>(
            [&commands](Entity entity, const Count& count)
            {
                const Entity next = commands.create();
                commands.add(next, count);
                commands.add(next, Target{entity});
                commands.destroy(entity);
            });
        commands.apply();
    };
    frame();
    frame();
    kay::tests::AllocationCounter counter;
    frame();
    frame();
    counter.stop();
    CHECK_MESSAGE(counter.count() == 0, counter.report());
    CHECK(world.entityCount() == 1000);
    CHECK(world.store<Count>().size() == 1000);
}

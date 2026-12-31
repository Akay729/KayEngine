// SPDX-License-Identifier: MIT
// Tests for kay::scene::World: entities and stale handles, components, queries, also on the threads of the
// job system, the hierarchy, and the memory that a steady frame does not allocate.

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/scene/Components.h"
#include "kay/scene/World.h"

namespace
{

using kay::u32;
using kay::usize;
using kay::math::Mat4;
using kay::scene::ComponentStoreBase;
using kay::scene::Entity;
using kay::scene::Hierarchy;
using kay::scene::Transform;
using kay::scene::World;

static_assert(sizeof(Entity) == 8);
static_assert(std::is_trivially_copyable_v<Entity>);
static_assert(!Entity{}.isValid());
static_assert(Entity::fromParts(7, 3).index() == 7u && Entity::fromParts(7, 3).generation() == 3u);
static_assert(Entity::fromParts(7, 3).bits() == 0x0000000300000007u);
static_assert(Entity::fromBits(0x0000000300000007u) == Entity::fromParts(7, 3));
static_assert(!Entity::fromBits(0).isValid());
static_assert(!std::is_copy_constructible_v<World>);

struct Health
{
    int points = 0;
};
struct Speed
{
    float value = 0.0f;
};
// A component without data: it only marks an entity.
struct Frozen
{
};
// A component that owns memory: LeakSanitizer sees the ones that the world forgets.
struct Label
{
    std::string text;
};

void registerTestComponents(World& world)
{
    world.registerComponent<Health>("Health");
    world.registerComponent<Speed>("Speed");
    world.registerComponent<Frozen>("Frozen");
    world.registerComponent<Label>("Label");
}

[[nodiscard]] Entity createWithHealth(World& world, int points)
{
    const Entity entity = world.create();
    world.add(entity, Health{points});
    return entity;
}

// The children of `parent`, from the first to the last, after checking the links back.
[[nodiscard]] std::vector<Entity> childrenOf(const World& world, Entity parent)
{
    std::vector<Entity> children;
    const Hierarchy* const links = world.get<Hierarchy>(parent);
    if (links == nullptr)
    {
        return children;
    }
    for (Entity child = links->firstChild(); child.isValid();
         child = world.get<Hierarchy>(child)->nextSibling())
    {
        const Entity previous = children.empty() ? Entity{} : children.back();
        CHECK((world.get<Hierarchy>(child)->previousSibling() == previous));
        CHECK((world.parent(child) == parent));
        children.push_back(child);
    }
    const Entity last = children.empty() ? Entity{} : children.back();
    CHECK((links->lastChild() == last));
    return children;
}

} // namespace

TEST_CASE("World: entities are created and destroyed, and old handles become stale")
{
    World world;
    CHECK(world.entityCount() == 0);
    CHECK_FALSE(world.isAlive(Entity{}));

    const Entity first = world.create();
    const Entity second = world.create();
    CHECK(first.isValid());
    CHECK((first != second));
    CHECK(world.isAlive(first));
    CHECK(world.isAlive(second));
    CHECK(world.entityCount() == 2);

    world.destroy(first);
    CHECK_FALSE(world.isAlive(first));
    CHECK(world.isAlive(second));
    CHECK(world.entityCount() == 1);

    // The new entity takes the index of the old one, whose handle stays stale.
    const Entity third = world.create();
    CHECK(third.index() == first.index());
    CHECK((third != first));
    CHECK(world.isAlive(third));
    CHECK_FALSE(world.isAlive(first));

    // Destroying nothing, or twice, does nothing.
    world.destroy(first);
    world.destroy(Entity{});
    world.destroy(Entity::fromParts(1000, 1));
    CHECK(world.isAlive(third));
    CHECK(world.entityCount() == 2);
}

TEST_CASE("World: components are added, replaced and removed")
{
    World world;
    registerTestComponents(world);
    const Entity entity = createWithHealth(world, 10);
    const Entity other = createWithHealth(world, 20);
    CHECK(world.has<Health>(entity));
    CHECK_FALSE(world.has<Speed>(entity));
    CHECK(world.get<Speed>(entity) == nullptr);
    REQUIRE(world.get<Health>(entity) != nullptr);
    CHECK(world.get<Health>(entity)->points == 10);

    // One of each type at most: the second replaces the first.
    world.add(entity, Health{11});
    CHECK(world.get<Health>(entity)->points == 11);
    CHECK(world.store<Health>().size() == 2);

    // Removing one moves the last of the array into its place, and every entity keeps its own.
    world.remove<Health>(entity);
    CHECK_FALSE(world.has<Health>(entity));
    CHECK(world.isAlive(entity));
    CHECK(world.store<Health>().size() == 1);
    REQUIRE(world.get<Health>(other) != nullptr);
    CHECK(world.get<Health>(other)->points == 20);
    world.remove<Health>(entity); // it does not have it: nothing happens
    CHECK(world.store<Health>().size() == 1);

    // An entity takes its components with it, and the one that takes its index does not find them.
    world.add(other, Label{"a text too long to be stored inside of the string itself"});
    world.destroy(other);
    CHECK(world.get<Health>(other) == nullptr);
    CHECK(world.store<Health>().size() == 0);
    CHECK(world.store<Label>().size() == 0);
    const Entity reused = world.create();
    REQUIRE(reused.index() == other.index());
    CHECK_FALSE(world.has<Label>(reused));
    world.add(reused, Health{30});
    CHECK(world.get<Health>(other) == nullptr);
    CHECK_FALSE(world.has<Health>(Entity{}));
}

TEST_CASE("World: the types of components are those that the program registers")
{
    World world;
    CHECK(world.isRegistered<Transform>());
    CHECK(world.isRegistered<Hierarchy>());
    CHECK_FALSE(world.isRegistered<Health>());
    registerTestComponents(world);
    CHECK(world.isRegistered<Health>());
    static_cast<void>(createWithHealth(world, 1));

    std::vector<std::string> names;
    world.forEachComponentType(
        [&names](const ComponentStoreBase& store)
        {
            names.push_back(store.name());
            CHECK(store.size() == (store.name() == "Health" ? 1u : 0u));
        });
    CHECK(
        (names == std::vector<std::string>{"Hierarchy", "Transform", "Health", "Speed", "Frozen", "Label"}));

    // Another world has its own.
    const World other;
    CHECK_FALSE(other.isRegistered<Health>());
}

TEST_CASE("World: a store says when its components are added and removed, not when they change")
{
    World world;
    registerTestComponents(world);
    const Entity entity = createWithHealth(world, 1);
    const kay::u64 version = world.store<Health>().version();
    world.get<Health>(entity)->points = 2;
    world.add(entity, Speed{1.0f});
    CHECK(world.store<Health>().version() == version);
    world.add(entity, Health{3});
    const kay::u64 replaced = world.store<Health>().version();
    CHECK(replaced != version);
    world.remove<Health>(entity);
    CHECK(world.store<Health>().version() != replaced);
}

TEST_CASE("World: a query visits the entities that have all its components")
{
    World world;
    registerTestComponents(world);
    std::vector<Entity> entities;
    for (int i = 0; i < 12; ++i)
    {
        const Entity entity = createWithHealth(world, i);
        if (i % 2 == 0)
        {
            world.add(entity, Speed{static_cast<float>(i)});
        }
        if (i % 3 == 0)
        {
            world.add(entity, Frozen{});
        }
        entities.push_back(entity);
    }

    // In the order in which they were given the component that the fewest have.
    std::vector<int> visited;
    world.each<const Health>([&visited](const Health& health) { visited.push_back(health.points); });
    CHECK((visited == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}));
    visited.clear();
    world.each<const Health, const Speed>(
        [&](Entity entity, const Health& health, const Speed& speed)
        {
            CHECK((entity == entities[static_cast<usize>(health.points)]));
            CHECK(speed.value == static_cast<float>(health.points));
            visited.push_back(health.points);
        });
    CHECK((visited == std::vector<int>{0, 2, 4, 6, 8, 10}));
    visited.clear();
    std::as_const(world).each<const Health, const Speed, const Frozen>(
        [&visited](const Health& health, const Speed&, const Frozen&) { visited.push_back(health.points); });
    CHECK((visited == std::vector<int>{0, 6}));

    // What it writes stays, and what is destroyed or loses a component is no longer there.
    world.each<Health, const Speed>([](Health& health, const Speed&) { health.points += 100; });
    CHECK(world.get<Health>(entities[2])->points == 102);
    CHECK(world.get<Health>(entities[3])->points == 3);
    world.destroy(entities[0]);
    world.remove<Speed>(entities[6]);
    visited.clear();
    world.each<const Speed, const Health>([&visited](const Speed&, const Health& health)
                                          { visited.push_back(health.points); });
    std::ranges::sort(visited);
    CHECK((visited == std::vector<int>{102, 104, 108, 110}));

    // A query inside another.
    u32 pairs = 0;
    world.each<const Speed>([&](const Speed&)
                            { world.each<const Frozen>([&pairs](const Frozen&) { ++pairs; }); });
    CHECK(pairs == 4 * 3);
}

TEST_CASE("World: parallelEach visits every entity once")
{
    kay::JobSystemDesc desc;
    desc.threadCount = 4;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(desc);
    REQUIRE(jobs.has_value());
    World world;
    registerTestComponents(world);
    constexpr u32 kCount = 20'000;
    for (u32 i = 0; i < kCount; ++i)
    {
        const Entity entity = createWithHealth(world, static_cast<int>(i));
        if (i % 2 == 0)
        {
            world.add(entity, Speed{1.0f});
        }
    }

    // ThreadSanitizer sees two threads on one entity; the counts, an entity missed or visited twice.
    std::vector<std::atomic<u32>> visits(kCount);
    world.parallelEach<Health, const Speed>(*jobs, 64,
                                            [&visits](Entity entity, Health& health, const Speed& speed)
                                            {
                                                visits[entity.index()].fetch_add(1);
                                                health.points += static_cast<int>(speed.value);
                                            });
    u32 wrong = 0;
    world.each<const Health>(
        [&](Entity entity, const Health& health)
        {
            const u32 expected = entity.index() % 2 == 0 ? 1 : 0;
            wrong += visits[entity.index()].load() == expected &&
                             health.points == static_cast<int>(entity.index() + expected)
                         ? 0u
                         : 1u;
        });
    CHECK(wrong == 0);

    // Nobody has it: the function is never called.
    world.parallelEach<Frozen>(*jobs, 1, [&wrong](Frozen&) { ++wrong; });
    CHECK(wrong == 0);
}

TEST_CASE("World: a parent has its children in order, and destroys them with itself")
{
    World world;
    registerTestComponents(world);
    const Entity root = world.create();
    const Entity a = createWithHealth(world, 1);
    const Entity b = createWithHealth(world, 2);
    const Entity c = createWithHealth(world, 3);
    const Entity grandchild = createWithHealth(world, 4);
    const Entity stranger = createWithHealth(world, 5);
    CHECK_FALSE(world.parent(a).isValid());
    world.setParent(a, root);
    world.setParent(b, root);
    world.setParent(c, root);
    world.setParent(grandchild, b);
    CHECK((childrenOf(world, root) == std::vector<Entity>{a, b, c}));
    CHECK((childrenOf(world, b) == std::vector<Entity>{grandchild}));

    // The one in the middle goes to another parent, with its child, and comes back as the last.
    world.setParent(b, stranger);
    CHECK((childrenOf(world, root) == std::vector<Entity>{a, c}));
    CHECK((childrenOf(world, stranger) == std::vector<Entity>{b}));
    CHECK((world.parent(grandchild) == b));
    world.setParent(b, root);
    CHECK((childrenOf(world, root) == std::vector<Entity>{a, c, b}));
    CHECK(childrenOf(world, stranger).empty());
    world.setParent(a, root); // already its parent: the order does not change
    CHECK((childrenOf(world, root) == std::vector<Entity>{a, c, b}));

    // A child that is destroyed leaves the others.
    world.destroy(c);
    CHECK((childrenOf(world, root) == std::vector<Entity>{a, b}));
    world.setParent(a, Entity{});
    CHECK((childrenOf(world, root) == std::vector<Entity>{b}));
    CHECK_FALSE(world.parent(a).isValid());

    world.destroy(root);
    CHECK_FALSE(world.isAlive(root));
    CHECK_FALSE(world.isAlive(b));
    CHECK_FALSE(world.isAlive(grandchild));
    CHECK(world.isAlive(a));
    CHECK(world.isAlive(stranger));
    CHECK(world.entityCount() == 2);
    CHECK(world.store<Health>().size() == 2);
}

TEST_CASE("World: a branch thousands of entities deep is destroyed whole")
{
    World world;
    const Entity root = world.create();
    Entity parent = root;
    for (u32 i = 0; i < 50'000; ++i)
    {
        const Entity child = world.create();
        // Not to the end of the branch, or looking for a cycle would go through it at every step.
        world.setParent(parent, child);
        parent = child;
    }
    CHECK(world.entityCount() == 50'001);
    world.destroy(root); // now the leaf
    CHECK(world.entityCount() == 50'000);
    world.destroy(parent);
    CHECK(world.entityCount() == 0);
    CHECK(world.store<Hierarchy>().size() == 0);
}

TEST_CASE("World: a world that has held 100000 entities allocates nothing to create and destroy them again")
{
    kay::JobSystemDesc desc;
    desc.threadCount = 2;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(desc);
    REQUIRE(jobs.has_value());
    World world;
    registerTestComponents(world);
    constexpr u32 kCount = 100'000;
    std::vector<Entity> entities(kCount);
    const auto frame = [&]
    {
        for (Entity& entity : entities)
        {
            entity = createWithHealth(world, 1);
            world.add(entity, Transform(Mat4(1.0f)));
        }
        for (u32 i = 1; i < kCount; i += 2)
        {
            world.setParent(entities[i], entities[i - 1]);
        }
        world.each<Health, const Transform>([](Health& health, const Transform&) { ++health.points; });
        world.parallelEach<Health>(*jobs, 1024, [](Health& health) { ++health.points; });
        for (u32 i = 0; i < kCount; i += 2)
        {
            world.destroy(entities[i]);
        }
    };
    frame();
    CHECK(world.entityCount() == 0);
    const kay::u64 bytes = world.systemMemoryBytes();
    CHECK(bytes > kCount * (sizeof(Entity) + sizeof(Health) + sizeof(Transform)));

    kay::tests::AllocationCounter counter(kay::tests::AllocationCounter::Threads::Every);
    frame();
    frame();
    counter.stop();
    CHECK_MESSAGE(counter.count() == 0, counter.report());
    CHECK(world.systemMemoryBytes() == bytes);
}

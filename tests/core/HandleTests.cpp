// SPDX-License-Identifier: MIT
// Tests for kay::Handle and kay::HandlePool: bit layout, stale handles, slot reuse, retirement, lifetimes.

#include <initializer_list>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Handle.h"
#include "kay/core/Types.h"

namespace
{

struct MeshTag;
struct TextureTag;

using IntPool = kay::HandlePool<int>;
using IntHandle = IntPool::HandleType;

static_assert(sizeof(IntHandle) == sizeof(kay::u32), "a handle is a single 32-bit value");
static_assert(std::is_trivially_copyable_v<IntHandle>);
static_assert(IntHandle::kIndexBits + IntHandle::kGenerationBits == 32u);
static_assert(IntHandle::kMaxIndex == 1'048'575u);
static_assert(IntHandle::kMaxGeneration == 4'095u);
static_assert(!std::is_convertible_v<kay::Handle<MeshTag>, kay::Handle<TextureTag>>); // tags never mix
static_assert(!IntHandle{}.isValid(), "handles are usable in constant expressions");
static_assert(IntHandle::fromParts(7, 3).index() == 7u && IntHandle::fromParts(7, 3).generation() == 3u);
static_assert(!std::is_copy_constructible_v<IntPool> && std::is_nothrow_move_constructible_v<IntPool>);

// Counts its live instances, so the tests can prove that the pool runs destructors. The string member makes
// the type non-trivial and lets LeakSanitizer report a missing destructor call as well.
class Tracked
{
public:
    Tracked(int& liveCount, std::string payload) : m_liveCount(&liveCount), m_text(std::move(payload))
    {
        ++*m_liveCount;
    }
    Tracked(const Tracked& other) : m_liveCount(other.m_liveCount), m_text(other.m_text) { ++*m_liveCount; }
    Tracked(Tracked&& other) noexcept : m_liveCount(other.m_liveCount), m_text(std::move(other.m_text))
    {
        ++*m_liveCount;
    }
    Tracked& operator=(const Tracked&) = default;
    Tracked& operator=(Tracked&&) noexcept = default;
    ~Tracked() { --*m_liveCount; }

    [[nodiscard]] const std::string& text() const { return m_text; }

private:
    int* m_liveCount;
    std::string m_text;
};

} // namespace

TEST_CASE("Handle: a default-constructed handle is invalid")
{
    const IntHandle handle{};
    CHECK_FALSE(handle.isValid());
    CHECK_FALSE(static_cast<bool>(handle));
    CHECK(handle.bits() == 0u);
    CHECK(handle.index() == 0u);
    CHECK(handle.generation() == 0u);
    CHECK(handle == IntHandle{});
}

TEST_CASE("Handle: fromParts and fromBits round trip")
{
    const IntHandle handle = IntHandle::fromParts(123, 7);
    CHECK(handle.isValid());
    CHECK(static_cast<bool>(handle));
    CHECK(handle.index() == 123u);
    CHECK(handle.generation() == 7u);
    CHECK(handle.bits() == ((7u << IntHandle::kIndexBits) | 123u)); // index low, generation high
    CHECK(IntHandle::fromBits(handle.bits()) == handle);

    const IntHandle largest = IntHandle::fromParts(IntHandle::kMaxIndex, IntHandle::kMaxGeneration);
    CHECK(largest.index() == IntHandle::kMaxIndex);
    CHECK(largest.generation() == IntHandle::kMaxGeneration);
    CHECK(largest.bits() == 0xFFFF'FFFFu);
    CHECK(IntHandle::fromBits(0xFFFF'FFFFu) == largest);

    // Index 0 is a real slot: only the generation decides validity.
    const IntHandle first = IntHandle::fromParts(0, 1);
    CHECK(first.isValid());
    CHECK(first.index() == 0u);
    CHECK(first != IntHandle::fromParts(0, 2));
    CHECK_FALSE(IntHandle::fromBits(IntHandle::kMaxIndex).isValid()); // generation 0
}

TEST_CASE("HandlePool: emplace, get, contains and size")
{
    IntPool pool;
    pool.reserve(16);
    CHECK(pool.empty());
    CHECK(pool.size() == 0u);

    const IntHandle a = pool.emplace(10);
    const IntHandle b = pool.emplace(20);
    CHECK(a.isValid());
    CHECK(b.isValid());
    CHECK(a != b);
    CHECK_FALSE(pool.empty());
    CHECK(pool.size() == 2u);
    CHECK(pool.contains(a));
    CHECK(pool.contains(b));

    REQUIRE(pool.get(a) != nullptr);
    REQUIRE(pool.get(b) != nullptr);
    CHECK(*pool.get(a) == 10);
    *pool.get(b) = 25;
    const IntPool& constPool = pool;
    REQUIRE(constPool.get(b) != nullptr);
    CHECK(*constPool.get(b) == 25);

    // Handles this pool never handed out are rejected.
    CHECK_FALSE(pool.contains(IntHandle{}));
    CHECK(pool.get(IntHandle{}) == nullptr);
    CHECK_FALSE(pool.contains(IntHandle::fromParts(1000, 1))); // index past the last slot
    CHECK(pool.get(IntHandle::fromParts(1000, 1)) == nullptr);
    CHECK_FALSE(pool.contains(IntHandle::fromParts(a.index(), a.generation() + 1u))); // future generation
}

TEST_CASE("HandlePool: a removed handle goes stale and never sees the next object in its slot")
{
    IntPool pool;
    const IntHandle original = pool.emplace(1);
    CHECK(pool.remove(original));
    CHECK(pool.empty());
    CHECK_FALSE(pool.contains(original));
    CHECK(pool.get(original) == nullptr);
    CHECK_FALSE(pool.remove(original));

    const IntHandle reused = pool.emplace(2);
    CHECK(reused.index() == original.index());
    CHECK(reused.generation() == original.generation() + 1u);
    CHECK(reused != original);
    CHECK_FALSE(pool.contains(original));
    CHECK(pool.get(original) == nullptr);
    CHECK_FALSE(pool.remove(original)); // must not destroy the new object
    REQUIRE(pool.get(reused) != nullptr);
    CHECK(*pool.get(reused) == 2);
    CHECK(pool.size() == 1u);
}

TEST_CASE("HandlePool: free slots are reused last-in first-out, then new slots are appended")
{
    IntPool pool;
    const IntHandle a = pool.emplace(1);
    const IntHandle b = pool.emplace(2);
    const IntHandle c = pool.emplace(3);
    CHECK(pool.remove(a));
    CHECK(pool.remove(c));

    const IntHandle d = pool.emplace(4);
    const IntHandle e = pool.emplace(5);
    const IntHandle f = pool.emplace(6);
    CHECK(d.index() == c.index());
    CHECK(e.index() == a.index());
    CHECK(f.index() == 3u); // no free slot left
    CHECK(pool.contains(b));
    CHECK(pool.size() == 4u);
}

TEST_CASE("HandlePool: clear() removes every live object and invalidates its handles")
{
    IntPool pool;
    const IntHandle a = pool.emplace(1);
    const IntHandle b = pool.emplace(2);
    const IntHandle c = pool.emplace(3);
    CHECK(pool.remove(b)); // clear() must not free this dead slot a second time

    pool.clear();
    CHECK(pool.empty());
    CHECK(pool.size() == 0u);
    for (const IntHandle handle : {a, b, c})
    {
        CHECK_FALSE(pool.contains(handle));
        CHECK(pool.get(handle) == nullptr);
    }

    // Every slot was freed once and is now at generation 2: new objects take three distinct slots.
    const IntHandle x = pool.emplace(4);
    const IntHandle y = pool.emplace(5);
    const IntHandle z = pool.emplace(6);
    CHECK(x.index() != y.index());
    CHECK(x.index() != z.index());
    CHECK(y.index() != z.index());
    CHECK(x.generation() == 2u);
    CHECK(y.generation() == 2u);
    CHECK(z.generation() == 2u);
    CHECK(pool.size() == 3u);
}

TEST_CASE("HandlePool: forEach visits exactly the live objects, in slot order")
{
    IntPool pool;
    const IntHandle a = pool.emplace(1);
    const IntHandle b = pool.emplace(2);
    const IntHandle c = pool.emplace(3);
    CHECK(pool.remove(b));

    std::vector<std::pair<IntHandle, int>> visited;
    pool.forEach(
        [&visited](IntHandle handle, int& value)
        {
            visited.emplace_back(handle, value);
            value *= 10;
        });
    REQUIRE(visited.size() == 2u);
    CHECK(visited[0].first == a);
    CHECK(visited[0].second == 1);
    CHECK(visited[1].first == c);
    CHECK(visited[1].second == 3);

    const IntPool& constPool = pool;
    int count = 0;
    int sum = 0;
    constPool.forEach(
        [&count, &sum](IntHandle, const int& value)
        {
            ++count;
            sum += value;
        });
    CHECK(count == 2);
    CHECK(sum == 40); // the mutable pass above wrote through the references
}

TEST_CASE("HandlePool: a slot whose generations are exhausted is retired for good")
{
    IntPool pool;
    const IntHandle firstHandle = pool.emplace(0);
    REQUIRE(firstHandle.generation() == 1u);
    const kay::u32 slot = firstHandle.index();
    REQUIRE(pool.remove(firstHandle));

    // Cycle the slot through every remaining generation: 4095 emplace/remove pairs in total.
    kay::u32 firstMismatch = 0; // generation at which the slot was not reused as expected; 0 = none
    for (kay::u32 generation = 2; generation <= IntHandle::kMaxGeneration && firstMismatch == 0; ++generation)
    {
        const IntHandle handle = pool.emplace(static_cast<int>(generation));
        const bool removed = pool.remove(handle);
        if (!removed || handle.index() != slot || handle.generation() != generation)
        {
            firstMismatch = generation;
        }
    }
    CHECK(firstMismatch == 0u);

    // Removing generation kMaxGeneration retired the slot: the next object needs a new one.
    const IntHandle next = pool.emplace(-1);
    CHECK(next.index() != slot);
    CHECK(next.generation() == 1u);
    CHECK(pool.size() == 1u);
    CHECK_FALSE(pool.contains(IntHandle::fromParts(slot, IntHandle::kMaxGeneration)));
    CHECK(pool.get(IntHandle::fromParts(slot, IntHandle::kMaxGeneration)) == nullptr);

    // clear() does not bring the retired slot back either.
    pool.clear();
    const IntHandle afterClear = pool.emplace(-2);
    CHECK(afterClear.index() != slot);
}

TEST_CASE("HandlePool: objects are destroyed by remove(), clear() and the pool destructor")
{
    int liveCount = 0;
    {
        kay::HandlePool<Tracked> pool;
        const auto first = pool.emplace(liveCount, std::string(64, 'x')); // long enough to allocate
        const auto second = pool.emplace(liveCount, "second");
        CHECK(liveCount == 2);
        REQUIRE(pool.get(second) != nullptr);
        CHECK(pool.get(second)->text() == "second");

        CHECK(pool.remove(first));
        CHECK(liveCount == 1);
        CHECK_FALSE(pool.remove(first)); // no double destruction
        CHECK(liveCount == 1);

        const auto third = pool.emplace(liveCount, "third"); // reuses the slot of `first`
        CHECK(pool.contains(third));
        CHECK(liveCount == 2);

        pool.clear();
        CHECK(liveCount == 0);

        const auto fourth = pool.emplace(liveCount, "fourth");
        CHECK(pool.contains(fourth));
        CHECK(liveCount == 1);
    }
    CHECK(liveCount == 0); // the destructor destroyed the last object
}

TEST_CASE("HandlePool: moving a pool keeps its objects and handles")
{
    int liveCount = 0;
    {
        kay::HandlePool<Tracked> source;
        const auto handle = source.emplace(liveCount, "moved");
        kay::HandlePool<Tracked> destination(std::move(source));
        CHECK(destination.size() == 1u);
        REQUIRE(destination.get(handle) != nullptr);
        CHECK(destination.get(handle)->text() == "moved");
        CHECK(liveCount == 1);

        kay::HandlePool<Tracked> other;
        const auto otherHandle = other.emplace(liveCount, "other");
        CHECK(liveCount == 2);
        destination = std::move(other); // destroys the objects destination owned
        CHECK(liveCount == 1);
        REQUIRE(destination.get(otherHandle) != nullptr);
        CHECK(destination.get(otherHandle)->text() == "other");
    }
    CHECK(liveCount == 0);
}

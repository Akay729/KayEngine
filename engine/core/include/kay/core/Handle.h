// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/Memory.h"
#include "kay/core/Types.h"

namespace kay
{
/// A 32-bit generational handle: a 20-bit slot index and a 12-bit generation. Valid handles never have
/// generation 0, so the default (all-zero) handle is invalid. `Tag` only makes handles to different kinds of
/// objects distinct types.
template <typename Tag>
class Handle
{
public:
    static constexpr u32 kIndexBits = 20;
    static constexpr u32 kGenerationBits = 12;
    static constexpr u32 kMaxIndex = (1u << kIndexBits) - 1;           // 1'048'575
    static constexpr u32 kMaxGeneration = (1u << kGenerationBits) - 1; // 4095
    static_assert(kIndexBits + kGenerationBits == 32, "a handle must use exactly 32 bits");

    /// The invalid handle.
    constexpr Handle() = default;

    /// Builds a valid handle: `index` <= kMaxIndex and `generation` in [1, kMaxGeneration].
    [[nodiscard]] static constexpr Handle fromParts(u32 index, u32 generation)
    {
        KAY_ASSERT(index <= kMaxIndex && generation >= 1 && generation <= kMaxGeneration);
        return fromBits((generation << kIndexBits) | index);
    }

    /// Rebuilds a handle from the value of bits() (e.g. after storing it as a plain integer).
    [[nodiscard]] static constexpr Handle fromBits(u32 bits)
    {
        Handle handle;
        handle.m_bits = bits;
        return handle;
    }

    /// Slot index (low 20 bits).
    [[nodiscard]] constexpr u32 index() const { return m_bits & kMaxIndex; }
    /// Generation (high 12 bits); 0 only for the invalid handle.
    [[nodiscard]] constexpr u32 generation() const { return m_bits >> kIndexBits; }
    /// The packed 32-bit value.
    [[nodiscard]] constexpr u32 bits() const { return m_bits; }
    /// False for the default handle. A valid handle can still be stale: only its pool can tell.
    [[nodiscard]] constexpr bool isValid() const { return generation() != 0; }
    constexpr explicit operator bool() const { return isValid(); }

    friend constexpr bool operator==(Handle, Handle) = default;

private:
    u32 m_bits = 0;
};

/// Owns objects of type T in slots addressed by generational handles. Removing an object bumps the generation
/// of its slot, so old handles become stale (get() returns nullptr) instead of dangling. A slot whose
/// generation is exhausted is retired, never reused, so a stale handle can never alias a newer object.
/// Not thread-safe: callers must synchronize. T's constructors and destructor must not modify the same pool.
template <typename T, typename Tag = T>
class HandlePool
{
public:
    using HandleType = Handle<Tag>;

    HandlePool() = default;
    HandlePool(const HandlePool&) = delete;
    HandlePool& operator=(const HandlePool&) = delete;

    // Not defaulted: a moved-from pool is left empty, so that its size() stays consistent with its contents.
    HandlePool(HandlePool&& other) noexcept
        : m_slots(std::exchange(other.m_slots, {})), m_freeList(std::exchange(other.m_freeList, {})),
          m_size(std::exchange(other.m_size, 0u))
    {
    }

    HandlePool& operator=(HandlePool&& other) noexcept
    {
        if (this != &other)
        {
            m_slots = std::exchange(other.m_slots, {});
            m_freeList = std::exchange(other.m_freeList, {});
            m_size = std::exchange(other.m_size, 0u);
        }
        return *this;
    }

    ~HandlePool() = default;

    /// Preallocates storage for `capacity` slots (clamped to the number of addressable slots).
    void reserve(u32 capacity) { m_slots.reserve(std::min(capacity, HandleType::kMaxIndex + 1)); }

    /// Constructs an object in the most recently freed slot, or in a new one. Panics when every addressable
    /// slot is in use or retired.
    template <typename... Args>
    [[nodiscard]] HandleType emplace(Args&&... args)
    {
        u32 index = 0;
        if (!m_freeList.empty())
        {
            // LIFO: the most recently freed slot is the most likely to still be in cache.
            index = m_freeList.back();
            m_freeList.pop_back();
            m_slots[index].value.emplace(std::forward<Args>(args)...);
        }
        else
        {
            if (m_slots.size() > HandleType::kMaxIndex)
            {
                panic("HandlePool is full: all {} slots are in use or retired", HandleType::kMaxIndex + 1);
            }
            index = static_cast<u32>(m_slots.size());
            // Built by emplace_back itself, which constructs the new element before relocating the old ones:
            // `args` may refer to an object stored in this pool.
            m_slots.emplace_back(std::in_place, std::forward<Args>(args)...);
        }
        ++m_size;
        return HandleType::fromParts(index, m_slots[index].generation);
    }

    /// True when `handle` refers to a live object of this pool.
    [[nodiscard]] bool contains(HandleType handle) const { return findLiveSlot(handle) != nullptr; }

    /// The object `handle` refers to, or nullptr when the handle is invalid or stale. emplace() invalidates
    /// the returned pointer.
    [[nodiscard]] T* get(HandleType handle)
    {
        Slot* slot = findLiveSlot(handle);
        return slot != nullptr ? std::addressof(*slot->value) : nullptr;
    }

    /// Const overload of get().
    [[nodiscard]] const T* get(HandleType handle) const
    {
        const Slot* slot = findLiveSlot(handle);
        return slot != nullptr ? std::addressof(*slot->value) : nullptr;
    }

    /// Destroys the object `handle` refers to. Returns false, doing nothing, for an invalid or stale handle.
    bool remove(HandleType handle)
    {
        Slot* slot = findLiveSlot(handle);
        if (slot == nullptr)
        {
            return false;
        }
        slot->value.reset();
        --m_size;
        bumpGeneration(*slot);
        if (slot->generation != kRetiredGeneration)
        {
            m_freeList.push_back(handle.index());
        }
        return true;
    }

    /// Destroys every live object. Their handles become stale exactly as with remove().
    void clear()
    {
        // Rebuild the free list from the highest index down, so that the lowest indices are reused first.
        m_freeList.clear();
        for (u32 i = static_cast<u32>(m_slots.size()); i > 0; --i)
        {
            const u32 index = i - 1;
            Slot& slot = m_slots[index];
            if (slot.value.has_value())
            {
                slot.value.reset();
                bumpGeneration(slot);
            }
            if (slot.generation != kRetiredGeneration)
            {
                m_freeList.push_back(index);
            }
        }
        m_size = 0;
    }

    /// Number of live objects.
    [[nodiscard]] u32 size() const { return m_size; }

    /// True when the pool holds no live object.
    [[nodiscard]] bool empty() const { return m_size == 0; }

    /// The bytes of the heap that the pool holds for its objects, free slots included; not the heap that the
    /// objects hold on their own.
    [[nodiscard]] u64 heapBytes() const { return kay::heapBytes(m_slots) + kay::heapBytes(m_freeList); }

    /// Calls fn(HandleType, T&) for each live object, in slot order. fn may remove the object it is given.
    template <typename Fn>
    void forEach(Fn&& fn)
    {
        const u32 count = static_cast<u32>(m_slots.size());
        for (u32 index = 0; index < count; ++index)
        {
            Slot& slot = m_slots[index];
            if (slot.value.has_value())
            {
                fn(HandleType::fromParts(index, slot.generation), *slot.value);
            }
        }
    }

    /// Calls fn(HandleType, const T&) for each live object, in slot order.
    template <typename Fn>
    void forEach(Fn&& fn) const
    {
        const u32 count = static_cast<u32>(m_slots.size());
        for (u32 index = 0; index < count; ++index)
        {
            const Slot& slot = m_slots[index];
            if (slot.value.has_value())
            {
                fn(HandleType::fromParts(index, slot.generation), *slot.value);
            }
        }
    }

private:
    // Generation stored in a retired slot. Valid handles never have generation 0, so it matches none of them.
    static constexpr u32 kRetiredGeneration = 0;

    struct Slot
    {
        template <typename... Args>
        explicit Slot(std::in_place_t tag, Args&&... args) : value(tag, std::forward<Args>(args)...)
        {
        }

        std::optional<T> value;
        u32 generation = 1; // generation of the live object, or of the next one while the slot is free
    };

    // The slot of the live object `handle` refers to, or nullptr (invalid, out of range or stale handle).
    [[nodiscard]] const Slot* findLiveSlot(HandleType handle) const
    {
        if (!handle.isValid() || handle.index() >= m_slots.size())
        {
            return nullptr;
        }
        const Slot& slot = m_slots[handle.index()];
        // has_value() also rejects a handle forged (fromParts/fromBits) for a free slot's next generation.
        return (slot.generation == handle.generation() && slot.value.has_value()) ? &slot : nullptr;
    }

    [[nodiscard]] Slot* findLiveSlot(HandleType handle)
    {
        return const_cast<Slot*>(std::as_const(*this).findLiveSlot(handle));
    }

    // Called once the object of a slot has been destroyed, so that handles to it become stale. An exhausted
    // generation retires the slot: wrapping around to 1 would let a very old handle alias a newer object.
    static void bumpGeneration(Slot& slot)
    {
        if (slot.generation < HandleType::kMaxGeneration)
        {
            ++slot.generation;
        }
        else
        {
            slot.generation = kRetiredGeneration;
        }
    }

    std::vector<Slot> m_slots;
    std::vector<u32> m_freeList; // indices of free (not retired) slots, reused LIFO
    u32 m_size = 0;              // live objects
};
} // namespace kay

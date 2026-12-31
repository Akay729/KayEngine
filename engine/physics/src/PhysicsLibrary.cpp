// SPDX-License-Identifier: MIT
#include "kay/physics/PhysicsLibrary.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "Jolt.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::physics
{
namespace
{

// Jolt asks for memory through functions without a context, so the counts are global, like its own state.
std::atomic<u64> g_memoryBytes = 0;
std::atomic<u64> g_allocationCount = 0;

// Before each block that Jolt gets, as far from its start as the alignment asks.
struct BlockHeader
{
    u64 size = 0;
    u64 offset = 0; // of the block from the start of what malloc gave
};
constexpr usize kBlockAlignment = 16;
static_assert(sizeof(BlockHeader) == kBlockAlignment);

BlockHeader* headerOf(void* block)
{
    return reinterpret_cast<BlockHeader*>(static_cast<std::byte*>(block) - sizeof(BlockHeader));
}

void* finishBlock(void* memory, usize size, usize offset)
{
    if (memory == nullptr)
    {
        panic("Out of memory: Jolt asked for {} bytes", size);
    }
    void* const block = static_cast<std::byte*>(memory) + offset;
    *headerOf(block) = BlockHeader{size, offset};
    g_memoryBytes.fetch_add(size, std::memory_order_relaxed);
    g_allocationCount.fetch_add(1, std::memory_order_relaxed);
    return block;
}

void* allocateAligned(usize size, usize alignment)
{
    const usize offset = std::max(alignment, kBlockAlignment);
    // aligned_alloc wants a multiple of the alignment.
    const usize bytes = (size + offset + offset - 1) / offset * offset;
    return finishBlock(std::aligned_alloc(offset, bytes), size, offset);
}

void* allocate(usize size)
{
    return finishBlock(std::malloc(size + kBlockAlignment), size, kBlockAlignment);
}

void release(void* block)
{
    if (block == nullptr)
    {
        return;
    }
    const BlockHeader header = *headerOf(block);
    g_memoryBytes.fetch_sub(header.size, std::memory_order_relaxed);
    std::free(static_cast<std::byte*>(block) - header.offset);
}

// Only for the blocks of allocate.
void* reallocate(void* block, [[maybe_unused]] usize oldSize, usize newSize)
{
    if (block == nullptr)
    {
        return allocate(newSize);
    }
    BlockHeader* const header = headerOf(block);
    g_memoryBytes.fetch_sub(header->size, std::memory_order_relaxed);
    return finishBlock(std::realloc(header, newSize + kBlockAlignment), newSize, kBlockAlignment);
}

#if defined(__GNUC__)
[[gnu::format(printf, 1, 2)]]
#endif
void traceToLog(const char* format, ...)
{
    std::array<char, 1024> text{};
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text.data(), text.size(), format, arguments);
    va_end(arguments);
    logWarn("Jolt: {}", text.data());
}

#ifdef JPH_ENABLE_ASSERTS
bool assertToEngine(const char* expression, const char* message, const char* file, JPH::uint line)
{
    detail::assertFailed(expression, file, static_cast<int>(line),
                         message != nullptr ? std::string_view(message) : std::string_view());
}
#endif

} // namespace

PhysicsLibrary::PhysicsLibrary()
{
    KAY_ASSERT_MSG(JPH::Factory::sInstance == nullptr, "One PhysicsLibrary at a time");
    JPH::Allocate = allocate;
    JPH::Reallocate = reallocate;
    JPH::Free = release;
    JPH::AlignedAllocate = allocateAligned;
    JPH::AlignedFree = release;
    JPH::Trace = traceToLog;
#ifdef JPH_ENABLE_ASSERTS
    JPH::AssertFailed = assertToEngine;
#endif
    JPH::Factory::sInstance = new JPH::Factory();
    // Ends the program if this module was compiled with other definitions than the library.
    JPH::RegisterTypes();
}

PhysicsLibrary::~PhysicsLibrary()
{
    JPH::UnregisterTypes();
    delete JPH::Factory::sInstance;
    JPH::Factory::sInstance = nullptr;
}

u64 PhysicsLibrary::memoryBytes() const
{
    return g_memoryBytes.load(std::memory_order_relaxed);
}

u64 PhysicsLibrary::allocationCount() const
{
    return g_allocationCount.load(std::memory_order_relaxed);
}

} // namespace kay::physics

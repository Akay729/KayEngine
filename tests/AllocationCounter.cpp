// SPDX-License-Identifier: MIT
#include "AllocationCounter.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <iterator>
#include <mutex>
#include <new>
#include <string>

#include <doctest/doctest.h>

// glibc has the functions that walk the stack and tell which library an address belongs to. Without them
// every allocation counts as the program's.
#if __has_include(<execinfo.h>) && __has_include(<dlfcn.h>)
#    include <dlfcn.h>
#    include <execinfo.h>
#    include <link.h>
#    define KAY_TEST_CALL_STACKS 1
#else
#    define KAY_TEST_CALL_STACKS 0
#endif

namespace kay::tests
{
namespace
{

thread_local AllocationCounter* g_counter = nullptr;
// The counter of every thread; a thread that adds to it holds the mutex.
std::atomic<AllocationCounter*> g_everyThreadCounter = nullptr;
std::mutex g_everyThreadMutex;

#if KAY_TEST_CALL_STACKS
// Where the library or program that contains `address` is loaded; nullptr when it is unknown.
[[nodiscard]] const void* moduleOf(const void* address)
{
    Dl_info info{};
    return dladdr(address, &info) != 0 ? info.dli_fbase : nullptr;
}

[[nodiscard]] const void* programModule()
{
    static const void* const module = moduleOf(reinterpret_cast<const void*>(&programModule));
    return module;
}

// The address that the debug information of the program gives to `address`: a program that is loaded at a
// random place has a difference between the two.
[[nodiscard]] std::uintptr_t debugAddress(const void* address)
{
    Dl_info info{};
    void* map = nullptr;
    const bool found = dladdr1(address, &info, &map, RTLD_DL_LINKMAP) != 0 && map != nullptr;
    return reinterpret_cast<std::uintptr_t>(address) - (found ? static_cast<link_map*>(map)->l_addr : 0);
}

// The C++ library, which allocates for whoever calls it: std::string's functions are compiled into it.
[[nodiscard]] const void* standardLibraryModule()
{
    static const void* const module = moduleOf(dlsym(RTLD_DEFAULT, "__cxa_throw"));
    return module;
}
#endif

} // namespace

AllocationCounter::AllocationCounter(Threads threads)
{
    REQUIRE(g_counter == nullptr);
#if KAY_TEST_CALL_STACKS
    // The first use of these functions loads libraries and may allocate: before the count begins.
    std::array<void*, 1> stack{};
    static_cast<void>(backtrace(stack.data(), 1));
    static_cast<void>(programModule());
    static_cast<void>(standardLibraryModule());
#endif
    m_running = true;
    if (threads == Threads::Every)
    {
        REQUIRE(g_everyThreadCounter.load() == nullptr);
        g_everyThreadCounter = this;
        return;
    }
    g_counter = this;
}

AllocationCounter::~AllocationCounter()
{
    stop();
}

void AllocationCounter::stop()
{
    if (m_running)
    {
        m_running = false;
        if (g_everyThreadCounter.load() == this)
        {
            const std::lock_guard lock(g_everyThreadMutex);
            g_everyThreadCounter = nullptr;
            return;
        }
        g_counter = nullptr;
    }
}

void AllocationCounter::add(usize bytes, const void* caller)
{
    Site site;
#if KAY_TEST_CALL_STACKS
    // The innermost frames are this function's and operator new's, which are in the program too: the stack
    // that counts begins at the caller of operator new.
    constexpr usize kOwnFrames = 4;
    std::array<void*, kMaxDepth + kOwnFrames> stack{};
    const auto depth = static_cast<usize>(backtrace(stack.data(), static_cast<int>(stack.size())));
    usize first = 0;
    while (first < depth && stack[first] != caller)
    {
        ++first;
    }
    first = first < depth ? first : 0;
    // Who asked for the memory: the innermost caller outside the C++ library.
    const void* owner = nullptr;
    for (usize frame = first; frame < depth; ++frame)
    {
        owner = moduleOf(stack[frame]);
        if (owner != standardLibraryModule())
        {
            break;
        }
    }
    if (owner != programModule())
    {
        ++m_foreignCount;
        return;
    }
    site.depth = static_cast<u32>(std::min(depth - first, kMaxDepth));
    std::copy_n(stack.begin() + static_cast<std::ptrdiff_t>(first), site.depth, site.stack.begin());
#else
    static_cast<void>(caller);
#endif
    ++m_count;
    const auto sites = m_sites.begin();
    const auto found = std::find_if(sites, sites + m_siteCount, [&site](const Site& other)
                                    { return other.depth == site.depth && other.stack == site.stack; });
    if (found != sites + m_siteCount)
    {
        ++found->count;
        found->bytes += bytes;
    }
    else if (m_siteCount < kMaxSites)
    {
        site.count = 1;
        site.bytes = bytes;
        m_sites[m_siteCount++] = site;
    }
}

std::string AllocationCounter::report() const
{
    std::array<Site, kMaxSites> sites = m_sites;
    std::sort(sites.begin(), sites.begin() + m_siteCount,
              [](const Site& a, const Site& b) { return a.count > b.count; });
    std::string text = std::format("{} allocations of the program in {} places, {} of shared libraries",
                                   m_count, m_siteCount, m_foreignCount);
    for (u32 i = 0; i < m_siteCount; ++i)
    {
        std::format_to(std::back_inserter(text), "\n  {} times, {} bytes:", sites[i].count, sites[i].bytes);
#if KAY_TEST_CALL_STACKS
        for (u32 frame = 0; frame < sites[i].depth; ++frame)
        {
            if (moduleOf(sites[i].stack[frame]) == programModule())
            {
                // Less one byte, to be inside the call and not after it.
                std::format_to(std::back_inserter(text), " {:#x}", debugAddress(sites[i].stack[frame]) - 1);
            }
        }
#endif
    }
    return text;
}

// operator new calls it, with the address it returns to.
void countAllocation(usize bytes, const void* caller)
{
    if (g_counter != nullptr)
    {
        g_counter->add(bytes, caller);
    }
    else if (g_everyThreadCounter.load(std::memory_order_acquire) != nullptr)
    {
        const std::lock_guard lock(g_everyThreadMutex);
        // It may have stopped meanwhile.
        if (AllocationCounter* const counter = g_everyThreadCounter.load())
        {
            counter->add(bytes, caller);
        }
    }
}

} // namespace kay::tests

namespace
{

// The memory of every operator new below: malloc's, so that operator delete can free it whichever it was.
[[nodiscard]] void* allocate(std::size_t bytes, std::size_t alignment)
{
    const std::size_t size = std::max<std::size_t>(bytes, 1);
    if (alignment <= __STDCPP_DEFAULT_NEW_ALIGNMENT__)
    {
        return std::malloc(size);
    }
    return std::aligned_alloc(alignment, (size + alignment - 1) / alignment * alignment);
}

} // namespace

// Every form of new and delete is replaced, although the C++ library's own other forms would call the plain
// ones: AddressSanitizer brings its own copy of each form that is missing here, and what that allocates
// cannot be freed by the functions below. The libraries that the program loads, such as LLVM, use these too.
void* operator new(std::size_t bytes)
{
    kay::tests::countAllocation(bytes, __builtin_return_address(0));
    if (void* const memory = allocate(bytes, 1))
    {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new[](std::size_t bytes)
{
    kay::tests::countAllocation(bytes, __builtin_return_address(0));
    if (void* const memory = allocate(bytes, 1))
    {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t bytes, std::align_val_t alignment)
{
    kay::tests::countAllocation(bytes, __builtin_return_address(0));
    if (void* const memory = allocate(bytes, static_cast<std::size_t>(alignment)))
    {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new[](std::size_t bytes, std::align_val_t alignment)
{
    kay::tests::countAllocation(bytes, __builtin_return_address(0));
    if (void* const memory = allocate(bytes, static_cast<std::size_t>(alignment)))
    {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t bytes, const std::nothrow_t&) noexcept
{
    kay::tests::countAllocation(bytes, __builtin_return_address(0));
    return allocate(bytes, 1);
}

void* operator new[](std::size_t bytes, const std::nothrow_t&) noexcept
{
    kay::tests::countAllocation(bytes, __builtin_return_address(0));
    return allocate(bytes, 1);
}

void* operator new(std::size_t bytes, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    kay::tests::countAllocation(bytes, __builtin_return_address(0));
    return allocate(bytes, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t bytes, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    kay::tests::countAllocation(bytes, __builtin_return_address(0));
    return allocate(bytes, static_cast<std::size_t>(alignment));
}

void operator delete(void* memory) noexcept
{
    std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept
{
    std::free(memory);
}

void operator delete(void* memory, std::align_val_t) noexcept
{
    std::free(memory);
}

void operator delete(void* memory, std::size_t, std::align_val_t) noexcept
{
    std::free(memory);
}

void operator delete(void* memory, const std::nothrow_t&) noexcept
{
    std::free(memory);
}

void operator delete(void* memory, std::align_val_t, const std::nothrow_t&) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, std::size_t) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, std::align_val_t) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, std::size_t, std::align_val_t) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, const std::nothrow_t&) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, std::align_val_t, const std::nothrow_t&) noexcept
{
    std::free(memory);
}

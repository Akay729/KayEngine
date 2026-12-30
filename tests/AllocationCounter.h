// SPDX-License-Identifier: MIT
// Counts the memory allocations of the engine's code, for the tests that want none in a frame. The test
// program replaces the global operator new (AllocationCounter.cpp), which the containers of the standard
// library use; malloc is not counted. The drivers, the validation layers and SDL may allocate with the same
// operator new: the call stack of each allocation tells whose it is.
#pragma once

#include <array>
#include <string>

#include "kay/core/Types.h"

namespace kay::tests
{

// Counts the allocations of the thread that created it, or of every thread, from the constructor to stop() or
// the destructor. One at a time on each thread, and one of every thread in the program.
class AllocationCounter
{
public:
    enum class Threads
    {
        This,
        Every, // for code that gives work to a job system
    };

    explicit AllocationCounter(Threads threads = Threads::This);
    ~AllocationCounter();
    AllocationCounter(const AllocationCounter&) = delete;
    AllocationCounter& operator=(const AllocationCounter&) = delete;

    void stop();
    // Allocations made by the code in the test program: the engine, the tests and the libraries compiled into
    // it.
    [[nodiscard]] u32 count() const { return m_count; }
    // Allocations made by shared libraries, such as the driver.
    [[nodiscard]] u32 foreignCount() const { return m_foreignCount; }
    // The places in the program that allocated, the most frequent first, each with its number of allocations
    // and its call stack: addresses for `addr2line -Cfipe <test program>`.
    [[nodiscard]] std::string report() const;

    // For operator new, with the address it returns to.
    void add(usize bytes, const void* caller);

private:
    static constexpr usize kMaxDepth = 16;
    static constexpr usize kMaxSites = 64;

    // A place that allocates: a call stack.
    struct Site
    {
        std::array<void*, kMaxDepth> stack{};
        u32 depth = 0;
        u32 count = 0;
        usize bytes = 0;
    };

    bool m_running = false;
    u32 m_count = 0;
    u32 m_foreignCount = 0;
    std::array<Site, kMaxSites>
        m_sites{}; // of the program's allocations; the ones after kMaxSites are not kept
    u32 m_siteCount = 0;
};

} // namespace kay::tests

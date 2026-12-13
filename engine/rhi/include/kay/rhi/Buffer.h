// SPDX-License-Identifier: MIT
#pragma once

#include <string>

#include "kay/core/Handle.h"
#include "kay/core/Types.h"

namespace kay::rhi
{

struct BufferTag;
// A GPU buffer, owned by the Device that created it. Shaders reach buffers through their GPU address
// (Device::bufferAddress), never through descriptors (ARCHITECTURE.md §4).
using BufferHandle = Handle<BufferTag>;

// Where a buffer's memory lives, which decides who writes it.
enum class MemoryType : u8
{
    // Video memory, the fastest for the GPU. Filled by Device::uploadBuffer, through a staging buffer, or by
    // the GPU itself. The default.
    GpuOnly,
    // Memory the CPU writes directly and the GPU reads, through PCIe on a discrete GPU: for data rewritten
    // every frame. Always mapped (Device::mappedMemory).
    Upload,
    // Memory the GPU writes and the CPU reads back. Always mapped (Device::mappedMemory).
    Readback,
};

struct BufferDesc
{
    u64 size = 0; // bytes; must be greater than zero
    MemoryType memory = MemoryType::GpuOnly;
    bool indexData = false;    // can also be bound as an index buffer
    bool indirectArgs = false; // can also hold the arguments of indirect draws and dispatches
    std::string debugName;     // shown by RenderDoc and in validation messages
};

// Memory used by the engine, for logs and the debug UI. "Video memory" is the device-local heaps: dedicated
// memory on a discrete GPU, the memory reserved for the GPU on an integrated one.
struct MemoryStats
{
    // Bytes the engine has reserved from the driver, in blocks shared by many resources. This is the
    // footprint that counts against the budget.
    u64 videoMemoryReserved = 0;
    // Bytes of those blocks actually taken by live resources.
    u64 videoMemoryUsed = 0;
    // Bytes the engine may use: the driver's estimate (VK_EXT_memory_budget, or the heap size without it),
    // or the budget simulated with KAY_VRAM_BUDGET_MB.
    u64 videoMemoryBudget = 0;
    bool budgetSimulated = false;
    u32 liveBuffers = 0;
    // Objects destroyed by the engine that wait for the GPU to finish with them.
    u32 pendingDestructions = 0;
};

} // namespace kay::rhi

// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "kay/core/Types.h"

namespace kay
{
/// The memory of the process that is in RAM now (its resident set): the program, its libraries and their
/// data, including what it shares with other processes; not what has been swapped out, or reserved and never
/// written. nullopt when the system does not say (logged), and on the systems other than Linux.
[[nodiscard]] std::optional<u64> processMemoryBytes();

/// The bytes of the heap that a container holds, those it has reserved included; not the heap that its
/// elements hold on their own. The systems with much data add them up to declare their memory
/// (systemMemoryBytes): the engine does not intercept the allocations.
template <typename T>
[[nodiscard]] u64 heapBytes(const std::vector<T>& vector)
{
    return u64{vector.capacity()} * sizeof(T);
}
/// 0 for a text short enough to be inside the string.
[[nodiscard]] u64 heapBytes(const std::string& text);
} // namespace kay

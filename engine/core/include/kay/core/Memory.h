// SPDX-License-Identifier: MIT
#pragma once

#include <iterator>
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

/// Gives back the memory that `vector` has reserved and does not use, for one that will not grow any more.
/// In the place of std::vector::shrink_to_fit, which in GCC's library does nothing in a program without
/// exceptions.
template <typename T>
void shrinkToFit(std::vector<T>& vector)
{
    if (vector.capacity() > vector.size())
    {
        std::vector<T>(std::make_move_iterator(vector.begin()), std::make_move_iterator(vector.end()))
            .swap(vector);
    }
}
} // namespace kay

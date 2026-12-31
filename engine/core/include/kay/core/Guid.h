// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "kay/core/Types.h"

namespace kay
{

/// 128 bits that name something for good, an asset for example: its file may be renamed or moved, and its
/// content may change, but its Guid stays. All zero is no name.
struct Guid
{
    u64 high = 0;
    u64 low = 0;

    [[nodiscard]] bool isValid() const { return (high | low) != 0; }
    [[nodiscard]] auto operator<=>(const Guid& other) const = default;
};

/// A new name, from the random numbers of the system: two are never the same, whoever makes them.
[[nodiscard]] Guid createGuid();
/// The name of a part of `parent`: the same `kind` and `part` always give the same name. For what has no file
/// of its own, such as a mesh of a glTF file.
[[nodiscard]] Guid derivedGuid(const Guid& parent, std::string_view kind, std::string_view part);

/// 32 hexadecimal digits, lower case, `high` first.
[[nodiscard]] std::string toString(const Guid& guid);
/// Reads what toString writes, upper case too; nullopt for anything else, and for all zeros.
[[nodiscard]] std::optional<Guid> guidFromText(std::string_view text);

} // namespace kay

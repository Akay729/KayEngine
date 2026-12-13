// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>

namespace kay
{
/// Value of the environment variable `name`, or nullopt when it is not set. A variable set to an empty value
/// gives an empty string. The engine reads the environment but never changes it.
[[nodiscard]] std::optional<std::string> environmentVariable(const char* name);

/// True when the environment variable `name` is exactly "1".
[[nodiscard]] bool environmentFlag(const char* name);
} // namespace kay

// SPDX-License-Identifier: MIT
#include "kay/core/Environment.h"

#include <cstdlib>

namespace kay
{
std::optional<std::string> environmentVariable(const char* name)
{
#if defined(_MSC_VER)
    // MSVC deprecates std::getenv: _dupenv_s returns a copy that the caller frees.
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr)
    {
        return std::nullopt;
    }
    std::string result(value);
    std::free(value);
    return result;
#else
    const char* const value = std::getenv(name);
    if (value == nullptr)
    {
        return std::nullopt;
    }
    return std::string(value);
#endif
}

bool environmentFlag(const char* name)
{
    const std::optional<std::string> value = environmentVariable(name);
    return value.has_value() && *value == "1";
}
} // namespace kay

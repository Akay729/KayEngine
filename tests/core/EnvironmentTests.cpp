// SPDX-License-Identifier: MIT
#include <cstdlib>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "kay/core/Environment.h"

namespace
{

constexpr const char* kVariable = "KAY_TEST_ENVIRONMENT_VARIABLE";

// The tests change their own process environment; nothing else reads this variable.
void setVariable(const char* value)
{
#if defined(_WIN32)
    _putenv_s(kVariable, value);
#else
    setenv(kVariable, value, 1);
#endif
}

void unsetVariable()
{
#if defined(_WIN32)
    _putenv_s(kVariable, ""); // on Windows an empty value removes the variable
#else
    unsetenv(kVariable);
#endif
}

} // namespace

TEST_CASE("environmentVariable reads a set variable and reports a missing one")
{
    setVariable("some value");
    const std::optional<std::string> value = kay::environmentVariable(kVariable);
    REQUIRE(value.has_value());
    CHECK(*value == "some value");

    unsetVariable();
    CHECK_FALSE(kay::environmentVariable(kVariable).has_value());
}

TEST_CASE("environmentFlag is true only for exactly 1")
{
    setVariable("1");
    CHECK(kay::environmentFlag(kVariable));
    setVariable("0");
    CHECK_FALSE(kay::environmentFlag(kVariable));
    setVariable("10");
    CHECK_FALSE(kay::environmentFlag(kVariable));
    unsetVariable();
    CHECK_FALSE(kay::environmentFlag(kVariable));
}

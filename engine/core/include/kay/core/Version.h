// SPDX-License-Identifier: MIT
#pragma once

#include <string_view>

#include "kay/core/Types.h"

namespace kay
{
/// A version number, major.minor.patch.
struct Version
{
    u32 major;
    u32 minor;
    u32 patch;
};

/// The engine's version: the VERSION of project() in the top CMakeLists.txt.
[[nodiscard]] Version engineVersion();

/// The engine's version as text, such as "0.1.0".
[[nodiscard]] std::string_view versionString();

/// The git commit the build comes from, abbreviated to 7 digits as git does ("35f2b06"; more when 7 name more
/// than one object), followed by "-dirty" when tracked files had changes not yet committed; "unknown" when
/// the sources are not a git clone or git is missing. Read at every build, so it is the commit of the last
/// build, not of the last configure.
[[nodiscard]] std::string_view buildCommit();
} // namespace kay

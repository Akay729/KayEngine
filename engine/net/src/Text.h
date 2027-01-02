// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

#include "kay/core/Types.h"

namespace kay::net
{

// A text that came from another computer, as it can be shown on one line: its first `maxLetters` letters of
// UTF-8 that can be seen, without spaces around.
[[nodiscard]] std::string cleanText(std::string_view text, u32 maxLetters);

} // namespace kay::net

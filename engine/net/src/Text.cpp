// SPDX-License-Identifier: MIT
#include "Text.h"

#include <algorithm>

namespace kay::net
{

namespace
{

// The letter that starts at `text[at]`, and how many bytes it has: 0 when there is none.
struct Letter
{
    u32 code = 0;
    usize size = 0;
};

Letter letterAt(std::string_view text, usize at)
{
    const auto byte = [&text](usize i)
    {
        return i < text.size() ? static_cast<u32>(static_cast<u8>(text[i])) : 0u;
    };
    const u32 first = byte(at);
    if (first < 0x80)
    {
        return {.code = first, .size = 1};
    }
    const usize size = first >= 0xf0 && first < 0xf8   ? 4u
                       : first >= 0xe0 && first < 0xf0 ? 3u
                       : first >= 0xc0 && first < 0xe0 ? 2u
                                                       : 0u;
    u32 code = size == 0 ? 0u : first & (0xffu >> (size + 1));
    for (usize i = 1; i < size; ++i)
    {
        if ((byte(at + i) & 0xc0u) != 0x80u)
        {
            return {};
        }
        code = code << 6 | (byte(at + i) & 0x3fu);
    }
    // One written with more bytes than it needs, half of a pair of UTF-16, or beyond the last letter.
    constexpr u32 kSmallest[] = {0, 0, 0x80, 0x800, 0x10000};
    if (size == 0 || code < kSmallest[size] || (code >= 0xd800 && code < 0xe000) || code > 0x10ffff)
    {
        return {};
    }
    return {.code = code, .size = size};
}

// What moves the letters after it instead of being one: line ends, and the marks that turn the direction of
// the text, with which a name can look like another.
bool isInvisible(u32 code)
{
    return code < 0x20 || (code >= 0x7f && code < 0xa0) || (code >= 0x200b && code <= 0x200f) ||
           (code >= 0x2028 && code <= 0x202e) || (code >= 0x2060 && code <= 0x206f) || code == 0xfeff;
}

} // namespace

std::string cleanText(std::string_view text, u32 maxLetters)
{
    std::string clean;
    u32 letters = 0;
    for (usize at = 0; at < text.size() && letters < maxLetters;)
    {
        const Letter letter = letterAt(text, at);
        const bool keep =
            letter.size != 0 && !isInvisible(letter.code) && !(clean.empty() && letter.code == ' ');
        if (keep)
        {
            clean += text.substr(at, letter.size);
            letters += 1;
        }
        at += std::max<usize>(letter.size, 1);
    }
    while (clean.ends_with(' '))
    {
        clean.pop_back();
    }
    return clean;
}

} // namespace kay::net

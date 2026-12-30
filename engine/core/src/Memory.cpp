// SPDX-License-Identifier: MIT
#include "kay/core/Memory.h"

#include "kay/core/Config.h"
#include "kay/core/Log.h"

#if KAY_PLATFORM_LINUX
#    include <array>
#    include <charconv>
#    include <string_view>
#    include <system_error>

#    include <fcntl.h>
#    include <unistd.h>
#endif

namespace kay
{

std::optional<u64> processMemoryBytes()
{
#if KAY_PLATFORM_LINUX
    // "size resident shared text lib data dt", in pages. Read without File.h, which asks for the size first:
    // the files of /proc have none.
    std::array<char, 256> buffer{};
    const int file = ::open("/proc/self/statm", O_RDONLY | O_CLOEXEC);
    if (file < 0)
    {
        logError("Cannot open /proc/self/statm: the memory of the process is unknown");
        return std::nullopt;
    }
    const ssize_t count = ::read(file, buffer.data(), buffer.size());
    ::close(file);
    const std::string_view text(buffer.data(), count > 0 ? static_cast<usize>(count) : 0);
    const usize resident = text.find(' ');
    u64 pages = 0;
    if (resident == std::string_view::npos ||
        std::from_chars(text.data() + resident + 1, text.data() + text.size(), pages).ec != std::errc{})
    {
        logError("Cannot read /proc/self/statm: the memory of the process is unknown");
        return std::nullopt;
    }
    return pages * static_cast<u64>(::sysconf(_SC_PAGESIZE));
#else
    return std::nullopt;
#endif
}

u64 heapBytes(const std::string& text)
{
    // A string without heap has the capacity of an empty one.
    return text.capacity() > std::string().capacity() ? u64{text.capacity()} + 1 : 0;
}

} // namespace kay

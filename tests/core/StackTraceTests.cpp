// SPDX-License-Identifier: MIT
// Tests for kay::StackTrace: the calls it takes and the text it writes, with and without allocating.

#include <cstdint>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "kay/core/Config.h"
#include "kay/core/StackTrace.h"
#include "kay/core/Types.h"

#if defined(KAY_PLATFORM_LINUX)

namespace
{

using kay::StackTrace;
using kay::usize;

// Functions with names of their own, never inlined, so that each is a call in the trace. The volatile write
// keeps the compiler from turning their last call into a jump, which leaves no trace.
[[gnu::noinline]] StackTrace innermostTestFunction()
{
    const StackTrace trace = StackTrace::capture();
    volatile int afterTheCall = 0;
    static_cast<void>(afterTheCall);
    return trace;
}

[[gnu::noinline]] StackTrace callerTestFunction()
{
    const StackTrace trace = innermostTestFunction();
    volatile int afterTheCall = 0;
    static_cast<void>(afterTheCall);
    return trace;
}

// Calls itself `depth` times before it takes the trace.
[[gnu::noinline]] StackTrace nestedTestFunction(int depth)
{
    const StackTrace trace = depth > 0 ? nestedTestFunction(depth - 1) : StackTrace::capture();
    volatile int afterTheCall = depth;
    static_cast<void>(afterTheCall);
    return trace;
}

[[nodiscard]] std::string_view lineOf(std::string_view text, usize line)
{
    for (usize i = 0; i < line; ++i)
    {
        text.remove_prefix(text.find('\n') + 1);
    }
    return text.substr(0, text.find('\n'));
}

[[nodiscard]] bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

} // namespace

TEST_CASE("StackTrace: the calls from the innermost, with their names")
{
    const std::string text = callerTestFunction().toString();
    CAPTURE(text);

    CHECK(
        lineOf(text, 0).starts_with("    #0  (anonymous namespace)::innermostTestFunction() [kay-tests+0x"));
    CHECK(lineOf(text, 1).starts_with("    #1  (anonymous namespace)::callerTestFunction() [kay-tests+0x"));
    // main is further down, in the program too; what calls it is in the C library.
    CHECK(contains(text, " main [kay-tests+0x"));
    CHECK(contains(text, " [libc.so.6+0x"));
    // The last line gives the command for the lines of the code, and no newline follows it.
    const std::string_view last = std::string_view(text).substr(text.rfind('\n') + 1);
    CHECK(last.starts_with("    addr2line -Cfipe '/"));
    CHECK(contains(last, "/kay-tests' 0x"));
}

TEST_CASE("StackTrace: write gives the same lines without allocating")
{
    const StackTrace trace = callerTestFunction();

    // As a signal handler would: into memory that is already there.
    struct Text
    {
        std::array<char, 32 * 1024> characters{};
        usize size = 0;
    };
    static Text written;
    written.size = 0;
    const auto append = [](std::string_view piece, void* userData)
    {
        Text& text = *static_cast<Text*>(userData);
        text.size += piece.copy(text.characters.data() + text.size, text.characters.size() - text.size);
    };
    const kay::tests::AllocationCounter counter;
    trace.write(append, &written);
    CHECK(counter.count() == 0);

    const std::string_view text(written.characters.data(), written.size);
    CAPTURE(text);
    // The names as the compiler wrote them.
    CHECK(lineOf(text, 0).starts_with("    #0  _ZN"));
    CHECK(contains(lineOf(text, 0), "innermostTestFunction"));
    CHECK(contains(lineOf(text, 1), "callerTestFunction"));
    CHECK(text.ends_with('\n'));

    // The same calls and the same command as toString.
    const std::string readable = trace.toString();
    for (usize i = 0; i < trace.addresses().size(); ++i)
    {
        const std::string_view line = lineOf(readable, i);
        CHECK(contains(lineOf(text, i), line.substr(line.rfind('['))));
    }
    CHECK(lineOf(text, trace.addresses().size()) == lineOf(readable, trace.addresses().size()));
}

TEST_CASE("StackTrace: the calls beyond the limit are left out")
{
    const StackTrace trace = nestedTestFunction(static_cast<int>(2 * StackTrace::kMaxCalls));
    CHECK(trace.addresses().size() == StackTrace::kMaxCalls);
    CHECK_FALSE(contains(trace.toString(), " main ["));
}

TEST_CASE("StackTrace: without calls there is no text")
{
    CHECK(StackTrace{}.addresses().empty());
    CHECK(StackTrace{}.toString().empty());
}

#endif

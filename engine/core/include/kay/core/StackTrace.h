// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <span>
#include <string>
#include <string_view>

#include "kay/core/Types.h"

namespace kay
{
/// The calls that led a thread to a point of the program, from the innermost. Taking one only collects
/// addresses; the names are looked up when it is written.
///
/// The names come from the symbol table of each program or library, so they are there in every build whose
/// files have not been stripped, functions of one source file included. File and line are not looked up: the
/// text ends with the addr2line command that gives them. Linux only for now: elsewhere a trace is empty.
class StackTrace
{
public:
    /// Calls kept at most: the outermost ones are left out.
    static constexpr usize kMaxCalls = 64;

    /// The calls of this thread: the first is the function that calls capture().
    [[nodiscard]] static StackTrace capture();
    /// For a signal handler: the calls of the code that the signal interrupted, the first where it was.
    /// `context` is the third argument of the handler (SA_SIGINFO). It neither allocates nor locks.
    [[nodiscard]] static StackTrace captureInterrupted(const void* context);

    /// Where each call is, as an address inside its instruction.
    [[nodiscard]] std::span<const u64> addresses() const { return std::span(m_addresses).first(m_count); }

    /// One line per call, indented and without a newline at the end: the function, then the program or
    /// library with the address inside it. A last line has the addr2line command for the calls of the
    /// program itself. Empty when there are no calls.
    [[nodiscard]] std::string toString() const;

    /// Receives a piece of the text; `userData` is what was given to write().
    using WriteFn = void (*)(std::string_view text, void* userData);
    /// The lines of toString(), each with its newline, for a signal handler: it neither allocates nor locks,
    /// and so it leaves the names as the compiler wrote them. c++filt makes them readable.
    void write(WriteFn output, void* userData) const;

private:
    std::array<u64, kMaxCalls> m_addresses{};
    usize m_count = 0;
};
} // namespace kay

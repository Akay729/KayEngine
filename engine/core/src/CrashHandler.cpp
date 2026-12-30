// SPDX-License-Identifier: MIT
#include "kay/core/CrashHandler.h"

#include <utility>

#include "kay/core/Config.h"
#include "kay/core/Log.h"

#if defined(KAY_PLATFORM_LINUX)
#    include <array>
#    include <atomic>
#    include <cerrno>
#    include <charconv>
#    include <csignal>
#    include <cstddef>
#    include <string_view>
#    include <system_error>

#    include <fcntl.h>
#    include <sys/prctl.h>
#    include <unistd.h>

#    include "kay/core/File.h"
#    include "kay/core/StackTrace.h"
#    include "kay/core/Types.h"
#endif

namespace kay
{
#if defined(KAY_PLATFORM_LINUX)
namespace
{
constexpr std::array kSignals = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
// Room for the handler when the thread's own stack is full: the trace alone takes several KiB.
constexpr usize kSignalStackBytes = 256 * 1024;
} // namespace

struct CrashHandler::Impl
{
    int logFile = -1; // appends to the log file; -1: none
    std::array<struct sigaction, kSignals.size()> previousActions{};
    std::array<bool, kSignals.size()> replaced{}; // the ones that have a previous action to put back
    std::unique_ptr<std::byte[]> signalStack;
    stack_t previousStack{};
    bool stackReplaced = false;
    std::atomic<pid_t> reportingThread{0}; // the first one that crashed

    ~Impl();
};

namespace
{
// The system calls a signal handler with nothing of the program's, so the handler can only find its data
// through a global: the second exception to the "no mutable global state" rule, after the logger. It points
// to the one CrashHandler of the process, while it lives.
std::atomic<CrashHandler::Impl*> installedHandler{nullptr};

std::string_view describeSignal(int signal)
{
    switch (signal)
    {
        case SIGSEGV:
            return "SIGSEGV (invalid memory access)";
        case SIGBUS:
            return "SIGBUS (memory that cannot be read or written)";
        case SIGFPE:
            return "SIGFPE (arithmetic error)";
        case SIGILL:
            return "SIGILL (illegal instruction)";
        case SIGABRT:
            return "SIGABRT (abort)";
        default:
            return "unknown signal";
    }
}

void writeAll(int file, std::string_view text)
{
    while (!text.empty())
    {
        const ssize_t written = ::write(file, text.data(), text.size());
        if (written < 0 && errno == EINTR)
        {
            continue;
        }
        if (written <= 0)
        {
            return; // nobody to tell
        }
        text.remove_prefix(static_cast<usize>(written));
    }
}

void report(const CrashHandler::Impl& impl, std::string_view text)
{
    writeAll(STDERR_FILENO, text);
    if (impl.logFile >= 0)
    {
        writeAll(impl.logFile, text);
    }
}

void reportNumber(const CrashHandler::Impl& impl, u64 value, int base)
{
    std::array<char, 24> digits;
    const std::to_chars_result result =
        std::to_chars(digits.data(), digits.data() + digits.size(), value, base);
    report(impl, std::string_view(digits.data(), static_cast<usize>(result.ptr - digits.data())));
}

// Puts back what handled `signal` before the CrashHandler.
void restoreAction(CrashHandler::Impl& impl, int signal)
{
    for (usize i = 0; i < kSignals.size(); ++i)
    {
        if (kSignals[i] == signal && impl.replaced[i])
        {
            ::sigaction(signal, &impl.previousActions[i], nullptr);
            impl.replaced[i] = false;
        }
    }
}

// Runs on the thread that crashed, wherever it was: only system calls and memory on the stack.
void writeReport(const CrashHandler::Impl& impl, int signal, const siginfo_t& info, const void* context)
{
    report(impl, "Crash: ");
    report(impl, describeSignal(signal));
    // A signal that a program sent, abort() included, has no address.
    const bool sent = info.si_code <= 0;
    if (!sent)
    {
        report(impl, " at the address 0x");
        reportNumber(impl, reinterpret_cast<u64>(info.si_addr), 16);
    }
    std::array<char, 17> thread{}; // the system keeps at most 15 characters
    if (::prctl(PR_GET_NAME, thread.data()) == 0)
    {
        report(impl, ", in the thread ");
        report(impl, thread.data());
    }
    // Written before the calls are looked for: if that goes wrong, this much is there.
    report(impl, "\nCall stack, from the innermost call (c++filt makes the names readable):\n");
    StackTrace::captureInterrupted(context).write(
        [](std::string_view text, void* userData)
        { report(*static_cast<const CrashHandler::Impl*>(userData), text); },
        const_cast<CrashHandler::Impl*>(&impl));
}

void handleSignal(int signal, siginfo_t* info, void* context)
{
    CrashHandler::Impl* const impl = installedHandler.load();
    if (impl == nullptr)
    {
        // The CrashHandler is going away on another thread: once it has put the previous action back, the
        // instruction that crashed, run again, gets it.
        return;
    }
    const pid_t thread = ::gettid();
    pid_t first = 0;
    if (impl->reportingThread.compare_exchange_strong(first, thread))
    {
        writeReport(*impl, signal, *info, context);
    }
    else if (first != thread)
    {
        // Another thread crashed first: it writes its report and ends the process.
        for (;;)
        {
            ::pause();
        }
    }
    // Reported, or the report itself crashed. The process ends as if nobody had looked: on return the
    // instruction that crashed runs again and meets the previous action, which by default ends the process
    // and leaves the core dump. A signal that was sent would not come back by itself.
    restoreAction(*impl, signal);
    if (info->si_code <= 0)
    {
        ::raise(signal); // delivered on return: the signal is blocked while it is handled
    }
}
} // namespace

CrashHandler::Impl::~Impl()
{
    for (const int signal : kSignals)
    {
        restoreAction(*this, signal);
    }
    CrashHandler::Impl* self = this;
    installedHandler.compare_exchange_strong(self, nullptr);
    if (stackReplaced)
    {
        ::sigaltstack(&previousStack, nullptr);
    }
    if (logFile >= 0)
    {
        ::close(logFile);
    }
}

std::optional<CrashHandler> CrashHandler::install(const std::filesystem::path& logFile)
{
    auto impl = std::make_unique<Impl>();
    CrashHandler::Impl* none = nullptr;
    if (!installedHandler.compare_exchange_strong(none, impl.get()))
    {
        logError("Cannot install the crash handler: there is one already");
        return std::nullopt;
    }
    if (!logFile.empty())
    {
        impl->logFile = ::open(logFile.c_str(), O_WRONLY | O_APPEND | O_CLOEXEC);
        if (impl->logFile < 0)
        {
            logError("Cannot install the crash handler: cannot open the log file '{}': {}",
                     toUtf8String(logFile), std::generic_category().message(errno));
            return std::nullopt;
        }
    }

    impl->signalStack = std::make_unique<std::byte[]>(kSignalStackBytes);
    stack_t stack{};
    stack.ss_sp = impl->signalStack.get();
    stack.ss_size = kSignalStackBytes;
    impl->stackReplaced = ::sigaltstack(&stack, &impl->previousStack) == 0;

    struct sigaction action{};
    action.sa_sigaction = &handleSignal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    ::sigemptyset(&action.sa_mask);
    for (usize i = 0; i < kSignals.size(); ++i)
    {
        if (::sigaction(kSignals[i], &action, &impl->previousActions[i]) != 0)
        {
            logError("Cannot install the crash handler: sigaction failed: {}",
                     std::generic_category().message(errno));
            return std::nullopt; // ~Impl puts back the actions replaced so far
        }
        impl->replaced[i] = true;
    }
    return CrashHandler(std::move(impl));
}

namespace detail
{
// Declared in Assert.cpp: fatalError() has already logged what happened, so the abort() that follows is not
// reported.
void skipAbortReport()
{
    if (CrashHandler::Impl* const impl = installedHandler.load())
    {
        restoreAction(*impl, SIGABRT);
    }
}
} // namespace detail
#else
struct CrashHandler::Impl
{
};

std::optional<CrashHandler> CrashHandler::install(const std::filesystem::path&)
{
    logDebug("The crash handler does not support this platform yet");
    return std::nullopt;
}

namespace detail
{
void skipAbortReport() {}
} // namespace detail
#endif

CrashHandler::CrashHandler(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
CrashHandler::~CrashHandler() = default;
CrashHandler::CrashHandler(CrashHandler&& other) noexcept = default;
CrashHandler& CrashHandler::operator=(CrashHandler&& other) noexcept = default;
} // namespace kay

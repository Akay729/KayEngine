// SPDX-License-Identifier: MIT
// Changes the log level for one scope, then restores it: for example to hide the errors that a test causes on
// purpose.
#pragma once

#include "kay/core/Log.h"

namespace kay::tests
{

class ScopedLogLevel
{
public:
    explicit ScopedLogLevel(LogLevel level) : m_previous(logLevel()) { setLogLevel(level); }
    ~ScopedLogLevel() { setLogLevel(m_previous); }
    ScopedLogLevel(const ScopedLogLevel&) = delete;
    ScopedLogLevel& operator=(const ScopedLogLevel&) = delete;

private:
    LogLevel m_previous;
};

// Hides the warnings and errors of failures caused on purpose; fatal errors still show.
class ExpectedErrors : public ScopedLogLevel
{
public:
    ExpectedErrors() : ScopedLogLevel(LogLevel::Fatal) {}
};

} // namespace kay::tests

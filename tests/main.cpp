// SPDX-License-Identifier: MIT
// Test runner: doctest with a custom main() so the engine logger is configured before any test runs.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "kay/core/Log.h"

int main(int argc, char** argv)
{
    // Only warnings and errors reach stderr, so engine logs do not bury the doctest report.
    kay::setLogLevel(kay::LogLevel::Warn);

    doctest::Context context;
    context.applyCommandLine(argc, argv);
    return context.run();
}

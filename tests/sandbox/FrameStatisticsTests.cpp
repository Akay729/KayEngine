// SPDX-License-Identifier: MIT
// The figures of a run (kay::sandbox::FrameStatistics): what a series of times comes to, and the CSV.
#include <algorithm>
#include <filesystem>
#include <numeric>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "FrameStatistics.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"

namespace
{

using doctest::Approx;
using kay::f64;
using kay::usize;
using kay::sandbox::FrameStatistics;
using kay::sandbox::RunFact;
using kay::sandbox::summarize;
using kay::sandbox::TimeSummary;
using kay::sandbox::writeCsv;

[[nodiscard]] bool contains(const std::string& text, std::string_view line)
{
    return text.find(line) != std::string::npos;
}

[[nodiscard]] std::string readText(const std::filesystem::path& file)
{
    const auto bytes = kay::readBinaryFile(file);
    REQUIRE(bytes.has_value());
    std::string text(bytes->size(), '\0');
    std::ranges::transform(*bytes, text.begin(), [](std::byte byte) { return static_cast<char>(byte); });
    return text;
}

} // namespace

TEST_CASE("sandbox::summarize: the middle and the slowest of a series")
{
    // 1 to 2000 ms, in no order.
    std::vector<f64> times(2000);
    std::iota(times.begin(), times.end(), 1.0);
    std::ranges::rotate(times, times.begin() + 700);

    const TimeSummary summary = summarize(times);
    CHECK(summary.count == 2000);
    CHECK(summary.mean == Approx(1000.5));
    CHECK(summary.median == Approx(1000.0));
    CHECK(summary.p95 == Approx(1900.0));
    CHECK(summary.p99 == Approx(1980.0));
    CHECK(summary.max == Approx(2000.0));
    CHECK(summary.worst1Percent == Approx(1990.5)); // the mean of 1981 to 2000
    CHECK(summary.worst01Percent == Approx(1999.5));
}

TEST_CASE("sandbox::summarize: short series")
{
    CHECK(summarize({}).count == 0);
    CHECK(summarize({}).max == 0.0);

    const TimeSummary one = summarize({3.0});
    CHECK(one.median == Approx(3.0));
    CHECK(one.p99 == Approx(3.0));
    CHECK(one.worst1Percent == Approx(3.0));

    // Fewer than a hundred frames: the worst is one.
    const TimeSummary three = summarize({2.0, 9.0, 4.0});
    CHECK(three.median == Approx(4.0));
    CHECK(three.worst1Percent == Approx(9.0));
    CHECK(three.worst01Percent == Approx(9.0));
}

TEST_CASE("sandbox::writeCsv: a line for each fact and for each figure")
{
    const kay::tests::ScratchDirectory scratch("frame-statistics");
    FrameStatistics statistics;
    statistics.reserve(2);
    statistics.gpuTimes = {4.0, 6.0};
    statistics.pass("Lighting").gpuMilliseconds = {1.0, 1.5};
    statistics.pass("GBuffer").cpuMilliseconds = {0.25};
    statistics.pass("Lighting").gpuMilliseconds.push_back(2.0); // the same pass again
    CHECK(statistics.passTimes.size() == 2);

    const std::vector<RunFact> facts = {{"gpu", "", "Radeon \"RENOIR\", a name with a comma"},
                                        {"video memory", "MiB", "512.5"}};
    const std::filesystem::path file = scratch.path() / "run.csv";
    REQUIRE(writeCsv(file, facts, statistics));
    const std::string text = readText(file);
    CHECK(text.starts_with("measure,unit,value\n"));
    CHECK(contains(text, "\"gpu\",\"\",\"Radeon \"\"RENOIR\"\", a name with a comma\"\n"));
    CHECK(contains(text, "\"video memory\",\"MiB\",\"512.5\"\n"));
    CHECK(contains(text, "\"gpu frame, mean\",\"ms\",\"5.0000\"\n"));
    CHECK(contains(text, "\"gpu frame, worst 1%\",\"ms\",\"6.0000\"\n"));
    CHECK(contains(text, "\"gpu pass Lighting, median\",\"ms\",\"1.5000\"\n"));
    CHECK(contains(text, "\"cpu pass GBuffer, mean\",\"ms\",\"0.2500\"\n"));
    // Nothing for what was not measured.
    CHECK(!contains(text, "cpu frame"));
    CHECK(!contains(text, "gpu pass GBuffer"));

    const kay::tests::ExpectedErrors expected;
    CHECK(!writeCsv(scratch.path() / "missing" / "run.csv", facts, statistics));
}

// SPDX-License-Identifier: MIT
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/io/AsyncReader.h"
#include "kay/io/FileSystem.h"
#include "kay/io/PackageWriter.h"

using kay::u32;
using kay::usize;
using kay::io::AsyncReader;
using kay::io::AsyncReaderDesc;
using kay::io::FileSystem;
using kay::io::PackageWriter;
using kay::io::ReadPriority;
using kay::io::ReadRequest;
using kay::io::ReadResult;
using kay::io::ReadTicket;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

namespace
{

using Bytes = std::vector<std::byte>;

// The files "0" to "29", of sizes from nothing to about 900 KB, in a folder mounted as "folder" and in a
// package mounted as "package"; and a job system.
struct Fixture
{
    explicit Fixture(u32 threads = 4)
    {
        kay::JobSystemDesc desc;
        desc.threadCount = threads;
        jobs = kay::JobSystem::create(desc);
        REQUIRE(jobs.has_value());
        const std::filesystem::path package = scratch.path() / "files.kpak";
        std::optional<PackageWriter> writer =
            PackageWriter::create(package, *jobs, kay::io::kFastCompressionLevel);
        REQUIRE(writer.has_value());
        std::error_code error;
        REQUIRE(std::filesystem::create_directory(folder(), error));
        for (u32 i = 0; i < 30; ++i)
        {
            const Bytes bytes = content(i);
            REQUIRE(kay::writeBinaryFile(folder() / std::to_string(i), bytes));
            REQUIRE(writer->add(std::to_string(i), bytes));
        }
        REQUIRE(writer->finish());
        REQUIRE(files.mount("folder", folder()));
        REQUIRE(files.mountPackage("package", package));
    }

    [[nodiscard]] std::filesystem::path folder() const { return scratch.path() / "folder"; }

    [[nodiscard]] static Bytes content(u32 file)
    {
        Bytes bytes(usize{file} * file * 1000);
        for (usize i = 0; i < bytes.size(); ++i)
        {
            bytes[i] = static_cast<std::byte>((i / 9) % (file + 2));
        }
        return bytes;
    }

    // Waits, without update, until the thread has read `count` files.
    static void waitUntilRead(const AsyncReader& reader, u32 count)
    {
        while (reader.stats().filesRead < count)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    ScratchDirectory scratch;
    std::optional<kay::JobSystem> jobs;
    FileSystem files;
};

[[nodiscard]] ReadRequest request(std::string path, std::function<void(const ReadResult&)> finished,
                                  ReadPriority priority = ReadPriority::Normal)
{
    ReadRequest request;
    request.path = std::move(path);
    request.priority = priority;
    request.finished = std::move(finished);
    return request;
}

} // namespace

TEST_CASE("io::AsyncReader: many files at once, the same bytes from a folder and from a package")
{
    for (const u32 threads : {1u, 4u})
    {
        CAPTURE(threads);
        Fixture fixture(threads);
        AsyncReader reader(fixture.files, *fixture.jobs);
        CHECK(reader.pendingCount() == 0);
        const std::thread::id mainThread = std::this_thread::get_id();
        std::atomic<u32> decoded = 0;
        std::map<std::string, u32> finished;
        for (u32 i = 0; i < 30; ++i)
        {
            for (const std::string_view mount : {"folder:/", "package:/"})
            {
                const std::string path = std::format("{}{}", mount, i);
                const Bytes expected = Fixture::content(i);
                const bool decodes = i % 2 == 0; // the others get the bytes at the end
                ReadRequest one =
                    request(path,
                            [&finished, path, expected, decodes, mainThread](const ReadResult& result)
                            {
                                ++finished[path];
                                CHECK(result.succeeded);
                                CHECK(result.bytes.empty() == decodes);
                                CHECK((decodes || std::ranges::equal(result.bytes, expected)));
                                CHECK(std::this_thread::get_id() == mainThread);
                            });
                if (decodes)
                {
                    one.decode = [&decoded, expected](std::span<const std::byte> bytes)
                    {
                        ++decoded;
                        return std::ranges::equal(bytes, expected);
                    };
                }
                CHECK(reader.read(std::move(one)).id != 0);
            }
        }
        CHECK(reader.pendingCount() == 60);
        // Half of the time a loop of frames, half of the time a wait.
        while (threads == 4 && reader.pendingCount() > 0)
        {
            reader.update();
            std::this_thread::yield();
        }
        reader.waitForAll();
        CHECK(reader.pendingCount() == 0);
        CHECK(decoded == 30);
        CHECK(finished.size() == 60);
        CHECK(std::ranges::all_of(finished, [](const auto& entry) { return entry.second == 1; }));
        const kay::io::AsyncReaderStats stats = reader.stats();
        CHECK(stats.filesRead == 60);
        CHECK(stats.storedBytes < stats.bytes);
        CHECK(stats.readNanoseconds > 0);
        reader.waitForAll(); // nothing left: it returns
    }
}

TEST_CASE("io::AsyncReader: the start of a file alone")
{
    Fixture fixture(2);
    AsyncReader reader(fixture.files, *fixture.jobs);
    u32 finished = 0;
    for (const std::string_view mount : {"folder:/", "package:/"})
    {
        for (const u32 file : {1u, 29u}) // 1,000 bytes and 841,000
        {
            const Bytes expected = Fixture::content(file);
            ReadRequest one = request(
                std::format("{}{}", mount, file),
                [&finished, expected](const ReadResult& result)
                {
                    ++finished;
                    CHECK(result.succeeded);
                    CHECK(result.bytes.size() >= std::min<usize>(expected.size(), 5000));
                    CHECK(result.bytes.size() <= 256 * 1024); // a block of the package
                    CHECK(std::ranges::equal(result.bytes, std::span(expected).first(result.bytes.size())));
                });
            one.startBytes = 5000;
            reader.read(std::move(one));
        }
    }
    reader.waitForAll();
    CHECK(finished == 4);
}

TEST_CASE("io::AsyncReader: the priorities decide the order, and the memory in flight has a limit")
{
    Fixture fixture;
    AsyncReaderDesc desc;
    desc.maxBytesInFlight = 1; // one file at a time: the order in which they finish is that of the reads
    AsyncReader reader(fixture.files, *fixture.jobs, desc);
    std::string order;
    const auto ask = [&](u32 file, ReadPriority priority, char letter)
    {
        return reader.read(request(
            std::format("package:/{}", file), [&order, letter](const ReadResult&) { order += letter; },
            priority));
    };
    ask(5, ReadPriority::Low, 'a');
    Fixture::waitUntilRead(reader, 1);
    ask(6, ReadPriority::Low, 'g');
    ask(7, ReadPriority::Normal, 'd');
    ask(8, ReadPriority::High, 'b');
    ask(9, ReadPriority::Normal, 'e');
    const ReadTicket cancelled = ask(10, ReadPriority::High, 'x');
    ask(11, ReadPriority::High, 'c');
    ask(12, ReadPriority::Normal, 'f');
    reader.cancel(cancelled);
    CHECK(reader.pendingCount() == 7);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(reader.stats().filesRead == 1); // until update gives the first one away
    reader.waitForAll();
    CHECK(order == "abcdefg");
    CHECK(reader.stats().filesRead == 7); // the cancelled one never left the disk
}

TEST_CASE("io::AsyncReader: after cancel no function of the request runs")
{
    Fixture fixture;
    AsyncReader reader(fixture.files, *fixture.jobs);
    std::atomic<u32> decoded = 0;
    u32 finished = 0;
    const auto counting = [&](u32 file)
    {
        ReadRequest one =
            request(std::format("package:/{}", file), [&finished](const ReadResult&) { ++finished; });
        one.decode = [&decoded](std::span<const std::byte>)
        {
            ++decoded;
            return true;
        };
        return one;
    };

    // Read, but not seen by update yet.
    const ReadTicket read = reader.read(counting(20));
    Fixture::waitUntilRead(reader, 1);
    reader.cancel(read);
    CHECK(reader.pendingCount() == 1); // until update drops it
    reader.waitForAll();
    CHECK(reader.pendingCount() == 0);
    CHECK(decoded == 0);

    // While it is being decoded: cancel waits for the function.
    std::atomic<bool> started = false;
    std::atomic<bool> ended = false;
    ReadRequest slow = counting(20);
    slow.decode = [&](std::span<const std::byte>)
    {
        started = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        ended = true;
        return true;
    };
    const ReadTicket decoding = reader.read(std::move(slow));
    while (!started)
    {
        reader.update();
    }
    reader.cancel(decoding);
    CHECK(ended);
    reader.waitForAll();
    CHECK(finished == 0);

    // At any moment.
    for (u32 round = 0; round < 40; ++round)
    {
        auto alive = std::make_unique<std::atomic<bool>>(true);
        std::atomic<bool>* const flag = alive.get();
        ReadRequest one = counting(3 + round % 25);
        std::atomic<u32> late = 0;
        one.decode = [flag, &late](std::span<const std::byte>)
        {
            late += *flag ? 0 : 1;
            return true;
        };
        const ReadTicket ticket = reader.read(std::move(one));
        for (u32 i = 0; i < round; ++i)
        {
            reader.update();
            std::this_thread::sleep_for(std::chrono::microseconds(20));
        }
        reader.cancel(ticket);
        *flag = false;
        reader.waitForAll();
        CHECK(late == 0);
    }

    // Finished, unknown or none: nothing happens.
    const ReadTicket last = reader.read(counting(4));
    const u32 before = finished;
    reader.waitForAll();
    CHECK(finished == before + 1);
    reader.cancel(last);
    reader.cancel(ReadTicket{12345});
    reader.cancel({});
}

TEST_CASE("io::AsyncReader: what cannot be read, is damaged or cannot be decoded is said to have failed")
{
    Fixture fixture;
    const std::filesystem::path damagedPath = fixture.scratch.path() / "damaged.kpak";
    Bytes damaged = kay::readBinaryFile(fixture.scratch.path() / "files.kpak").value_or(Bytes());
    // "29" is the last one that was added, and ends right before the index: its last block.
    kay::u64 indexOffset = 0;
    std::ranges::copy(std::span(damaged).subspan(16, 8),
                      std::as_writable_bytes(std::span(&indexOffset, 1)).begin());
    damaged[static_cast<usize>(indexOffset) - 1] ^= std::byte{1};
    REQUIRE(kay::writeBinaryFile(damagedPath, damaged));
    REQUIRE(fixture.files.mountPackage("damaged", damagedPath));

    const ExpectedErrors quiet;
    AsyncReader reader(fixture.files, *fixture.jobs);
    std::string failed;
    std::atomic<u32> decoded = 0;
    const auto ask = [&](std::string path, char letter, bool decodes)
    {
        ReadRequest one = request(std::move(path),
                                  [&failed, letter](const ReadResult& result)
                                  {
                                      if (!result.succeeded)
                                      {
                                          CHECK(result.bytes.empty());
                                          failed += letter;
                                      }
                                  });
        one.decode = [&decoded, decodes](std::span<const std::byte>)
        {
            ++decoded;
            return decodes;
        };
        reader.read(std::move(one));
    };
    ask("package:/missing", 'a', true);
    ask("folder:/missing", 'b', true);
    ask("nowhere:/0", 'c', true);
    ask("damaged:/29", 'd', true);
    ask("package:/4", 'e', false);
    ask("damaged:/4", 'f', true); // the others of the damaged package are good
    reader.waitForAll();
    std::ranges::sort(failed);
    CHECK(failed == "abcde");
    CHECK(decoded == 2);
}

TEST_CASE("io::AsyncReader: a function that ends a request can ask for others and cancel them")
{
    Fixture fixture;
    AsyncReader reader(fixture.files, *fixture.jobs);
    // As a scene does with its meshes.
    std::vector<ReadTicket> parts;
    u32 finished = 0;
    reader.read(request("package:/2",
                        [&](const ReadResult&)
                        {
                            for (u32 i = 3; i < 9; ++i)
                            {
                                parts.push_back(reader.read(request(std::format("package:/{}", i),
                                                                    [&](const ReadResult&)
                                                                    {
                                                                        ++finished;
                                                                        for (const ReadTicket& part : parts)
                                                                        {
                                                                            reader.cancel(part);
                                                                        }
                                                                    })));
                            }
                        }));
    reader.waitForAll();
    CHECK(parts.size() == 6);
    CHECK(finished == 1); // the first of them has cancelled the others
}

TEST_CASE("io::AsyncReader: destroyed with requests in every state, it calls nothing")
{
    Fixture fixture;
    for (u32 round = 0; round < 20; ++round)
    {
        u32 finished = 0;
        u32 before = 0;
        std::atomic<bool> alive = true; // it must outlive the reader, whose jobs look at it
        {
            AsyncReader reader(fixture.files, *fixture.jobs);
            for (u32 i = 0; i < 30; ++i)
            {
                ReadRequest one =
                    request(std::format("package:/{}", i), [&finished](const ReadResult&) { ++finished; });
                one.decode = [&alive](std::span<const std::byte>)
                {
                    return alive.load();
                };
                reader.read(std::move(one));
            }
            std::this_thread::sleep_for(std::chrono::microseconds(100 * round));
            reader.update();
            before = finished;
        }
        CHECK(finished == before);
    }
}

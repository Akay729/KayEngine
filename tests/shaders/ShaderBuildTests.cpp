// SPDX-License-Identifier: MIT
// Checks the SPIR-V written by the kay-shaders build step without a GPU: header, version, entry points.

#include <cstddef>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/File.h"
#include "kay/core/Types.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled shader directory (defined in tests/CMakeLists.txt)"
#endif

namespace
{

constexpr kay::u32 kSpirvMagic = 0x0723'0203u;
constexpr kay::u32 kSpirvVersion1_6 = 0x0001'0600u;
constexpr std::size_t kHeaderWordCount = 5;
constexpr kay::u32 kOpEntryPoint = 15;
constexpr kay::u32 kExecutionModelVertex = 0;
constexpr kay::u32 kExecutionModelFragment = 4;

struct EntryPoint
{
    kay::u32 executionModel = 0;
    std::string name;
};

// Copies the bytes into 32-bit words: the byte buffer gives no alignment guarantee for direct word reads.
std::vector<kay::u32> toWords(const std::vector<std::byte>& bytes)
{
    std::vector<kay::u32> words(bytes.size() / sizeof(kay::u32));
    std::memcpy(words.data(), bytes.data(), words.size() * sizeof(kay::u32));
    return words;
}

// Collects every OpEntryPoint after the header; nullopt when the instruction stream is malformed.
std::optional<std::vector<EntryPoint>> findEntryPoints(std::span<const kay::u32> words)
{
    std::vector<EntryPoint> entryPoints;
    std::size_t offset = kHeaderWordCount;
    while (offset < words.size())
    {
        // First word of an instruction: word count in the high 16 bits, opcode in the low 16.
        const kay::u32 wordCount = words[offset] >> 16u;
        const kay::u32 opcode = words[offset] & 0xFFFFu;
        if (wordCount == 0 || wordCount > words.size() - offset)
        {
            return std::nullopt;
        }
        // OpEntryPoint operands: execution model, function id, then the nul-terminated name packed in words.
        if (opcode == kOpEntryPoint && wordCount >= 4)
        {
            const std::span<const kay::u32> nameWords = words.subspan(offset + 3, wordCount - 3u);
            const auto* nameBytes = reinterpret_cast<const char*>(nameWords.data());
            const std::string_view packed(nameBytes, nameWords.size_bytes());
            entryPoints.push_back({words[offset + 1], std::string(packed.substr(0, packed.find('\0')))});
        }
        offset += wordCount;
    }
    return entryPoints;
}

bool hasEntryPoint(const std::vector<EntryPoint>& entryPoints, kay::u32 executionModel, std::string_view name)
{
    for (const EntryPoint& entryPoint : entryPoints)
    {
        if (entryPoint.executionModel == executionModel && entryPoint.name == name)
        {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("Shaders: fullscreen.spv is SPIR-V 1.6 with the vsMain and psMain entry points")
{
    const std::optional<std::vector<std::byte>> bytes = kay::readBinaryFile(KAY_SHADER_DIR "/fullscreen.spv");
    REQUIRE(bytes.has_value());
    REQUIRE(bytes->size() >= kHeaderWordCount * sizeof(kay::u32));
    REQUIRE(bytes->size() % sizeof(kay::u32) == 0u);

    // A matching magic number also proves that the file uses this machine's byte order.
    const std::vector<kay::u32> words = toWords(*bytes);
    CHECK(words[0] == kSpirvMagic);
    CHECK(words[1] == kSpirvVersion1_6);
    CHECK(words[3] > 0u);  // id bound
    CHECK(words[4] == 0u); // reserved schema word

    // Pipelines look entry points up by name, so check the OpEntryPoint instructions themselves: with -g2
    // the names also appear in the debug info, where a plain byte search would find them too.
    const std::optional<std::vector<EntryPoint>> entryPoints = findEntryPoints(words);
    REQUIRE(entryPoints.has_value());
    CHECK(hasEntryPoint(*entryPoints, kExecutionModelVertex, "vsMain"));
    CHECK(hasEntryPoint(*entryPoints, kExecutionModelFragment, "psMain"));
}

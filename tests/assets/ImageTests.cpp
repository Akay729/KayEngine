// SPDX-License-Identifier: MIT
// Image loading and mipmaps, without a GPU. The files in tests/assets/data/ are made by make_test_images.py,
// in the same folder.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/Image.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"

#ifndef KAY_TEST_DATA_DIR
#    error "KAY_TEST_DATA_DIR must name the tests/ source directory (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::u32;
using kay::u8;
using kay::usize;
using kay::assets::ColorSpace;
using kay::assets::Image;
using kay::assets::ImageLoadOptions;
using kay::tests::ExpectedErrors;

[[nodiscard]] std::filesystem::path dataPath(const char* name)
{
    return std::filesystem::path(KAY_TEST_DATA_DIR) / "assets" / "data" / name;
}

// RGBA8 pixels from a list of channel values.
[[nodiscard]] std::vector<std::byte> rgba(std::initializer_list<u8> channels)
{
    std::vector<std::byte> bytes;
    bytes.reserve(channels.size());
    for (const u8 channel : channels)
    {
        bytes.push_back(static_cast<std::byte>(channel));
    }
    return bytes;
}

[[nodiscard]] std::vector<u32> channelsOf(std::span<const std::byte> pixels)
{
    std::vector<u32> values;
    values.reserve(pixels.size());
    for (const std::byte value : pixels)
    {
        values.push_back(std::to_integer<u32>(value));
    }
    return values;
}

// Every level follows the one before it in `pixels`, and its size matches its dimensions.
void checkLevelLayout(const Image& image)
{
    REQUIRE_FALSE(image.levels.empty());
    CHECK(image.levels.front().width == image.width);
    CHECK(image.levels.front().height == image.height);
    kay::u64 offset = 0;
    for (const kay::assets::ImageLevel& level : image.levels)
    {
        CHECK(level.offset == offset);
        CHECK(level.size == kay::u64{level.width} * level.height * kay::assets::kImageBytesPerPixel);
        offset += level.size;
    }
    CHECK(offset == image.pixels.size());
}

} // namespace

TEST_CASE("assets: a PNG decodes to the RGBA8 pixels written into it")
{
    ImageLoadOptions options;
    options.generateMips = false;
    const std::optional<Image> image = kay::assets::loadImage(dataPath("rgba_2x2.png"), options);
    REQUIRE(image.has_value());
    CHECK(image->width == 2u);
    CHECK(image->height == 2u);
    REQUIRE(image->levels.size() == 1u);
    checkLevelLayout(*image);
    const std::vector<u32> expected = {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 255, 255, 255, 255, 0};
    CHECK(channelsOf(image->levelPixels(0)) == expected);
}

TEST_CASE("assets: a JPEG decodes to opaque RGBA8 pixels")
{
    const std::optional<Image> image = kay::assets::loadImage(dataPath("orange_16x8.jpg"));
    REQUIRE(image.has_value());
    CHECK(image->width == 16u);
    CHECK(image->height == 8u);
    CHECK(image->levels.size() == 5u); // 16x8, 8x4, 4x2, 2x1, 1x1
    checkLevelLayout(*image);
    // A flat color survives the compression within a couple of steps: (200, 100, 50).
    const std::vector<u32> channels = channelsOf(image->levelPixels(0));
    const std::array<u32, 4> expected = {200, 100, 50, 255};
    for (usize i = 0; i < channels.size(); ++i)
    {
        const auto difference = std::abs(static_cast<int>(channels[i]) - static_cast<int>(expected[i % 4]));
        CHECK(difference <= 2);
    }
}

TEST_CASE("assets: sRGB mipmaps average in linear space")
{
    // Two black and two white pixels, opaque.
    const std::vector<std::byte> pixels =
        rgba({0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0, 0, 0, 255});

    const Image srgb = kay::assets::imageFromPixels(2, 2, pixels, "test: sRGB");
    REQUIRE(srgb.levels.size() == 2u);
    checkLevelLayout(srgb);
    CHECK(srgb.levels[1].width == 1u);
    CHECK(srgb.levels[1].height == 1u);
    // The linear average is 0.5, which is 188 in sRGB; averaging the encoded values would give 128.
    CHECK(channelsOf(srgb.levelPixels(1)) == std::vector<u32>{188, 188, 188, 255});

    ImageLoadOptions linearOptions;
    linearOptions.colorSpace = ColorSpace::Linear;
    const Image linear = kay::assets::imageFromPixels(2, 2, pixels, "test: linear", linearOptions);
    CHECK(channelsOf(linear.levelPixels(1)) == std::vector<u32>{128, 128, 128, 255});
}

TEST_CASE("assets: odd sides average every pixel they cover")
{
    // 3x1, linear: the 1x1 level averages all three pixels, alpha included.
    ImageLoadOptions options;
    options.colorSpace = ColorSpace::Linear;
    const Image image = kay::assets::imageFromPixels(
        3, 1, rgba({0, 30, 90, 0, 30, 60, 90, 30, 60, 90, 0, 90}), "test: 3x1", options);
    REQUIRE(image.levels.size() == 2u);
    checkLevelLayout(image);
    CHECK(channelsOf(image.levelPixels(1)) == std::vector<u32>{30, 60, 60, 40});
}

TEST_CASE("assets: mipLevelCount counts down to 1x1")
{
    CHECK(kay::assets::mipLevelCount(1, 1) == 1u);
    CHECK(kay::assets::mipLevelCount(2, 1) == 2u);
    CHECK(kay::assets::mipLevelCount(16, 8) == 5u);
    CHECK(kay::assets::mipLevelCount(1000, 3) == 10u);
    CHECK(kay::assets::mipLevelCount(1024, 1024) == 11u);
}

TEST_CASE("assets: an image larger than 1024 pixels keeps only the levels that fit")
{
    const std::vector<std::byte> pixels(usize{2048} * 4 * kay::assets::kImageBytesPerPixel, std::byte{0x80});
    {
        const ExpectedErrors expectedWarning;
        const Image withMips = kay::assets::imageFromPixels(2048, 4, pixels, "test: 2048x4");
        CHECK(withMips.width == 1024u);
        CHECK(withMips.height == 2u);
        CHECK(withMips.levels.size() == 11u); // 1024x2 down to 1x1
        checkLevelLayout(withMips);

        ImageLoadOptions options;
        options.generateMips = false;
        const Image single = kay::assets::imageFromPixels(2048, 4, pixels, "test: 2048x4", options);
        CHECK(single.width == 1024u);
        CHECK(single.height == 2u);
        CHECK(single.levels.size() == 1u);
        checkLevelLayout(single);
        // A flat image stays flat.
        CHECK(std::ranges::all_of(single.pixels, [](std::byte value) { return value == std::byte{0x80}; }));
    }
}

TEST_CASE("assets: a missing or corrupt file gives nullopt")
{
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::assets::loadImage(dataPath("does_not_exist.png")).has_value());

    // Not an image at all.
    const std::vector<std::byte> garbage = rgba({1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    CHECK_FALSE(kay::assets::decodeImage(garbage, "test: garbage").has_value());

    // A real PNG cut short.
    const std::optional<std::vector<std::byte>> png = kay::readBinaryFile(dataPath("rgba_2x2.png"));
    REQUIRE(png.has_value());
    const std::span<const std::byte> truncated = std::span(*png).first(png->size() / 2);
    CHECK_FALSE(kay::assets::decodeImage(truncated, "test: truncated").has_value());
}

// SPDX-License-Identifier: MIT
// Images in memory and their mipmaps, without a GPU.
#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/Image.h"
#include "kay/core/Types.h"

namespace
{

using kay::u32;
using kay::u8;
using kay::usize;
using kay::assets::ColorSpace;
using kay::assets::Image;
using kay::assets::ImageLoadOptions;
using kay::assets::PixelFormat;
using kay::tests::ExpectedErrors;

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

TEST_CASE("assets::limitSize: the levels that are too large go, whatever the format")
{
    for (const PixelFormat format :
         {PixelFormat::Rgba8, PixelFormat::Bc4, PixelFormat::Bc6h, PixelFormat::Bc7})
    {
        CAPTURE(kay::assets::toString(format));
        Image image;
        image.width = 40;
        image.height = 12;
        image.format = format;
        image.levels = kay::assets::imageLevels(format, 40, 12, 6);
        image.pixels.resize(static_cast<usize>(image.levels.back().offset + image.levels.back().size));
        for (usize i = 0; i < image.pixels.size(); ++i)
        {
            image.pixels[i] = static_cast<std::byte>(i * 13);
        }
        const Image whole = image;
        kay::assets::limitSize(image, 40);
        CHECK(image.levels.size() == 6);
        CHECK((image.pixels == whole.pixels));

        kay::assets::limitSize(image, 19); // 40, 20, then 10 x 3
        CHECK(image.width == 10);
        CHECK(image.height == 3);
        REQUIRE(image.levels.size() == 4);
        for (u32 level = 0; level < 4; ++level)
        {
            CAPTURE(level);
            CHECK(image.levels[level].width == whole.levels[level + 2].width);
            CHECK(std::ranges::equal(std::as_const(image).levelPixels(level),
                                     std::as_const(whole).levelPixels(level + 2)));
        }
        CHECK(image.pixels.size() == image.levels.back().offset + image.levels.back().size);

        // One stays in any case.
        kay::assets::limitSize(image, 0);
        CHECK(image.levels.size() == 1);
        CHECK(image.width == 1);
        CHECK(image.pixels.size() == kay::assets::pixelBytes(format, 1, 1));
    }
}

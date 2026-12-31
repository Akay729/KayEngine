// SPDX-License-Identifier: MIT
// import::loadImage and decodeImage: PNG and JPEG files into images, without a GPU. The files in
// tests/import/data/ are made by make_test_images.py, in the same folder.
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
#include "kay/import/ImageFile.h"

#ifndef KAY_TEST_DATA_DIR
#    error "KAY_TEST_DATA_DIR must name the tests/ source directory (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::u32;
using kay::u8;
using kay::usize;
using kay::assets::Image;
using kay::assets::ImageLoadOptions;
using kay::tests::ExpectedErrors;

[[nodiscard]] std::filesystem::path dataPath(const char* name)
{
    return std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" / name;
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

TEST_CASE("import: a PNG decodes to the RGBA8 pixels written into it")
{
    ImageLoadOptions options;
    options.generateMips = false;
    const std::optional<Image> image = kay::import::loadImage(dataPath("rgba_2x2.png"), options);
    REQUIRE(image.has_value());
    CHECK(image->width == 2u);
    CHECK(image->height == 2u);
    REQUIRE(image->levels.size() == 1u);
    checkLevelLayout(*image);
    const std::vector<u32> expected = {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 255, 255, 255, 255, 0};
    CHECK(channelsOf(image->levelPixels(0)) == expected);
}

TEST_CASE("import: a JPEG decodes to opaque RGBA8 pixels")
{
    const std::optional<Image> image = kay::import::loadImage(dataPath("orange_16x8.jpg"));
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

TEST_CASE("import::hasTransparency: a pixel with an alpha below 1, and not only an alpha channel")
{
    const auto isTransparent = [](const char* name)
    {
        CAPTURE(name);
        const std::optional<std::vector<std::byte>> file = kay::readBinaryFile(dataPath(name));
        REQUIRE(file.has_value());
        return kay::import::hasTransparency(*file, name);
    };
    CHECK(isTransparent("rgba_2x2.png"));
    CHECK_FALSE(isTransparent("opaque_rgba_2x1.png"));
    CHECK(isTransparent("transparent_red_2x1.png")); // without an alpha channel
    CHECK_FALSE(isTransparent("orange_16x8.jpg"));
    const std::vector<std::byte> garbage = rgba({1, 2, 3, 4, 5, 6, 7, 8});
    CHECK_FALSE(kay::import::hasTransparency(garbage, "test: garbage"));
}

TEST_CASE("import: a missing or corrupt file gives nullopt")
{
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::import::loadImage(dataPath("does_not_exist.png")).has_value());

    // Not an image at all.
    const std::vector<std::byte> garbage = rgba({1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    CHECK_FALSE(kay::import::decodeImage(garbage, "test: garbage").has_value());

    // A real PNG cut short.
    const std::optional<std::vector<std::byte>> png = kay::readBinaryFile(dataPath("rgba_2x2.png"));
    REQUIRE(png.has_value());
    const std::span<const std::byte> truncated = std::span(*png).first(png->size() / 2);
    CHECK_FALSE(kay::import::decodeImage(truncated, "test: truncated").has_value());
}

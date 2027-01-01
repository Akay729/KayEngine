// SPDX-License-Identifier: MIT
// The textures of the cooker (kay::import::buildTexture): how the mipmaps are averaged for each use, and what
// the compression loses, seen through the decoder of BlockDecoder.h.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "BlockDecoder.h"
#include "ScopedLogLevel.h"
#include "kay/assets/Image.h"
#include "kay/core/Hash.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/import/TextureBuilder.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::u8;
using kay::usize;
using kay::assets::ColorSpace;
using kay::assets::Image;
using kay::assets::PixelFormat;
using kay::import::TextureOptions;
using kay::import::TextureUse;
using kay::tests::BlockFormat;

using Pixel = std::array<u8, 4>;

constexpr std::array kUses = {TextureUse::Color, TextureUse::ColorAndAlpha, TextureUse::Data,
                              TextureUse::Normals, TextureUse::Mask};

// An image whose pixels `make(x, y)` gives, with level 0 alone.
template <typename Make>
[[nodiscard]] Image makeImage(u32 width, u32 height, const Make& make)
{
    std::vector<std::byte> pixels;
    pixels.reserve(usize{width} * height * 4);
    for (u32 y = 0; y < height; ++y)
    {
        for (u32 x = 0; x < width; ++x)
        {
            const Pixel pixel = make(x, y);
            for (const u8 channel : pixel)
            {
                pixels.push_back(std::byte{channel});
            }
        }
    }
    kay::assets::ImageLoadOptions options;
    options.generateMips = false;
    options.maxSize = std::numeric_limits<u32>::max();
    return kay::assets::imageFromPixels(width, height, std::move(pixels), "test", options);
}

[[nodiscard]] u8 toByte(f32 value)
{
    return static_cast<u8>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

// A soft wave with a little noise.
class Wave
{
public:
    [[nodiscard]] u8 operator()(f32 phase, f32 height = 0.35f)
    {
        const f32 noise = static_cast<f32>(m_random() % 5) - 2.0f;
        return toByte(0.5f + height * std::sin(phase) + noise / 255.0f);
    }

private:
    std::mt19937 m_random{7};
};

// As a photograph has them: the channels go up and down together, more or less.
[[nodiscard]] Image softImage(u32 width, u32 height)
{
    Wave wave;
    return makeImage(width, height,
                     [&wave](u32 x, u32 y)
                     {
                         const f32 phase = static_cast<f32>(x) * 0.11f + static_cast<f32>(y) * 0.04f;
                         return Pixel{wave(phase), wave(phase, 0.25f), wave(phase, 0.1f), wave(phase, 0.3f)};
                     });
}

// Two channels that have nothing to do with each other, such as the x and y of a normal map.
[[nodiscard]] Image twoWaves(u32 width, u32 height)
{
    Wave wave;
    return makeImage(
        width, height, [&wave](u32 x, u32 y)
        { return Pixel{wave(static_cast<f32>(x) * 0.11f), wave(static_cast<f32>(y) * 0.07f), 200, 255}; });
}

[[nodiscard]] Image build(Image source, const TextureOptions& options, kay::JobSystem* jobs = nullptr)
{
    const kay::tests::ScopedLogLevel quiet(kay::LogLevel::Warn); // not the lines of the large images
    std::optional<Image> image = kay::import::buildTexture(std::move(source), options, "test", jobs);
    REQUIRE(image.has_value());
    return std::move(*image);
}

[[nodiscard]] Image build(Image source, TextureUse use, bool compress)
{
    TextureOptions options;
    options.use = use;
    options.compress = compress;
    return build(std::move(source), options);
}

// The pixels of a level, whatever its format.
[[nodiscard]] std::vector<std::byte> decode(const Image& image, u32 level)
{
    const kay::assets::ImageLevel& size = image.levels[level];
    const std::span<const std::byte> pixels = image.levelPixels(level);
    switch (image.format)
    {
        case PixelFormat::Rgba8:
        case PixelFormat::Bc6h: // never made here
            break;
        case PixelFormat::Bc4:
            return kay::tests::decodeBlocks(BlockFormat::Bc4, size.width, size.height, pixels);
        case PixelFormat::Bc5:
            return kay::tests::decodeBlocks(BlockFormat::Bc5, size.width, size.height, pixels);
        case PixelFormat::Bc7:
            return kay::tests::decodeBlocks(BlockFormat::Bc7, size.width, size.height, pixels);
    }
    return {pixels.begin(), pixels.end()};
}

// How near two levels are, over the first `channels` of each pixel, in dB: 40 is a mean error of 2.5/255.
[[nodiscard]] f64 psnr(std::span<const std::byte> a, std::span<const std::byte> b, usize channels)
{
    REQUIRE(a.size() == b.size());
    f64 squared = 0.0;
    for (usize i = 0; i < a.size(); ++i)
    {
        const f64 difference = i % 4 < channels ? std::to_integer<int>(a[i]) - std::to_integer<int>(b[i]) : 0;
        squared += difference * difference;
    }
    const f64 mean = squared / (static_cast<f64>(a.size()) / 4.0 * static_cast<f64>(channels));
    return mean > 0.0 ? 10.0 * std::log10(255.0 * 255.0 / mean) : 100.0;
}

[[nodiscard]] Pixel pixelAt(std::span<const std::byte> pixels, usize index)
{
    Pixel pixel{};
    for (usize i = 0; i < 4; ++i)
    {
        pixel[i] = std::to_integer<u8>(pixels[index * 4 + i]);
    }
    return pixel;
}

void checkNear(const Pixel& actual, const Pixel& expected, int tolerance)
{
    for (usize i = 0; i < 4; ++i)
    {
        CAPTURE(i);
        CHECK(std::abs(int{actual[i]} - int{expected[i]}) <= tolerance);
    }
}

} // namespace

TEST_CASE("import::TextureUse: the names of the .meta files, and the color spaces")
{
    for (const TextureUse use : kUses)
    {
        CHECK((kay::import::textureUseFromText(kay::import::toString(use)) == use));
    }
    CHECK(kay::import::toString(TextureUse::ColorAndAlpha) == "colorAndAlpha");
    CHECK_FALSE(kay::import::textureUseFromText("Color").has_value());
    CHECK_FALSE(kay::import::textureUseFromText("").has_value());
    CHECK((kay::import::colorSpaceOf(TextureUse::Color) == ColorSpace::Srgb));
    CHECK((kay::import::colorSpaceOf(TextureUse::ColorAndAlpha) == ColorSpace::Srgb));
    CHECK((kay::import::colorSpaceOf(TextureUse::Data) == ColorSpace::Linear));
    CHECK((kay::import::colorSpaceOf(TextureUse::Normals) == ColorSpace::Linear));
    CHECK((kay::import::colorSpaceOf(TextureUse::Mask) == ColorSpace::Linear));
}

TEST_CASE("import::buildTexture: every level, compressed, is near to the one that is not")
{
    struct Expected
    {
        TextureUse use = TextureUse::Color;
        PixelFormat format = PixelFormat::Bc7;
        usize channels = 4;
    };
    const std::array<std::array<u32, 2>, 4> sizes = {{{128, 96}, {13, 7}, {1, 9}, {1, 1}}};
    for (const Expected& expected :
         {Expected{TextureUse::Color, PixelFormat::Bc7, 4},
          Expected{TextureUse::ColorAndAlpha, PixelFormat::Bc7, 4},
          Expected{TextureUse::Data, PixelFormat::Bc7, 4}, Expected{TextureUse::Normals, PixelFormat::Bc5, 2},
          Expected{TextureUse::Mask, PixelFormat::Bc4, 1}})
    {
        CAPTURE(kay::import::toString(expected.use));
        for (const auto& [width, height] : sizes)
        {
            CAPTURE(width);
            const auto source = [&, wide = width, high = height]
            {
                return expected.use == TextureUse::Normals ? twoWaves(wide, high) : softImage(wide, high);
            };
            const Image plain = build(source(), expected.use, false);
            const Image compressed = build(source(), expected.use, true);
            CHECK((plain.format == PixelFormat::Rgba8));
            CHECK((compressed.format == expected.format));
            CHECK((compressed.colorSpace == kay::import::colorSpaceOf(expected.use)));
            CHECK((plain.colorSpace == compressed.colorSpace));
            CHECK(compressed.width == width);
            CHECK(compressed.height == height);
            REQUIRE(compressed.levels.size() == kay::assets::mipLevelCount(width, height));
            REQUIRE(plain.levels.size() == compressed.levels.size());
            for (u32 level = 0; level < compressed.levels.size(); ++level)
            {
                CAPTURE(level);
                // The small levels have the whole wave in a few pixels, and the 8 values of a BC4 block are
                // far apart there.
                CHECK(psnr(decode(compressed, level), decode(plain, level), expected.channels) >
                      (level == 0 ? 40.0 : 32.0));
            }
        }
    }
}

TEST_CASE("import::buildTexture: each use has its own average")
{
    const auto checker = [](Pixel even, Pixel odd)
    {
        return makeImage(16, 16, [&](u32 x, u32 y) { return (x + y) % 2 == 0 ? even : odd; });
    };
    // The levels below the first are all one color: the average of the two.
    const auto checkLevels = [](const Image& image, const Pixel& expected)
    {
        REQUIRE(image.levels.size() == 5);
        for (u32 level = 1; level < image.levels.size(); ++level)
        {
            CAPTURE(level);
            const std::vector<std::byte> pixels = decode(image, level);
            for (usize i = 0; i < pixels.size() / 4; ++i)
            {
                checkNear(pixelAt(pixels, i), expected, 1);
            }
        }
    };
    SUBCASE("colors in linear space: half black and half white is 188")
    {
        checkLevels(build(checker({0, 0, 0, 255}, {255, 255, 255, 255}), TextureUse::Color, false),
                    {188, 188, 188, 255});
    }
    SUBCASE("numbers as they are")
    {
        checkLevels(build(checker({0, 10, 0, 0}, {255, 30, 0, 255}), TextureUse::Data, false),
                    {128, 20, 0, 128});
        checkLevels(build(checker({0, 0, 0, 255}, {255, 255, 255, 255}), TextureUse::Mask, false),
                    {128, 128, 128, 255});
    }
    SUBCASE("a color that is not seen does not count")
    {
        checkLevels(build(checker({255, 0, 0, 255}, {0, 255, 0, 0}), TextureUse::ColorAndAlpha, false),
                    {255, 0, 0, 128});
        // Without the alpha both do, and the texture is opaque from its first level.
        const Image opaque = build(checker({255, 0, 0, 255}, {0, 255, 0, 0}), TextureUse::Color, false);
        checkNear(pixelAt(opaque.levelPixels(0), 1), {0, 255, 0, 255}, 0);
        checkLevels(opaque, {188, 188, 0, 255});
    }
    SUBCASE("directions keep length 1")
    {
        // 45 degrees to the right and to the left: together, straight up. The average alone would be 0.7
        // long.
        checkLevels(build(checker({218, 128, 218, 255}, {37, 128, 218, 255}), TextureUse::Normals, false),
                    {128, 128, 255, 255});
        // Opposite: nothing is left of them, and the surface is taken for flat.
        checkLevels(build(checker({255, 128, 128, 255}, {0, 128, 128, 255}), TextureUse::Normals, false),
                    {128, 128, 255, 255});
    }
}

TEST_CASE("import::buildTexture: past a side of the image there is the other side")
{
    // A white column at the left: the last column of the next level sees it, because the image repeats.
    const Image image = build(makeImage(16, 16,
                                        [](u32 x, u32)
                                        {
                                            const u8 value = x == 0 ? 255 : 0;
                                            return Pixel{value, value, value, 255};
                                        }),
                              TextureUse::Data, false);
    const std::vector<std::byte> pixels = decode(image, 1);
    CHECK(pixelAt(pixels, 0)[0] > 50);
    CHECK(pixelAt(pixels, 7)[0] > 5);
    CHECK(pixelAt(pixels, 4)[0] == 0);
}

TEST_CASE("import::buildTexture: what a material cuts keeps its surface in every level")
{
    // Leaves: small spots on 30% of the image, which a plain average makes thinner and thinner.
    std::mt19937 random(11);
    const Image leaves = makeImage(256, 256,
                                   [&random](u32, u32)
                                   {
                                       const u8 alpha = random() % 10 < 3 ? 255 : 0;
                                       return Pixel{40, 120, 30, alpha};
                                   });
    const auto coverage = [](const Image& image, u32 level, u32 cutoff)
    {
        const std::vector<std::byte> pixels = decode(image, level);
        usize covered = 0;
        for (usize i = 3; i < pixels.size(); i += 4)
        {
            covered += usize{std::to_integer<u32>(pixels[i]) >= cutoff};
        }
        return static_cast<f64>(covered) / (static_cast<f64>(pixels.size()) / 4.0);
    };
    TextureOptions options;
    options.use = TextureUse::ColorAndAlpha;
    options.compress = false;
    const Image averaged = build(leaves, options);
    CHECK(coverage(averaged, 0, 128) == doctest::Approx(0.3).epsilon(0.02));
    CHECK(coverage(averaged, 3, 128) < 0.05);
    for (const f32 cutoff : {0.5f, 0.25f, 0.9f})
    {
        CAPTURE(cutoff);
        options.alphaCutoff = cutoff;
        const Image kept = build(leaves, options);
        const auto byte = static_cast<u32>(std::ceil(cutoff * 255.0f));
        const f64 wanted = coverage(kept, 0, byte);
        for (u32 level = 1; level <= 4; ++level) // down to 16x16, where a texel is 0.4%
        {
            CAPTURE(level);
            CHECK(std::abs(coverage(kept, level, byte) - wanted) < 0.05);
        }
    }
    // Compressed, the edge moves for a few texels.
    options.alphaCutoff = 0.5f;
    options.compress = true;
    const Image compressed = build(leaves, options);
    for (u32 level = 1; level <= 3; ++level)
    {
        CAPTURE(level);
        CHECK(std::abs(coverage(compressed, level, 128) - 0.3) < 0.08);
    }
}

TEST_CASE("import::buildTexture: an image that is too large is halved until it fits")
{
    const auto wide = []
    {
        return makeImage(4096, 6, [](u32 x, u32) { return Pixel{static_cast<u8>(x / 16), 128, 0, 255}; });
    };
    const Image compressed = build(wide(), TextureUse::Color, true);
    CHECK(compressed.width == kay::assets::kMaxCompressedImageSize);
    CHECK(compressed.height == 3);
    CHECK(compressed.levels.size() == 12);
    const Image plain = build(wide(), TextureUse::Color, false);
    CHECK(plain.width == kay::assets::kMaxImageSize);
    CHECK(plain.height == 1);
    CHECK(plain.levels.size() == 11);
    CHECK(pixelAt(plain.levelPixels(0), 512)[0] == doctest::Approx(128).epsilon(0.02));
}

TEST_CASE("import::buildTexture: without mipmaps there is the first level alone")
{
    const Image source = softImage(64, 32);
    TextureOptions options;
    options.use = TextureUse::Data;
    const Image all = build(source, options);
    options.mipmaps = false;
    const Image one = build(source, options);
    REQUIRE(one.levels.size() == 1u);
    CHECK(one.width == 64u);
    CHECK(one.pixels.size() == one.levels[0].size);
    CHECK(std::ranges::equal(one.levelPixels(0), all.levelPixels(0)));
}

TEST_CASE("import::buildTexture: the same texture with and without the threads")
{
    kay::JobSystemDesc jobsDesc;
    jobsDesc.threadCount = 4;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(jobsDesc);
    REQUIRE(jobs.has_value());
    for (const TextureUse use : kUses)
    {
        CAPTURE(kay::import::toString(use));
        TextureOptions options;
        options.use = use;
        options.alphaCutoff = 0.5f;
        CHECK(
            (build(softImage(150, 90), options, &*jobs).pixels == build(softImage(150, 90), options).pixels));
    }
}

TEST_CASE("import::buildTexture: with the reduction the file is smaller, and still looks like the image")
{
    const Image plain = build(softImage(128, 128), TextureUse::Color, false);
    TextureOptions options;
    options.use = TextureUse::Color;
    usize previous = std::numeric_limits<usize>::max();
    for (const f32 reduction : {0.0f, 1.0f})
    {
        CAPTURE(reduction);
        options.reduction = reduction;
        const Image image = build(softImage(128, 128), options);
        const std::optional<std::vector<std::byte>> file = kay::import::writeKtx2(image, kay::Hash128{});
        REQUIRE(file.has_value());
        CHECK(file->size() < previous);
        previous = file->size();
        CHECK(psnr(decode(image, 0), decode(plain, 0), 4) > 28.0);
    }
}

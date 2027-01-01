// SPDX-License-Identifier: MIT
#include "kay/import/Ktx2Writer.h"

#include <array>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "kay/assets/Ktx2.h"
#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/io/Compression.h"

namespace kay::import
{
namespace
{

using assets::ColorSpace;
using assets::PixelFormat;

// The basic data format descriptor (Khronos Data Format Specification 1.3): what the numbers of `image` mean,
// for the tools that do not know its VkFormat.
struct Sample
{
    u32 bitOffset = 0;
    u32 bitLength = 0;
    u32 channel = 0;
    u32 upper = 0; // the stored value that means 1
};

[[nodiscard]] std::vector<u32> dataFormatDescriptor(PixelFormat format, ColorSpace colorSpace)
{
    constexpr u32 kAllBits = 0xFFFF'FFFFu;
    constexpr u32 kLinearAlpha = 0x10; // the qualifier of a channel that stays linear in an sRGB format
    constexpr u32 kAlphaChannel = 15;
    constexpr u32 kFloatChannel = 0x80; // the qualifier of a channel that holds floating-point numbers
    constexpr u32 kFloatOne = 0x3F80'0000;
    const bool srgb = colorSpace == ColorSpace::Srgb;
    u32 colorModel = 0;
    u32 blockSize = 4;
    std::vector<Sample> samples;
    switch (format)
    {
        case PixelFormat::Rgba8:
            colorModel = 1; // KHR_DF_MODEL_RGBSDA
            blockSize = 1;
            samples = {{0, 8, 0, 255},
                       {8, 8, 1, 255},
                       {16, 8, 2, 255},
                       {24, 8, kAlphaChannel | (srgb ? kLinearAlpha : 0u), 255}};
            break;
        case PixelFormat::Bc4:
            colorModel = 131; // KHR_DF_MODEL_BC4
            samples = {{0, 64, 0, kAllBits}};
            break;
        case PixelFormat::Bc5:
            colorModel = 132; // KHR_DF_MODEL_BC5
            samples = {{0, 64, 0, kAllBits}, {64, 64, 1, kAllBits}};
            break;
        case PixelFormat::Bc6h:
            colorModel = 133; // KHR_DF_MODEL_BC6H
            samples = {{0, 128, kFloatChannel, kFloatOne}};
            break;
        case PixelFormat::Bc7:
            colorModel = 134; // KHR_DF_MODEL_BC7
            samples = {{0, 128, 0, kAllBits}};
            break;
    }
    constexpr u32 kVersion = 2;
    constexpr u32 kPrimariesBt709 = 1;
    const u32 transfer = srgb ? 2 : 1;
    const auto blockBytes = static_cast<u32>(assets::pixelBytes(format, blockSize, blockSize));
    const u32 descriptorBytes = 24 + 16 * static_cast<u32>(samples.size());
    std::vector<u32> words = {
        4 + descriptorBytes, // of all the words, this one too
        0,                   // Khronos, basic descriptor
        kVersion | descriptorBytes << 16,
        colorModel | kPrimariesBt709 << 8 | transfer << 16,
        (blockSize - 1) | (blockSize - 1) << 8,
        blockBytes,
        0,
    };
    for (const Sample& sample : samples)
    {
        words.push_back(sample.bitOffset | (sample.bitLength - 1) << 16 | sample.channel << 24);
        words.push_back(0); // it is in the corner of the block
        words.push_back(0); // the value that means 0
        words.push_back(sample.upper);
    }
    return words;
}

// The file, written from its start.
class Bytes
{
public:
    [[nodiscard]] u32 size() const { return static_cast<u32>(m_bytes.size()); }
    void add(std::span<const std::byte> bytes) { m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end()); }
    void align() { m_bytes.resize((m_bytes.size() + 3) / 4 * 4); }
    template <typename T>
        requires std::is_trivially_copyable_v<T>
    void set(usize offset, const T& value)
    {
        KAY_ASSERT(offset + sizeof(T) <= m_bytes.size());
        std::memcpy(m_bytes.data() + offset, &value, sizeof(T));
    }
    void set(usize offset, std::string_view text)
    {
        KAY_ASSERT(offset + text.size() <= m_bytes.size());
        std::memcpy(m_bytes.data() + offset, text.data(), text.size());
    }
    void resize(usize size) { m_bytes.resize(size); }
    [[nodiscard]] std::vector<std::byte>& all() { return m_bytes; }

private:
    std::vector<std::byte> m_bytes;
};

// An entry of the key/value data. Returns where its value starts.
[[nodiscard]] usize addEntry(Bytes& file, std::string_view key, std::string_view value)
{
    const auto length = static_cast<u32>(key.size() + 1 + value.size());
    file.add(std::as_bytes(std::span(&length, 1)));
    file.add(std::as_bytes(std::span(key)));
    const char zero = '\0';
    file.add(std::as_bytes(std::span(&zero, 1)));
    const usize start = file.size();
    file.add(std::as_bytes(std::span(value)));
    file.align();
    return start;
}

} // namespace

std::optional<std::vector<std::byte>> writeKtx2(const assets::Image& image, const Hash128& key)
{
    KAY_PROFILE_ZONE("Write KTX2");
    KAY_ASSERT(!image.levels.empty());
    assets::Ktx2Header header;
    header.vkFormat = assets::ktx2Format(image.format, image.colorSpace);
    header.pixelWidth = image.width;
    header.pixelHeight = image.height;
    header.levelCount = static_cast<u32>(image.levels.size());
    std::vector<assets::Ktx2Level> levels(image.levels.size());

    Bytes file;
    file.resize(sizeof(header) + levels.size() * sizeof(assets::Ktx2Level)); // filled below
    const std::vector<u32> descriptor = dataFormatDescriptor(image.format, image.colorSpace);
    header.dfdByteOffset = file.size();
    file.add(std::as_bytes(std::span(descriptor)));
    header.dfdByteLength = file.size() - header.dfdByteOffset;

    // In the order of their names, as the format wants.
    header.kvdByteOffset = file.size();
    static_cast<void>(addEntry(file, "KTXwriter", std::string_view("KayEngine kay-cook\0", 19)));
    const usize hashStart = addEntry(file, assets::kKtx2HashKey, toString(Hash128{}));
    static_cast<void>(addEntry(file, assets::kKtx2SourceKey, toString(key)));
    header.kvdByteLength = file.size() - header.kvdByteOffset;

    // From the smallest level, so that who reads a file as it arrives has something to show at once.
    for (u32 level = header.levelCount; level-- > 0;)
    {
        const std::span<const std::byte> pixels = image.levelPixels(level);
        const std::optional<std::vector<std::byte>> compressed = io::compress(pixels);
        if (!compressed)
        {
            return std::nullopt; // logged
        }
        levels[level] = {file.all().size(), compressed->size(), pixels.size()};
        file.add(*compressed);
    }
    file.set(0, header);
    for (usize level = 0; level < levels.size(); ++level)
    {
        file.set(sizeof(header) + level * sizeof(assets::Ktx2Level), levels[level]);
    }
    const std::span<const std::byte> all(file.all());
    file.set(hashStart, toString(assets::ktx2ContentHash(all, all.subspan(hashStart, 32))));
    return std::move(file.all());
}

} // namespace kay::import

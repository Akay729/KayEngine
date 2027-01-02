// SPDX-License-Identifier: MIT
// Which mip levels of the textures stay on the GPU, when they come from files that can be read in part: it
// decides, and who owns the files and the textures does (game::TextureStreamer).
#pragma once

#include <span>
#include <vector>

#include "kay/assets/Image.h"
#include "kay/core/Types.h"

namespace kay::render
{

// A texture as its file has it, with all its levels.
struct StreamedTextureDesc
{
    u32 width = 0;
    u32 height = 0;
    u32 levelCount = 0;
    assets::PixelFormat format = assets::PixelFormat::Rgba8;
    // The largest level that is always there, which who loads the scene has put on the GPU: a texture is
    // never without an image. All the smaller ones come with it.
    u32 tail = 0;
};

// What a level takes on the GPU together with all the smaller ones, which always come with it.
[[nodiscard]] u64 streamedBytes(const StreamedTextureDesc& texture, u32 level);

struct TextureLimits
{
    u64 budgetBytes = 0;
    // No level with a longer side is loaded, but for the tails (RenderSettings::textureMaxSize).
    u32 maxSide = 0;
    // How many bytes may be on their way at once: more would hold the memory of the old textures and of the
    // new ones together for longer. One texture always can.
    u64 maxLoadingBytes = 32 * 1024 * 1024;
};

// The load of a texture from another level on, for who owns the files.
struct TextureChange
{
    u32 texture = 0;
    u32 level = 0; // the largest it will have

    [[nodiscard]] bool operator==(const TextureChange& other) const = default;
};

// How a load has ended.
enum class TextureLoad : u8
{
    Done,       // the GPU uses the new texture
    Unreadable, // the file is damaged: the texture stays as it is until replace
    NoMemory,   // the GPU has no room for it, and the one before stays: nothing grows for a while
};

// For logs, the debug UI and the tests.
struct TextureResidencyStats
{
    u32 textures = 0;
    u32 loading = 0;
    // Textures that have less than the image needs: because of the budget, or because they are on their way.
    u32 blurred = 0;
    // Levels that the budget takes away from all that is seen; 0 when there is room for everything.
    u32 bias = 0;
    u64 residentBytes = 0; // on the GPU
    u64 wantedBytes = 0;   // that what is seen or near would take without a budget
    u64 budgetBytes = 0;
};

// Every so often who draws tells, for each texture, how large it is on the screen (want), then asks what to
// load (plan):
//
//     const u32 texture = residency.add(desc);
//     ...
//     residency.want(texture, 700.0f, true); // for each object that uses it
//     for (const TextureChange& change : residency.plan(limits, seconds)) { ... read the file ... }
//     ... and when the new texture is in use:
//     residency.finished(texture, TextureLoad::Done);
//
// - A texture gets the level that has a texel for each pixel, or the next larger one.
// - What is seen comes first, then what is near but out of sight, so that turning around finds it ready.
// - Nothing is taken away while there is room. Past the budget the levels that are not needed any more go,
//   from those that have not been for longest; if it is not enough, what is not seen, and at last everything
//   loses the same number of levels, so that no surface is much more blurred than the one beside it.
//
// It never waits, and it knows nothing of the GPU.
class TextureResidency
{
public:
    // How long a texture keeps the level that it needed a moment ago, when it needs a smaller one: a camera
    // that moves back and forth does not load the same files over and over.
    static constexpr f64 kHoldSeconds = 2.0;
    // How long nothing grows after TextureLoad::NoMemory.
    static constexpr f64 kFailurePause = 10.0;

    // The number of the texture, from 0 up. Its tail is on the GPU, or on its way there.
    [[nodiscard]] u32 add(const StreamedTextureDesc& texture);
    // Its file is another: what is on the GPU now is the new tail. Not while it is loading.
    void replace(u32 texture, const StreamedTextureDesc& desc);
    [[nodiscard]] u32 count() const { return static_cast<u32>(m_textures.size()); }

    // An object with the texture would show all of it in a square of `side` pixels, if it faced the camera
    // where it is nearest. `seen`: the camera sees it. Any number of times between two plans: the largest
    // counts.
    void want(u32 texture, f32 side, bool seen);
    // What to load now, the most urgent first, at the time `seconds`: the textures named are loading until
    // `finished`. Everything that was not wanted since the last plan is not needed. Valid until the next
    // call.
    [[nodiscard]] std::span<const TextureChange> plan(const TextureLimits& limits, f64 seconds);
    // The load of a texture is over.
    void finished(u32 texture, TextureLoad result);

    // The largest level on the GPU, and the one it is loading, or the same.
    [[nodiscard]] u32 residentLevel(u32 texture) const;
    [[nodiscard]] u32 loadingLevel(u32 texture) const;
    // Of the last plan, but for what has finished since.
    [[nodiscard]] TextureResidencyStats stats() const;
    // What the textures take on the GPU, counting for those that are loading the larger of the two.
    [[nodiscard]] u64 committedBytes() const { return m_committedBytes; }

private:
    struct Texture
    {
        StreamedTextureDesc desc;
        u32 resident = 0;
        u32 loading = 0; // `resident` when it is not
        // Since the last plan.
        f32 side = 0.0f;
        bool seen = false;
        // The level it needs, held for kHoldSeconds after it needs a smaller one, and when it last needed it.
        u32 needed = 0;
        f64 neededTime = kNever;
        f64 seenTime = kNever;
        // When it last needed all that is resident.
        f64 usedTime = kNever;
        // What plan has decided that it should have.
        u32 target = 0;
        bool isUnreadable = false; // until replace
    };
    static constexpr f64 kNever = -1e30;

    [[nodiscard]] static bool isLoading(const Texture& texture)
    {
        return texture.loading != texture.resident;
    }
    [[nodiscard]] bool isSeen(const Texture& texture) const
    {
        return m_seconds - texture.seenTime <= kHoldSeconds;
    }
    // From what want has said to the levels needed.
    void updateNeeds(u32 maxSide);
    // Writes the targets: the levels needed, less what the budget takes away. Returns their bytes.
    [[nodiscard]] u64 fitNeeds(u64 budget);
    // Makes the targets of the textures that are `seen`, or not, `bias` levels smaller. Returns the bytes of
    // all the targets.
    u64 applyBias(bool seen, u32 bias);
    // Leaves on the GPU the levels that are not needed any more, as long as there is room.
    void keepUnneeded(u32 maxSide, u64 room);
    void chooseChanges(const TextureLimits& limits);

    std::vector<Texture> m_textures;
    std::vector<TextureChange> m_changes;
    std::vector<u32> m_order; // working memory
    u64 m_committedBytes = 0;
    u64 m_loadingBytes = 0;
    f64 m_seconds = 0.0;
    f64 m_failedTime = kNever;
    u32 m_loadingCount = 0;
    u32 m_bias = 0;
    u64 m_wantedBytes = 0;
    u64 m_budgetBytes = 0;
};

} // namespace kay::render

// SPDX-License-Identifier: MIT
#include "kay/bake/LevelBaker.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <utility>
#include <vector>

#include "kay/assets/Image.h"
#include "kay/assets/SceneAsset.h"
#include "kay/bake/Bc6hEncoder.h"
#include "kay/bake/Denoiser.h"
#include "kay/bake/LightmapAtlas.h"
#include "kay/bake/LightmapFilter.h"
#include "kay/bake/LightmapGBuffer.h"
#include "kay/bake/LightmapImage.h"
#include "kay/bake/LightmapSeams.h"
#include "kay/core/Assert.h"
#include "kay/core/Hash.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/import/TextureBuilder.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Level.h"

namespace kay::bake
{
namespace
{

// How many rays the GPU does in the time of a step, from how long it takes for those before.
class StepSize
{
public:
    explicit StepSize(f64 seconds) : m_seconds(seconds) {}

    [[nodiscard]] u32 rays() const { return m_rays; }
    void onDone(u32 rays, f64 seconds)
    {
        if (rays < m_rays / 2)
        {
            return; // the last ones: waiting for them counts more than they do
        }
        const f64 wanted = rays * m_seconds / std::max(seconds, 1e-6);
        // Not all at once: one step can be slow because of another program.
        m_rays = std::clamp(static_cast<u32>(std::min<f64>(wanted, kMost)), m_rays / 2, m_rays * 2);
        m_rays = std::clamp(m_rays, kFewest, kMost);
    }

private:
    static constexpr u32 kFewest = 1u << 14u;
    // At the beginning: 30 ms on the slowest GPU that was measured, a Radeon that emulates the ray queries.
    static constexpr u32 kFirst = 1u << 18u;
    static constexpr u32 kMost = 1u << 27u;

    f64 m_seconds;
    u32 m_rays = kFirst;
};

// An image with one level, made of `pixels`.
[[nodiscard]] assets::Image pageImage(const LightmapImage& page, assets::PixelFormat format,
                                      std::vector<std::byte> pixels)
{
    assets::Image image;
    image.width = page.width;
    image.height = page.height;
    image.format = format;
    image.colorSpace = assets::ColorSpace::Linear;
    image.levels = assets::imageLevels(format, page.width, page.height, 1);
    image.pixels = std::move(pixels);
    KAY_ASSERT(image.pixels.size() == image.levels[0].size);
    return image;
}

// The directions as the numbers of an RGBA8 image: -1 is 0, and 1 is 255.
[[nodiscard]] std::vector<std::byte> directionPixels(std::span<const math::Vec3> directions)
{
    std::vector<std::byte> pixels;
    pixels.reserve(directions.size() * 4);
    for (const math::Vec3& direction : directions)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            const f32 value = std::clamp(direction[axis] * 0.5f + 0.5f, 0.0f, 1.0f);
            pixels.push_back(static_cast<std::byte>(std::lround(value * 255.0f)));
        }
        pixels.push_back(std::byte{255});
    }
    return pixels;
}

// The KTX2 file of a page, whose key is the hash of its pixels: kay-cook does not write again one that has
// not changed.
[[nodiscard]] std::optional<std::vector<std::byte>> toFile(const assets::Image& image)
{
    return import::writeKtx2(image, hash128(image.pixels));
}

// The objects that have a region of the atlas, from the lowest id.
[[nodiscard]] std::vector<import::BakedPlace>
bakedPlaces(const scene::Level& level, const assets::SceneAsset& asset, const LightmapAtlas& atlas)
{
    std::map<u32, Hash128> layouts; // by mesh
    std::vector<import::BakedPlace> places;
    for (usize node = 0; node < atlas.regions.size(); ++node)
    {
        const LightmapRegion& region = atlas.regions[node];
        if (!region.isValid())
        {
            continue;
        }
        const u32 mesh = asset.nodes[node].mesh;
        const auto [layout, isNew] = layouts.try_emplace(mesh);
        if (isNew)
        {
            layout->second = import::lightmapLayoutHash(asset.meshes[mesh]);
        }
        places.push_back(
            {{level.nodes[node].id, region.page, region.x, region.y, region.width, region.height},
             layout->second});
    }
    std::ranges::sort(places, {}, [](const import::BakedPlace& baked) { return baked.place.node; });
    return places;
}

} // namespace

struct LevelBaker::Impl
{
    rhi::Device& device;
    JobSystem& jobs;
    u32 samples;
    f32 texelSize; // meters
    LightmapAtlas atlas;
    LightmapGBuffer gBuffer;
    std::vector<std::vector<LightmapSeam>> seams; // a list for each page
    PathTracer tracer;
    Denoiser denoiser;
    Bc6hEncoder encoder;
    import::BakedLightmaps result;
    StepSize lampStep;   // of the rays toward the lamps alone
    StepSize bounceStep; // of the others
    bool pageBegun = false;
    u64 texelsDone = 0; // of the pages that have finished

    [[nodiscard]] u32 page() const { return static_cast<u32>(result.pages.size()); }

    [[nodiscard]] std::span<const LightmapTexel> pageTexels() const
    {
        const LightmapPageTexels& range = gBuffer.pages[page()];
        return std::span(gBuffer.texels).subspan(range.first, range.count);
    }

    [[nodiscard]] bool finishPage();
};

// From the samples of the path tracer to the two files of the page.
bool LevelBaker::Impl::finishPage()
{
    KAY_PROFILE_ZONE("Finish lightmap page");
    const std::span<const LightmapTexel> texels = pageTexels();
    const std::optional<std::vector<TexelLight>> light = tracer.readLight();
    if (!light)
    {
        return false; // logged
    }
    LightmapImage image = buildLightmapImage(atlas.pages[page()], texels, *light);
    const LightmapFilter filter(atlas.pages[page()], texels, texelSize, &jobs);
    filter.spreadFireflies(image);
    if (!denoiser.denoise(image))
    {
        return false; // logged
    }
    filter.smooth(image);
    addDirectLight(image, texels, *light);
    filter.lightDarkCharts(image);
    fillLightmap(image);
    closeLightmapSeams(image, seams[page()]);

    std::optional<Bc6hImage> compressed = encoder.encode(image.light, image.width, image.height);
    import::TextureOptions options;
    options.use = import::TextureUse::Data;
    options.mipmaps = false; // two texels side by side can be of two objects
    const std::optional<assets::Image> directions =
        import::buildTexture(pageImage(image, assets::PixelFormat::Rgba8, directionPixels(image.direction)),
                             options, std::format("the directions of page {}", page()), &jobs);
    if (!compressed || !directions)
    {
        return false; // logged
    }
    std::optional<std::vector<std::byte>> lightFile =
        toFile(pageImage(image, assets::PixelFormat::Bc6h, std::move(compressed->blocks)));
    std::optional<std::vector<std::byte>> directionFile = toFile(*directions);
    if (!lightFile || !directionFile)
    {
        return false; // logged
    }
    texelsDone += texels.size();
    result.pages.push_back({image.width, image.height, std::move(*lightFile), std::move(*directionFile)});
    return true;
}

LevelBaker::LevelBaker(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
LevelBaker::~LevelBaker() = default;
LevelBaker::LevelBaker(LevelBaker&& other) noexcept = default;
LevelBaker& LevelBaker::operator=(LevelBaker&& other) noexcept = default;

std::optional<LevelBaker> LevelBaker::create(rhi::Device& device, const render::GpuAssets& assets,
                                             u32 firstMesh, const scene::Level& level,
                                             const assets::SceneAsset& asset, const LevelBakerDesc& desc,
                                             JobSystem& jobs)
{
    KAY_PROFILE_ZONE("Create level baker");
    KAY_ASSERT_MSG(desc.samples > 0, "LevelBaker: a texel needs a sample at least");
    std::optional<LightmapAtlas> atlas = buildLightmapAtlas(level, asset);
    if (!atlas)
    {
        return std::nullopt; // logged
    }
    if (atlas->pages.empty())
    {
        logError("There is nothing to light: no object of the level has a lightmap");
        return std::nullopt;
    }
    PathTracerDesc tracerDesc;
    tracerDesc.shader = desc.pathTracer;
    tracerDesc.settings = desc.light;
    std::optional<PathTracer> tracer =
        PathTracer::create(device, tracerDesc, assets, stillScene(level, asset, firstMesh));
    std::optional<Denoiser> denoiser = tracer ? Denoiser::create() : std::nullopt;
    std::optional<Bc6hEncoder> encoder = denoiser ? Bc6hEncoder::create(device, desc.encoder) : std::nullopt;
    if (!encoder)
    {
        return std::nullopt; // the one that failed has logged why
    }
    LightmapGBuffer gBuffer = buildLightmapGBuffer(*atlas, asset, &jobs);
    std::vector<std::vector<LightmapSeam>> seams = findLightmapSeams(*atlas, asset);
    import::BakedLightmaps result;
    result.places = bakedPlaces(level, asset, *atlas);
    return LevelBaker(std::unique_ptr<Impl>(new Impl{
        device, jobs, desc.samples, 1.0f / level.lightmaps.texelsPerMeter, std::move(*atlas),
        std::move(gBuffer), std::move(seams), std::move(*tracer), std::move(*denoiser), std::move(*encoder),
        std::move(result), StepSize(desc.stepSeconds), StepSize(desc.stepSeconds)}));
}

bool LevelBaker::isDone() const
{
    return m_impl->page() == m_impl->atlas.pages.size();
}

bool LevelBaker::step()
{
    Impl& impl = *m_impl;
    if (isDone())
    {
        return true;
    }
    if (!std::exchange(impl.pageBegun, true) && !impl.tracer.begin(impl.pageTexels()))
    {
        return false; // logged
    }
    if (!impl.tracer.isDone(impl.samples))
    {
        // Those toward the lamps, which come first, take another time.
        StepSize& size = impl.tracer.isDone(0) ? impl.bounceStep : impl.lampStep;
        u32 rays = 0;
        const Stopwatch stopwatch;
        if (!impl.device.submitImmediate([&](rhi::CommandList& commands)
                                         { rays = impl.tracer.record(commands, impl.samples, size.rays()); }))
        {
            return false; // logged
        }
        size.onDone(rays, stopwatch.elapsedSeconds());
        return true;
    }
    impl.pageBegun = false;
    return impl.finishPage();
}

LevelBakerProgress LevelBaker::progress() const
{
    const Impl& impl = *m_impl;
    LevelBakerProgress progress;
    progress.page = impl.page();
    progress.pageCount = static_cast<u32>(impl.atlas.pages.size());
    progress.objects = static_cast<u32>(impl.result.places.size());
    progress.texels = static_cast<u32>(impl.gBuffer.texels.size());
    f64 texels = static_cast<f64>(impl.texelsDone);
    if (impl.pageBegun)
    {
        texels += static_cast<f64>(impl.pageTexels().size()) * impl.tracer.samplesDone() / impl.samples;
    }
    progress.done = static_cast<f32>(texels / std::max<f64>(progress.texels, 1.0));
    return progress;
}

import::BakedLightmaps LevelBaker::takeResult()
{
    KAY_ASSERT_MSG(isDone(), "LevelBaker::takeResult: there are still pages to compute");
    return std::move(m_impl->result);
}

} // namespace kay::bake

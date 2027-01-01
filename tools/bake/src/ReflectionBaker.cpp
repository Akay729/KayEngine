// SPDX-License-Identifier: MIT
#include "kay/bake/ReflectionBaker.h"

#include <format>
#include <utility>

#include "kay/assets/Image.h"
#include "kay/assets/Ktx2.h"
#include "kay/assets/Lightmaps.h"
#include "kay/bake/Bc6hEncoder.h"
#include "kay/bake/ReflectionCapture.h"
#include "kay/bake/ReflectionFilter.h"
#include "kay/core/Assert.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Profile.h"
#include "kay/game/LevelLight.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/math/Bounds.h"
#include "kay/math/Cubemap.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelReflections.h"

namespace kay::bake
{
namespace
{

// The lightmaps of `light` on the GPU, as the game gets them from its files. False after logging why.
[[nodiscard]] bool loadLightmaps(const import::BakedLightmaps& light, render::GpuLightmaps& lightmaps)
{
    assets::Lightmaps table;
    for (const import::BakedPage& page : light.pages)
    {
        table.pages.push_back({page.width, page.height, createGuid(), createGuid()}); // of no file
    }
    for (const import::BakedPlace& place : light.places)
    {
        table.places.push_back(place.place);
    }
    const u32 loading = lightmaps.begin(table);
    for (u32 i = 0; i < light.pages.size(); ++i)
    {
        for (const render::LightmapImage which :
             {render::LightmapImage::Light, render::LightmapImage::Direction})
        {
            const import::BakedPage& page = light.pages[i];
            std::optional<assets::Image> image =
                assets::readKtx2(which == render::LightmapImage::Light ? page.light : page.direction,
                                 std::format("page {}", i));
            lightmaps.setImage(loading, i, which,
                               image ? std::make_shared<const assets::Image>(std::move(*image)) : nullptr);
        }
    }
    lightmaps.waitForUploads();
    return !lightmaps.isEmpty();
}

[[nodiscard]] render::RenderView viewOf(const StillScene& still, const math::Vec3& sky)
{
    render::RenderView view;
    view.background = sky;
    view.lights = still.lights;
    for (const StillInstance& source : still.instances)
    {
        render::RenderInstance& instance = view.instances.emplace_back();
        instance.mesh = source.mesh;
        instance.world = source.world;
        instance.lightmap = source.node;
    }
    return view;
}

} // namespace

struct ReflectionBaker::Impl
{
    render::GpuLightmaps lightmaps;
    render::RenderView view;
    ReflectionCapture capture;
    ReflectionFilter filter;
    std::vector<assets::ReflectionProbe> places;
    std::vector<import::BakedReflection> result;
};

ReflectionBaker::ReflectionBaker(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
ReflectionBaker::~ReflectionBaker() = default;
ReflectionBaker::ReflectionBaker(ReflectionBaker&& other) noexcept = default;
ReflectionBaker& ReflectionBaker::operator=(ReflectionBaker&& other) noexcept = default;

std::optional<ReflectionBaker> ReflectionBaker::create(rhi::Device& device, const render::GpuAssets& assets,
                                                       const StillScene& still, const math::Aabb& bounds,
                                                       const scene::Level& level,
                                                       const import::BakedLightmaps& light,
                                                       const ReflectionBakerDesc& desc)
{
    KAY_PROFILE_ZONE("Create reflection baker");
    std::optional<std::vector<assets::ReflectionProbe>> places =
        scene::reflectionPlaces(level, bounds, light.probes);
    render::GpuLightmaps lightmaps(device);
    if (!places || !loadLightmaps(light, lightmaps))
    {
        return std::nullopt; // logged
    }
    std::optional<ReflectionCapture> capture =
        ReflectionCapture::create(device, assets, desc.shaderFolder, desc.light.emissiveScale);
    std::optional<ReflectionFilter> filter =
        capture ? ReflectionFilter::create(device, desc.filter) : std::nullopt;
    if (!filter)
    {
        return std::nullopt; // logged
    }
    render::RenderView view = viewOf(still, desc.light.sky);
    game::lightInstances(view, assets, lightmaps, light.probes);
    return ReflectionBaker(std::unique_ptr<Impl>(new Impl{std::move(lightmaps),
                                                          std::move(view),
                                                          std::move(*capture),
                                                          std::move(*filter),
                                                          std::move(*places),
                                                          {}}));
}

u32 ReflectionBaker::doneCount() const
{
    return static_cast<u32>(m_impl->result.size());
}

bool ReflectionBaker::isDone() const
{
    return m_impl->result.size() == m_impl->places.size();
}

bool ReflectionBaker::step(Bc6hEncoder& encoder)
{
    Impl& impl = *m_impl;
    if (isDone())
    {
        return true;
    }
    KAY_PROFILE_ZONE("Bake reflection probe");
    import::BakedReflection baked;
    baked.probe = impl.places[impl.result.size()];
    const u32 side = baked.probe.side;
    const std::optional<std::vector<math::Vec3>> picture =
        impl.capture.draw(impl.view, impl.lightmaps, baked.probe.position, side);
    const std::optional<std::vector<std::vector<math::Vec3>>> levels =
        picture ? impl.filter.levels(*picture, side) : std::nullopt;
    if (!levels)
    {
        return false; // logged
    }
    baked.probe.luminance = meanLuminance(*picture, side);

    assets::Image image;
    image.width = side;
    image.height = side * math::kCubeFaceCount;
    image.format = assets::PixelFormat::Bc6h;
    image.colorSpace = assets::ColorSpace::Linear;
    image.levels =
        assets::imageLevels(image.format, image.width, image.height, static_cast<u32>(levels->size()));
    for (u32 level = 0; level < levels->size(); ++level)
    {
        const std::optional<Bc6hImage> compressed =
            encoder.encode((*levels)[level], image.levels[level].width, image.levels[level].height);
        if (!compressed)
        {
            return false; // logged
        }
        KAY_ASSERT(image.pixels.size() == image.levels[level].offset);
        image.pixels.insert(image.pixels.end(), compressed->blocks.begin(), compressed->blocks.end());
    }
    std::optional<std::vector<std::byte>> file = import::writeKtx2(image, hash128(image.pixels));
    if (!file)
    {
        return false; // logged
    }
    baked.image = std::move(*file);
    impl.result.push_back(std::move(baked));
    return true;
}

std::vector<import::BakedReflection> ReflectionBaker::takeResult()
{
    KAY_ASSERT_MSG(isDone(), "ReflectionBaker::takeResult: there are still probes to draw");
    return std::move(m_impl->result);
}

} // namespace kay::bake

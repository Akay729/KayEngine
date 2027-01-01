// SPDX-License-Identifier: MIT
#include "kay/render/GpuLightmaps.h"

#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{
namespace
{

constexpr u32 kImagesPerPage = 2; // LightmapImage

[[nodiscard]] assets::PixelFormat pixelFormat(LightmapImage image)
{
    return image == LightmapImage::Light ? assets::PixelFormat::Bc6h : assets::PixelFormat::Bc7;
}

[[nodiscard]] rhi::Format textureFormat(LightmapImage image)
{
    return image == LightmapImage::Light ? rhi::Format::Bc6hUfloat : rhi::Format::Bc7Unorm;
}

// The lightmaps of one begin.
struct LightmapSet
{
    std::vector<assets::LightmapPage> pages;
    std::vector<rhi::TextureHandle> textures; // kImagesPerPage for each page, in the order of LightmapImage
    rhi::BufferHandle places;
    std::unordered_map<u32, u32> numbers; // into the places, by node
    std::vector<bool> given;              // for each texture, its image
    std::vector<rhi::UploadTicket> uploads;
};

} // namespace

struct GpuLightmaps::Impl
{
    rhi::Device* device = nullptr;
    LightmapSet current;
    std::unique_ptr<LightmapSet> next; // while some are loading
    u32 loading = 0;                   // the number of the last begin

    void destroy(LightmapSet& set)
    {
        for (const rhi::TextureHandle texture : set.textures)
        {
            device->destroyTexture(texture); // invalid handles are ignored
        }
        device->destroyBuffer(set.places);
        set = {};
    }

    void giveUp()
    {
        if (next)
        {
            destroy(*next);
            next.reset();
        }
    }

    // The textures of `next`, still without texels, and its table; false (logged) when one cannot be created.
    [[nodiscard]] bool fill(const assets::Lightmaps& lightmaps)
    {
        LightmapSet& set = *next;
        set.pages = lightmaps.pages;
        set.given.resize(set.pages.size() * kImagesPerPage);
        for (usize page = 0; page < set.pages.size(); ++page)
        {
            for (const LightmapImage which : {LightmapImage::Light, LightmapImage::Direction})
            {
                rhi::TextureDesc desc;
                desc.width = set.pages[page].width;
                desc.height = set.pages[page].height;
                desc.format = textureFormat(which);
                desc.debugName = std::format("Lightmap {}, {}", page,
                                             which == LightmapImage::Light ? "light" : "direction");
                set.textures.push_back(device->createTexture(desc));
                if (!set.textures.back())
                {
                    return false; // createTexture has logged why
                }
            }
        }
        // Place 0 is for what has no lightmap.
        const auto places = std::make_shared<std::vector<GpuLightmapPlace>>(1);
        for (const assets::LightmapPlace& source : lightmaps.places)
        {
            const assets::LightmapPage& page = set.pages[source.page];
            const math::Vec2 size(static_cast<f32>(page.width), static_cast<f32>(page.height));
            GpuLightmapPlace place;
            place.scale = math::Vec2(static_cast<f32>(source.width), static_cast<f32>(source.height)) / size;
            place.offset = math::Vec2(static_cast<f32>(source.x), static_cast<f32>(source.y)) / size;
            place.light = device->textureIndex(set.textures[usize{source.page} * kImagesPerPage]);
            place.direction = device->textureIndex(set.textures[usize{source.page} * kImagesPerPage + 1]);
            set.numbers.emplace(source.node, static_cast<u32>(places->size()));
            places->push_back(place);
        }
        rhi::BufferDesc desc;
        desc.size = places->size() * sizeof(GpuLightmapPlace);
        desc.debugName = "Lightmap places";
        set.places = device->createBuffer(desc);
        if (!set.places)
        {
            return false; // createBuffer has logged why
        }
        set.uploads.push_back(
            device->uploadBufferAsync(set.places, 0, std::as_bytes(std::span(*places)), places));
        return set.uploads.back().isValid();
    }

    [[nodiscard]] bool isComplete(const LightmapSet& set) const
    {
        return std::ranges::all_of(set.given, [](bool given) { return given; }) &&
               std::ranges::all_of(set.uploads, [this](const rhi::UploadTicket& ticket)
                                   { return device->isUploadComplete(ticket); });
    }
};

GpuLightmaps::GpuLightmaps(rhi::Device& device) : m_impl(std::make_unique<Impl>())
{
    m_impl->device = &device;
}

GpuLightmaps::~GpuLightmaps()
{
    if (m_impl != nullptr)
    {
        m_impl->giveUp();
        m_impl->destroy(m_impl->current);
    }
}

GpuLightmaps::GpuLightmaps(GpuLightmaps&& other) noexcept = default;

GpuLightmaps& GpuLightmaps::operator=(GpuLightmaps&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            m_impl->giveUp();
            m_impl->destroy(m_impl->current);
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

u32 GpuLightmaps::begin(const assets::Lightmaps& lightmaps)
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(assets::findProblem(lightmaps).empty(), "GpuLightmaps::begin: {}",
                   assets::findProblem(lightmaps));
    Impl& impl = *m_impl;
    impl.giveUp();
    impl.next = std::make_unique<LightmapSet>();
    if (!lightmaps.isEmpty() && !impl.fill(lightmaps))
    {
        logError("The lightmaps could not be loaded on the GPU: see above");
        impl.giveUp();
    }
    return ++impl.loading;
}

void GpuLightmaps::setImage(u32 loading, u32 page, LightmapImage which,
                            std::shared_ptr<const assets::Image> image)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    if (loading != impl.loading || !impl.next)
    {
        return; // of lightmaps that nobody waits for anymore
    }
    LightmapSet& set = *impl.next;
    KAY_ASSERT_MSG(page < set.pages.size(), "GpuLightmaps::setImage: there is no page {}", page);
    const usize index = usize{page} * kImagesPerPage + static_cast<usize>(which);
    KAY_ASSERT_MSG(!set.given[index], "GpuLightmaps::setImage: an image comes once");
    if (image == nullptr)
    {
        logError("The lightmaps are not used: an image of page {} could not be read", page);
        impl.giveUp();
        return;
    }
    if (image->format != pixelFormat(which) || image->levels.size() != 1 ||
        image->width != set.pages[page].width || image->height != set.pages[page].height)
    {
        logError("The lightmaps are not used: an image of page {} is {} x {} in {} with {} levels, and "
                 "should be {} x {} in {} with one",
                 page, image->width, image->height, toString(image->format), image->levels.size(),
                 set.pages[page].width, set.pages[page].height, toString(pixelFormat(which)));
        impl.giveUp();
        return;
    }
    const std::array<std::span<const std::byte>, 1> levels = {image->levelPixels(0)};
    set.uploads.push_back(impl.device->uploadTextureAsync(set.textures[index], levels, image));
    if (!set.uploads.back().isValid())
    {
        logError("The lightmaps could not be loaded on the GPU: see above");
        impl.giveUp();
        return;
    }
    set.given[index] = true;
}

void GpuLightmaps::update()
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    if (!impl.next || !impl.isComplete(*impl.next))
    {
        return;
    }
    impl.destroy(impl.current); // the frames in flight may still read them
    impl.current = std::move(*impl.next);
    impl.next.reset();
}

void GpuLightmaps::waitForUploads()
{
    KAY_ASSERT(m_impl != nullptr);
    m_impl->device->waitForUploads();
    update();
}

bool GpuLightmaps::isLoading() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->next != nullptr;
}

bool GpuLightmaps::isEmpty() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->current.numbers.empty();
}

u32 GpuLightmaps::find(u32 node) const
{
    KAY_ASSERT(m_impl != nullptr);
    if (node == 0)
    {
        return 0;
    }
    const auto found = m_impl->current.numbers.find(node);
    return found == m_impl->current.numbers.end() ? 0 : found->second;
}

rhi::BufferHandle GpuLightmaps::places() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->current.places;
}

} // namespace kay::render

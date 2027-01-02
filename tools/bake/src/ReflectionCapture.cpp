// SPDX-License-Identifier: MIT
#include "kay/bake/ReflectionCapture.h"

#include <array>
#include <cmath>
#include <cstring>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/math/Cubemap.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::bake
{
namespace
{

// Pixels drawn for each one of a face, on a side.
constexpr u32 kSupersampling = 2;
// Each face is drawn wider than it is, on each side, by its side over this.
constexpr u32 kBorder = 8;
// A probe can be near a wall, not in it.
constexpr f32 kNearPlane = 0.02f;
constexpr rhi::Format kOutputFormat = rhi::Format::Rgba8Srgb;

[[nodiscard]] render::RenderSettings captureSettings(f32 emissiveScale)
{
    render::RenderSettings settings;
    render::Renderer::declarePasses(settings);
    settings.antiAliasing = render::AntiAliasing::None; // the supersampling does it
    settings.exposure.mode = render::ExposureMode::Manual;
    settings.dynamicResolution.enabled = false; // a picture, however long it takes
    settings.levelsOfDetail = false;
    settings.ambientOcclusion.quality = render::AmbientOcclusionQuality::High;
    settings.ambientOcclusion.halfResolution = false;
    // What has neither a lightmap nor a light probe would glow in the picture.
    settings.ambientLuminance = 0.0f;
    settings.reflectionProbes = false;
    settings.emissiveScale = emissiveScale;
    return settings;
}

// The camera that looks at `face`. Its image is the mirror of that of the face (math::CubeFace).
[[nodiscard]] render::RenderCamera faceCamera(u32 face, const math::Vec3& position)
{
    const math::CubeFace axes = math::cubeFace(face);
    render::RenderCamera camera;
    camera.position = position;
    camera.view = glm::lookAt(position, position + axes.forward, -axes.down);
    camera.nearPlane = kNearPlane;
    const f32 widening = 1.0f + 2.0f / static_cast<f32>(kBorder);
    camera.projection = math::perspectiveReverseZ(2.0f * std::atan(widening), 1.0f, kNearPlane);
    return camera;
}

} // namespace

struct ReflectionCapture::Impl
{
    rhi::Device& device;
    const render::GpuAssets& assets;
    render::Renderer renderer;
    render::TexturePool pool;
    render::RenderSettings settings;
    rhi::TextureHandle output; // where the frames end: nobody looks at it
    u32 outputSide = 0;

    ~Impl() { device.destroyTexture(output); } // an invalid handle is ignored

    [[nodiscard]] bool resize(u32 side)
    {
        if (outputSide == side)
        {
            return true;
        }
        device.destroyTexture(output);
        rhi::TextureDesc desc;
        desc.width = side;
        desc.height = side;
        desc.format = kOutputFormat;
        desc.usage = rhi::TextureUsage::ColorAttachment;
        desc.debugName = "Reflection capture";
        output = device.createTexture(desc);
        outputSide = output ? side : 0;
        return output.isValid();
    }

    // The frame that `view` shows, `outputSide` pixels a side: four halves each. nullopt after logging why.
    [[nodiscard]] std::optional<std::vector<std::byte>> drawFrame(const render::RenderView& view,
                                                                  const render::GpuLightmaps& lightmaps)
    {
        render::RenderGraph graph;
        const render::GraphTexture target =
            graph.importTexture(output, rhi::TextureState::ColorAttachment, "Output");
        const std::optional<render::FrameResult> frame =
            renderer.addFrame(graph, {target, {outputSide, outputSide}}, view, assets, settings, nullptr,
                              {&lightmaps, nullptr});
        bool executed = false;
        if (!frame ||
            !device.submitImmediate(
                [&](rhi::CommandList& commands)
                {
                    commands.transition(output, rhi::TextureState::ColorAttachment);
                    executed = graph.execute(pool, commands);
                }) ||
            !executed)
        {
            logError("A picture for a reflection probe could not be drawn: see above");
            return std::nullopt;
        }
        return device.readTexture(graph.texture(frame->image), 0);
    }
};

ReflectionCapture::ReflectionCapture(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
ReflectionCapture::~ReflectionCapture() = default;
ReflectionCapture::ReflectionCapture(ReflectionCapture&& other) noexcept = default;
ReflectionCapture& ReflectionCapture::operator=(ReflectionCapture&& other) noexcept = default;

std::optional<ReflectionCapture> ReflectionCapture::create(rhi::Device& device,
                                                           const render::GpuAssets& assets,
                                                           const std::filesystem::path& shaderFolder,
                                                           f32 emissiveScale)
{
    render::RendererDesc desc;
    desc.shaderFolder = shaderFolder;
    desc.outputFormat = kOutputFormat;
    desc.extraUsage = rhi::TextureUsage::CopySource;
    std::optional<render::Renderer> renderer = render::Renderer::create(device, desc);
    if (!renderer)
    {
        return std::nullopt; // logged
    }
    return ReflectionCapture(std::unique_ptr<Impl>(new Impl{device,
                                                            assets,
                                                            std::move(*renderer),
                                                            render::TexturePool(device),
                                                            captureSettings(emissiveScale),
                                                            {},
                                                            0}));
}

std::optional<std::vector<math::Vec3>> ReflectionCapture::draw(const render::RenderView& view,
                                                               const render::GpuLightmaps& lightmaps,
                                                               const math::Vec3& position, u32 side)
{
    KAY_PROFILE_ZONE("Draw reflection probe");
    KAY_ASSERT_MSG(side % kBorder == 0, "ReflectionCapture: a side must be a multiple of {}", kBorder);
    Impl& impl = *m_impl;
    const u32 border = side / kBorder * kSupersampling;
    if (!impl.resize(side * kSupersampling + 2 * border))
    {
        return std::nullopt; // logged
    }
    render::RenderView faceView = view;
    std::vector<math::Vec3> pixels;
    pixels.reserve(usize{side} * side * math::kCubeFaceCount);
    for (u32 face = 0; face < math::kCubeFaceCount; ++face)
    {
        faceView.camera = faceCamera(face, position);
        const std::optional<std::vector<std::byte>> frame = impl.drawFrame(faceView, lightmaps);
        if (!frame)
        {
            return std::nullopt; // logged
        }
        KAY_ASSERT(frame->size() == usize{impl.outputSide} * impl.outputSide * 4 * sizeof(u16));
        const auto pixelAt = [&frame, &impl](u32 x, u32 y)
        {
            std::array<u16, 3> halves{};
            std::memcpy(halves.data(), frame->data() + (usize{y} * impl.outputSide + x) * 4 * sizeof(u16),
                        sizeof(halves));
            return math::Vec3(math::halfToFloat(halves[0]), math::halfToFloat(halves[1]),
                              math::halfToFloat(halves[2]));
        };
        for (u32 y = 0; y < side; ++y)
        {
            for (u32 x = 0; x < side; ++x)
            {
                math::Vec3 sum(0.0f);
                for (u32 sample = 0; sample < kSupersampling * kSupersampling; ++sample)
                {
                    // From the right of the frame: the face is its mirror.
                    sum +=
                        pixelAt(impl.outputSide - 1 - (border + x * kSupersampling + sample % kSupersampling),
                                border + y * kSupersampling + sample / kSupersampling);
                }
                pixels.push_back(sum / static_cast<f32>(kSupersampling * kSupersampling));
            }
        }
    }
    return pixels;
}

} // namespace kay::bake

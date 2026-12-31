// SPDX-License-Identifier: MIT
#include "kay/render/ShadowPass.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/Memory.h"
#include "kay/math/Bounds.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/GpuAssets.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{

namespace
{

// Added to the outer cone of a spot light, in radians: the filter reads texels around the edge of the cone.
constexpr f32 kShadowConeMargin = 0.02f;

} // namespace

ShadowCamera shadowCamera(const RenderLight& light)
{
    ShadowCamera camera;
    camera.halfAngle =
        std::clamp(light.outerConeAngle + kShadowConeMargin, kShadowConeMargin, kMaxShadowHalfAngle);
    const f32 length = glm::length(light.direction);
    const math::Vec3 direction = length > 0.0f ? light.direction / length : math::Vec3(0.0f, 0.0f, -1.0f);
    // Any up that is not along the axis: the shadow map turns with it, the shadow does not.
    const math::Vec3 up =
        std::abs(direction.y) < 0.99f ? math::Vec3(0.0f, 1.0f, 0.0f) : math::Vec3(1.0f, 0.0f, 0.0f);
    camera.view = math::lookAt(light.position, light.position + direction, up);
    camera.projection = math::perspectiveReverseZ(2.0f * camera.halfAngle, 1.0f, kShadowNearPlane);
    camera.clipFromWorld = camera.projection * camera.view;
    return camera;
}

struct ShadowPass::Impl
{
    rhi::Device* device = nullptr;
    std::array<rhi::PipelineHandle, kPartVariantCount> pipelines{}; // by the number of the PartVariant
    // About the last addPass: the parts to draw, and how many the frustum of the light left out.
    VisibleParts visible;

    void destroy()
    {
        for (const rhi::PipelineHandle pipeline : pipelines)
        {
            device->destroyPipeline(pipeline);
        }
        pipelines = {};
    }
};

std::optional<ShadowPass> ShadowPass::create(rhi::Device& device, const ShadowPassDesc& desc)
{
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    for (u32 index = 0; index < kPartVariantCount; ++index)
    {
        const PartVariant variant = PartVariant::fromIndex(index);
        rhi::GraphicsPipelineDesc pipelineDesc;
        pipelineDesc.shader = desc.shader;
        pipelineDesc.shaderPath = desc.shaderPath;
        // Opaque materials write only depth, without a fragment shader.
        pipelineDesc.fragmentEntryPoint = variant.masked ? "psMasked" : "";
        pipelineDesc.depthFormat = kShadowMapFormat;
        pipelineDesc.depthTest = true;
        pipelineDesc.depthWrite = true;
        pipelineDesc.depthBias = true;
        pipelineDesc.cullMode = variant.cullMode;
        const char* cull = variant.cullMode == rhi::CullMode::None   ? "none"
                           : variant.cullMode == rhi::CullMode::Back ? "back"
                                                                     : "front";
        pipelineDesc.debugName = std::format("Shadow, cull {}{}", cull, variant.masked ? ", masked" : "");
        impl->pipelines[index] = device.createGraphicsPipeline(pipelineDesc);
        if (!impl->pipelines[index])
        {
            impl->destroy();
            return std::nullopt; // createGraphicsPipeline has logged why
        }
    }
    return ShadowPass(std::move(impl));
}

ShadowPass::ShadowPass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

ShadowPass::~ShadowPass()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

ShadowPass::ShadowPass(ShadowPass&& other) noexcept = default;

ShadowPass& ShadowPass::operator=(ShadowPass&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            m_impl->destroy();
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

GraphTexture ShadowPass::addPass(RenderGraph& graph, const FrameGeometry& geometry, const GpuAssets& assets,
                                 const ShadowCamera& camera, const ShadowSettings& settings,
                                 std::optional<f32> maxDetailError)
{
    KAY_ASSERT_MSG(m_impl != nullptr, "ShadowPass::addPass on a moved-from pass");
    Impl& impl = *m_impl;
    const u32 side = settings.side();
    const GraphTexture shadowMap = graph.createTexture(
        TransientTextureDesc{side, side, kShadowMapFormat, rhi::TextureUsage::None, "Shadow map", 1});
    std::optional<DetailView> detail;
    if (maxDetailError)
    {
        // Within a texel of the shadow map: the shadow of a simpler part is off by no more than the filter
        // blurs.
        const math::Vec3 position(glm::inverse(camera.view)[3]);
        detail = DetailView::of(position, camera.projection, side, *maxDetailError);
    }
    geometry.partsInside(assets, math::Frustum::fromViewProjection(camera.clipFromWorld), detail,
                         impl.visible, SeenBy::ShadowLight);

    // Cleared to the far plane: where nothing is drawn, nothing casts a shadow.
    PassBuilder pass = graph.addPass(kName);
    pass.depthAttachment(shadowMap, rhi::LoadOp::Clear);
    if (impl.visible.parts.empty())
    {
        return shadowMap; // a pass without a function only clears its targets
    }
    ShadowPushConstants shared;
    shared.shadowFromWorld = camera.clipFromWorld;
    shared.instances = geometry.instanceData();
    shared.materials = impl.device->bufferAddress(assets.materialBuffer());
    // Away from the light, which with reversed Z lowers the depth.
    const f32 depthBias = -std::clamp(settings.depthBias, 0.0f, ShadowSettings::kMaxDepthBias);
    const f32 slopeBias = -std::clamp(settings.slopeBias, 0.0f, ShadowSettings::kMaxSlopeBias);
    pass.executeDraws(static_cast<u32>(impl.visible.parts.size()),
                      [&impl, &geometry, &assets, shared, depthBias, slopeBias](rhi::CommandList& commands,
                                                                                u32 begin, u32 end)
                      {
                          ShadowPushConstants constants = shared; // every part of the draws changes its own
                          const std::span<const FramePart> parts = geometry.parts();
                          u32 boundVariant = kPartVariantCount;
                          u32 boundMesh = std::numeric_limits<u32>::max();
                          for (const VisiblePart& visible :
                               std::span(impl.visible.parts).subspan(begin, end - begin))
                          {
                              const FramePart& part = parts[visible.part];
                              if (part.variant != boundVariant)
                              {
                                  commands.bindPipeline(impl.pipelines[part.variant]);
                                  commands.setDepthBias(depthBias, slopeBias);
                                  boundVariant = part.variant;
                              }
                              const GpuMesh& mesh = assets.mesh(part.mesh);
                              if (part.mesh != boundMesh)
                              {
                                  commands.bindIndexBuffer(mesh.indices, rhi::IndexType::U32);
                                  constants.vertices = impl.device->bufferAddress(mesh.vertices);
                                  boundMesh = part.mesh;
                              }
                              constants.instance = part.instance;
                              constants.material = mesh.parts[part.part].material;
                              commands.pushConstants(constants);
                              commands.drawIndexed(visible.indexCount, 1, visible.firstIndex);
                          }
                      });
    return shadowMap;
}

u32 ShadowPass::drawCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return static_cast<u32>(m_impl->visible.parts.size());
}

u32 ShadowPass::culledCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->visible.culledCount;
}

u64 ShadowPass::triangleCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->visible.triangleCount;
}

u64 ShadowPass::systemMemoryBytes() const
{
    KAY_ASSERT(m_impl != nullptr);
    return heapBytes(m_impl->visible.parts);
}

} // namespace kay::render

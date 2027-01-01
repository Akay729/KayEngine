// SPDX-License-Identifier: MIT
#include "kay/bake/PathTracer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <utility>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/game/SceneView.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/ShadowPass.h"
#include "kay/rhi/AccelerationStructure.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelLightmaps.h"

namespace kay::bake
{
namespace
{

// The structures of tools/bake/shaders/path_tracer.slang, in the scalar layout: change both sides together.
// LightmapTexel is there as it is.

struct GpuTexelSums
{
    math::Vec3 direct{0.0f};
    math::Vec3 directDirection{0.0f};
    math::Vec3 indirect{0.0f};
    math::Vec3 indirectDirection{0.0f};
    u32 insideCount = 0;
    u32 litCount = 0;
};
static_assert(sizeof(GpuTexelSums) == 56, "must match TexelSums in path_tracer.slang");

struct GpuProbeSums
{
    std::array<math::Vec3, math::kHarmonicCount> direct;
    std::array<math::Vec3, math::kHarmonicCount> indirect;
    std::array<u8, 28> distances; // the last one is not used
    u32 insideCount;
};
static_assert(sizeof(GpuProbeSums) == 248 && offsetof(GpuProbeSums, distances) == 216,
              "must match ProbeSums in path_tracer.slang");

struct GpuRayPart
{
    u32 firstIndex = 0;
    u32 material = 0;
    u32 isSolid = 0;
};
static_assert(sizeof(GpuRayPart) == 12, "must match RayPart in path_tracer.slang");

struct GpuRayInstance
{
    math::Mat4 worldFromObject{1.0f};
    math::Mat3 normalFromObject{1.0f};
    u32 emits = 1;
    u64 vertices = 0; // Device::bufferAddress of the mesh's vertices
    u64 indices = 0;
    u64 parts = 0; // of its first GpuRayPart
};
static_assert(sizeof(GpuRayInstance) == 128 && offsetof(GpuRayInstance, normalFromObject) == 64 &&
                  offsetof(GpuRayInstance, vertices) == 104,
              "must match TracedInstance in path_tracer.slang");

struct GpuBakeLight
{
    math::Vec3 position{0.0f};
    f32 invRangeSquared = 0.0f;
    math::Vec3 direction{0.0f};
    f32 spotScale = 0.0f;
    math::Vec3 intensity{0.0f};
    f32 spotOffset = 1.0f;
    u32 isDirectional = 0;
    u32 isBaked = 0;
};
static_assert(sizeof(GpuBakeLight) == 56, "must match BakeLight in path_tracer.slang");

struct GpuPathTracerConstants
{
    u64 scene = 0;
    u64 texels = 0; // or probes
    u64 sums = 0;
    u64 instances = 0;
    u64 materials = 0;
    u64 lights = 0;
    u32 lightCount = 0;
    u32 firstTexel = 0;
    u32 texelCount = 0;
    u32 firstSample = 0;
    u32 sampleCount = 0;
    u32 bounces = 0;
    u32 seed = 0;
    math::Vec3 sky{0.0f};
    f32 emissiveScale = 1.0f;
    f32 lightClearance = 0.0f;
    u32 sureBounces = 0;
    f32 gap = 0.0f;
    u32 copies = 1;
};
static_assert(sizeof(GpuPathTracerConstants) == 112 && offsetof(GpuPathTracerConstants, copies) == 104 &&
                  offsetof(GpuPathTracerConstants, lightCount) == 48 &&
                  offsetof(GpuPathTracerConstants, sky) == 76,
              "must match PushConstants in path_tracer.slang");

// numthreads in the shader, and the groups that every GPU takes in a dispatch.
constexpr u32 kGroupSize = 64;
constexpr u32 kMaxGroups = 65535;

// Enough sums in a dispatch to keep a GPU busy: one that is as large as a desktop has works on fewer. Probes
// that are not as many get more copies (ProbeSums in path_tracer.slang), up to kMaxCopies.
constexpr usize kBusySums = 65536;
constexpr usize kMaxCopies = 16;

// How many surfaces a path meets on average once it can end at random (PathTracerSettings::sureBounces): in a
// room with white walls, which reflect three quarters of the light, three more.
constexpr u32 kFewBounces = 3;

// The factors of the falloffs of shaders/common/brdf.slang, as render::LightingPass computes them for the
// lights of a frame.
[[nodiscard]] GpuBakeLight gpuLight(const render::RenderLight& light)
{
    GpuBakeLight out;
    out.position = light.position;
    out.invRangeSquared = light.range > 0.0f ? 1.0f / (light.range * light.range) : 0.0f;
    out.direction = light.direction;
    out.intensity = light.color * light.intensity;
    out.isDirectional = light.type == assets::LightType::Directional ? 1 : 0;
    out.isBaked = light.bakeMode == assets::BakeMode::Baked ? 1 : 0;
    if (light.type == assets::LightType::Spot)
    {
        const f32 cosOuter = std::cos(light.outerConeAngle);
        const f32 cosInner = std::cos(light.innerConeAngle);
        out.spotScale = 1.0f / std::max(cosInner - cosOuter, 0.001f);
        out.spotOffset = -cosOuter * out.spotScale;
    }
    return out;
}

// As many texels as `count`, in whole groups: at least one, and no more than a dispatch can have.
[[nodiscard]] u32 wholeGroups(u32 count)
{
    return std::clamp(count / kGroupSize, 1u, kMaxGroups) * kGroupSize;
}

[[nodiscard]] f32 luminanceOf(const math::Vec3& color)
{
    return glm::dot(color, math::Vec3(0.2126f, 0.7152f, 0.0722f));
}

// The average direction from a sum of directions times their luminance.
[[nodiscard]] math::Vec3 averageDirection(const math::Vec3& sum, const math::Vec3& color)
{
    const f32 luminance = luminanceOf(color);
    return luminance > 0.0f ? sum / luminance : math::Vec3(0.0f);
}

// What a mesh becomes for the rays.
struct RayMesh
{
    rhi::AccelerationStructureHandle structure; // invalid: nothing of it stops the light
    u32 firstPart = 0;                          // into the table of the parts
};

} // namespace

StillScene stillScene(const scene::Level& level, const assets::SceneAsset& asset, u32 firstMesh)
{
    const std::vector<bool> isStill = scene::stillNodes(level);
    KAY_ASSERT_MSG(isStill.size() == asset.nodes.size(), "stillScene: the asset is not that of the level");
    StillScene result;
    for (usize i = 0; i < asset.nodes.size(); ++i)
    {
        const assets::Node& node = asset.nodes[i];
        if (!isStill[i])
        {
            continue;
        }
        const math::Mat4 world = math::matrixFromColumns(node.worldTransform);
        if (node.mesh != assets::kNoIndex)
        {
            result.instances.push_back(
                {firstMesh + node.mesh, world, level.nodes[i].bakeEmission, level.nodes[i].id});
        }
        if (node.light != assets::kNoIndex && asset.lights[node.light].bakeMode != assets::BakeMode::Realtime)
        {
            result.lights.push_back(game::renderLight(asset.lights[node.light], world));
        }
    }
    return result;
}

// What the path tracer computes the light of.
enum class Receiver : u8
{
    Texels,
    Probes,
};

// The two entry points of each.
struct Pipelines
{
    rhi::PipelineHandle direct;
    rhi::PipelineHandle indirect;
};

struct PathTracer::Impl
{
    rhi::Device* device = nullptr;
    PathTracerSettings settings;
    std::array<Pipelines, 2> pipelines; // by Receiver
    // What the rays meet.
    std::vector<rhi::AccelerationStructureHandle> meshes;
    rhi::AccelerationStructureHandle scene;
    rhi::BufferHandle instances;
    rhi::BufferHandle parts;
    rhi::BufferHandle lights;
    rhi::BufferHandle materials; // of the GpuAssets
    u32 lightCount = 0;
    // The texels of begin, or the probes of beginProbes, and how far they are.
    Receiver receiver = Receiver::Texels;
    rhi::BufferHandle points;
    rhi::BufferHandle sums;
    u32 copies = 1;     // of the sums of each, which share its samples
    u32 pointCount = 0; // with their copies: as many as the sums
    u32 directDone = 0; // those that have the light of the lamps
    u32 samplesDone = 0;
    u32 nextPoint = 0; // those before it have a sample more

    void destroy();
    // `values` in a buffer for the shaders; room for one when there are none. Invalid, after logging why, on
    // failure.
    template <typename T>
    [[nodiscard]] rhi::BufferHandle upload(const std::vector<T>& values, const char* debugName);
    [[nodiscard]] bool build(const render::GpuAssets& assets, const StillScene& still);
    // `values` has `count` of them, and each needs `copiesOfEach` sums of `sumSize` bytes.
    [[nodiscard]] bool begin(Receiver which, std::span<const std::byte> values, usize count, usize sumSize,
                             usize copiesOfEach);
    void dispatch(rhi::CommandList& commands, rhi::PipelineHandle pipeline, u32 firstPoint, u32 count,
                  u32 sampleCount) const;
    // The sums of each, and how many samples are in those of the one at `index`.
    template <typename Sums>
    [[nodiscard]] std::optional<std::vector<Sums>> readSums();
    [[nodiscard]] u32 samplesOf(usize index) const { return samplesDone + (index < nextPoint ? 1 : 0); }
    // How many samples each copy takes, for `samples` in all.
    [[nodiscard]] u32 samplesOfCopy(u32 samples) const { return (samples + copies - 1) / copies; }
};

void PathTracer::Impl::destroy()
{
    for (const Pipelines& pair : pipelines)
    {
        device->destroyPipeline(pair.direct);
        device->destroyPipeline(pair.indirect);
    }
    device->destroyAccelerationStructure(scene);
    for (const rhi::AccelerationStructureHandle mesh : meshes)
    {
        device->destroyAccelerationStructure(mesh);
    }
    for (const rhi::BufferHandle buffer : {instances, parts, lights, points, sums})
    {
        device->destroyBuffer(buffer);
    }
}

template <typename T>
rhi::BufferHandle PathTracer::Impl::upload(const std::vector<T>& values, const char* debugName)
{
    rhi::BufferDesc desc;
    desc.size = std::max<usize>(values.size(), 1) * sizeof(T);
    desc.debugName = debugName;
    const rhi::BufferHandle buffer = device->createBuffer(desc);
    if (buffer && !values.empty() && !device->uploadBuffer(buffer, 0, std::as_bytes(std::span(values))))
    {
        device->destroyBuffer(buffer);
        return {};
    }
    return buffer;
}

bool PathTracer::Impl::build(const render::GpuAssets& assets, const StillScene& still)
{
    std::vector<GpuRayPart> partTable;
    std::vector<GpuRayInstance> instanceTable;
    std::vector<rhi::RayInstance> placed;
    std::map<u32, RayMesh> byNumber; // the meshes that `still` has, by their number
    for (const StillInstance& instance : still.instances)
    {
        const render::GpuMesh& mesh = assets.mesh(instance.mesh);
        const auto [found, isNew] = byNumber.try_emplace(instance.mesh);
        RayMesh& rayMesh = found->second;
        if (isNew)
        {
            rayMesh.firstPart = static_cast<u32>(partTable.size());
            std::vector<rhi::RayGeometry> geometries;
            for (const render::GpuMeshPart& part : mesh.parts)
            {
                const assets::AlphaMode mode = assets.materialInfo(part.material).alphaMode;
                if (mode == assets::AlphaMode::Blend)
                {
                    continue; // glass
                }
                rhi::RayGeometry& geometry = geometries.emplace_back();
                geometry.vertices = mesh.vertices;
                geometry.vertexStride = sizeof(assets::MeshVertex);
                geometry.vertexCount =
                    static_cast<u32>(device->bufferSize(mesh.vertices) / sizeof(assets::MeshVertex));
                geometry.indices = mesh.indices;
                geometry.firstIndex = part.firstIndex;
                geometry.indexCount = part.indexCount;
                geometry.opaque = mode == assets::AlphaMode::Opaque;
                partTable.push_back({part.firstIndex, part.material, part.closed ? 1u : 0u});
            }
            if (!geometries.empty())
            {
                rayMesh.structure =
                    device->createRayMesh(geometries, "PathTracer mesh " + std::to_string(instance.mesh));
                if (!rayMesh.structure)
                {
                    return false; // createRayMesh has logged why
                }
                meshes.push_back(rayMesh.structure);
            }
        }
        const f32 determinant = glm::determinant(math::Mat3(instance.world));
        if (!rayMesh.structure || determinant == 0.0f || !std::isfinite(determinant))
        {
            continue; // nothing, or something that its transform flattens: no ray meets it
        }
        rhi::RayInstance& ray = placed.emplace_back();
        ray.mesh = rayMesh.structure;
        ray.number = static_cast<u32>(instanceTable.size());
        for (u32 row = 0; row < 3; ++row)
        {
            for (u32 column = 0; column < 4; ++column)
            {
                ray.worldFromObject[row * 4 + column] =
                    instance.world[static_cast<int>(column)][static_cast<int>(row)];
            }
        }
        GpuRayInstance& traced = instanceTable.emplace_back();
        traced.worldFromObject = instance.world;
        traced.normalFromObject = math::normalMatrix(instance.world);
        traced.emits = instance.emits ? 1 : 0;
        traced.vertices = device->bufferAddress(mesh.vertices);
        traced.indices = device->bufferAddress(mesh.indices);
        traced.parts = rayMesh.firstPart; // an address below, when the table has one
    }
    parts = upload(partTable, "PathTracer parts");
    if (!parts)
    {
        return false; // upload has logged why, as below
    }
    for (GpuRayInstance& traced : instanceTable)
    {
        traced.parts = device->bufferAddress(parts) + traced.parts * sizeof(GpuRayPart);
    }
    instances = upload(instanceTable, "PathTracer instances");
    std::vector<GpuBakeLight> lightTable;
    lightTable.reserve(still.lights.size());
    for (const render::RenderLight& light : still.lights)
    {
        lightTable.push_back(gpuLight(light));
    }
    lights = upload(lightTable, "PathTracer lights");
    lightCount = static_cast<u32>(lightTable.size());
    materials = assets.materialBuffer();
    scene = device->createRayScene(placed, "PathTracer scene");
    return instances && lights && scene;
}

std::optional<PathTracer> PathTracer::create(rhi::Device& device, const PathTracerDesc& desc,
                                             const render::GpuAssets& assets, const StillScene& scene)
{
    KAY_ASSERT_MSG(desc.settings.bounces >= 1 && desc.settings.bounces <= PathTracerSettings::kMaxBounces,
                   "PathTracer: bounces out of range");
    if (!device.rayQueriesSupported())
    {
        logError("Cannot compute the light: {} has no ray queries, or they were not asked for",
                 device.gpuInfo().name);
        return std::nullopt;
    }
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    impl->settings = desc.settings;
    // From here on the destructor cleans up.
    PathTracer tracer(std::move(impl));
    Impl& state = *tracer.m_impl;
    const auto createPipeline = [&](const char* entryPoint, const char* debugName)
    {
        rhi::ComputePipelineDesc pipeline;
        pipeline.shader = desc.shader;
        pipeline.entryPoint = entryPoint;
        pipeline.debugName = debugName;
        return device.createComputePipeline(pipeline);
    };
    state.pipelines = {Pipelines{createPipeline("csDirect", "PathTracer direct"),
                                 createPipeline("csIndirect", "PathTracer indirect")},
                       Pipelines{createPipeline("csProbeDirect", "PathTracer probe direct"),
                                 createPipeline("csProbeIndirect", "PathTracer probe indirect")}};
    if (!std::ranges::all_of(state.pipelines, [](const Pipelines& pair)
                             { return bool(pair.direct) && bool(pair.indirect); }) ||
        !state.build(assets, scene))
    {
        return std::nullopt; // the device has logged why
    }
    return tracer;
}

PathTracer::PathTracer(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

PathTracer::~PathTracer()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

PathTracer::PathTracer(PathTracer&& other) noexcept = default;

PathTracer& PathTracer::operator=(PathTracer&& other) noexcept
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

bool PathTracer::Impl::begin(Receiver which, std::span<const std::byte> values, usize count, usize sumSize,
                             usize copiesOfEach)
{
    device->destroyBuffer(points);
    device->destroyBuffer(sums);
    points = {};
    sums = {};
    receiver = which;
    copies = static_cast<u32>(copiesOfEach);
    pointCount = 0;
    directDone = 0;
    samplesDone = 0;
    nextPoint = 0;
    if (count == 0)
    {
        return true;
    }
    rhi::BufferDesc desc;
    desc.size = values.size();
    desc.debugName = "PathTracer points";
    points = device->createBuffer(desc);
    desc.size = count * copiesOfEach * sumSize;
    desc.debugName = "PathTracer sums";
    sums = device->createBuffer(desc);
    if (!points || !sums || !device->uploadBuffer(points, 0, values))
    {
        return false; // the device has logged why
    }
    pointCount = static_cast<u32>(count * copiesOfEach);
    return true;
}

bool PathTracer::begin(std::span<const LightmapTexel> texels)
{
    return m_impl->begin(Receiver::Texels, std::as_bytes(texels), texels.size(), sizeof(GpuTexelSums), 1);
}

bool PathTracer::beginProbes(std::span<const ProbePoint> probes)
{
    const usize copies = std::clamp<usize>(kBusySums / std::max<usize>(probes.size(), 1), 1, kMaxCopies);
    return m_impl->begin(Receiver::Probes, std::as_bytes(probes), probes.size(), sizeof(GpuProbeSums),
                         copies);
}

void PathTracer::Impl::dispatch(rhi::CommandList& commands, rhi::PipelineHandle pipeline, u32 firstPoint,
                                u32 count, u32 sampleCount) const
{
    GpuPathTracerConstants constants;
    constants.scene = device->accelerationStructureAddress(scene);
    constants.texels = device->bufferAddress(points);
    constants.sums = device->bufferAddress(sums);
    constants.instances = device->bufferAddress(instances);
    constants.materials = device->bufferAddress(materials);
    constants.lights = device->bufferAddress(lights);
    constants.lightCount = lightCount;
    constants.firstTexel = firstPoint;
    constants.texelCount = count;
    constants.firstSample = samplesDone;
    constants.sampleCount = sampleCount;
    constants.bounces = settings.bounces;
    constants.sureBounces = settings.sureBounces;
    constants.gap = settings.gap;
    constants.copies = copies;
    constants.seed = settings.seed;
    constants.sky = settings.sky;
    constants.emissiveScale = settings.emissiveScale;
    // A lamp is inside its bulb or its shade: what the shadow maps do not see does not hide it here either.
    constants.lightClearance = render::kShadowNearPlane;
    commands.bindPipeline(pipeline);
    commands.pushConstants(constants);
    commands.dispatch((count + kGroupSize - 1) / kGroupSize);
    commands.bufferBarriers({&sums, 1});
}

u32 PathTracer::record(rhi::CommandList& commands, u32 samples, u32 maxRays)
{
    Impl& impl = *m_impl;
    if (isDone(samples))
    {
        return 0;
    }
    samples = impl.samplesOfCopy(samples);
    const Pipelines& pipelines = impl.pipelines[static_cast<usize>(impl.receiver)];
    if (impl.directDone < impl.pointCount)
    {
        // A ray toward each lamp, and those with which a probe finds the surfaces around it.
        const u32 around = impl.receiver == Receiver::Probes ? u32{assets::kProbeDirectionCount} : 0;
        const u32 rays = std::max(impl.lightCount + around, 1u);
        const u32 count = std::min(wholeGroups(maxRays / rays), impl.pointCount - impl.directDone);
        impl.dispatch(commands, pipelines.direct, impl.directDone, count, 0);
        impl.directDone += count;
        return count * rays;
    }
    // At each bounce, a ray that looks for a surface and one toward a lamp. The bounces are not known before:
    // the paths that can end at random go on for a few more.
    const u32 bounces = std::min(impl.settings.bounces, impl.settings.sureBounces + kFewBounces);
    const u32 paths = maxRays / (2 * bounces);
    const u32 chunk = wholeGroups(paths);
    if (impl.nextPoint == 0 && chunk >= impl.pointCount)
    {
        const u32 count = std::clamp(paths / impl.pointCount, 1u, samples - impl.samplesDone);
        impl.dispatch(commands, pipelines.indirect, 0, impl.pointCount, count);
        impl.samplesDone += count;
        return impl.pointCount * count * 2 * bounces;
    }
    const u32 count = std::min(chunk, impl.pointCount - impl.nextPoint);
    impl.dispatch(commands, pipelines.indirect, impl.nextPoint, count, 1);
    impl.nextPoint += count;
    if (impl.nextPoint == impl.pointCount)
    {
        impl.nextPoint = 0;
        ++impl.samplesDone;
    }
    return count * 2 * bounces;
}

bool PathTracer::isDone(u32 samples) const
{
    const Impl& impl = *m_impl;
    return impl.pointCount == 0 ||
           (impl.directDone == impl.pointCount && impl.samplesDone >= impl.samplesOfCopy(samples));
}

u32 PathTracer::samplesDone() const
{
    return m_impl->samplesDone * m_impl->copies;
}

template <typename Sums>
std::optional<std::vector<Sums>> PathTracer::Impl::readSums()
{
    std::vector<Sums> values(pointCount);
    if (!values.empty() && !device->readBuffer(sums, 0, std::as_writable_bytes(std::span(values))))
    {
        return std::nullopt; // readBuffer has logged why
    }
    return values;
}

std::optional<std::vector<TexelLight>> PathTracer::readLight()
{
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(impl.receiver == Receiver::Texels, "PathTracer::readLight: it has probes, not texels");
    KAY_ASSERT_MSG(isDone(0), "PathTracer::readLight: the light of the lamps is not there yet");
    const std::optional<std::vector<GpuTexelSums>> sums = impl.readSums<GpuTexelSums>();
    if (!sums)
    {
        return std::nullopt; // logged
    }
    std::vector<TexelLight> lights(sums->size());
    for (usize i = 0; i < sums->size(); ++i)
    {
        const GpuTexelSums& sum = (*sums)[i];
        TexelLight& light = lights[i];
        light.direct = sum.direct;
        light.directDirection = averageDirection(sum.directDirection, sum.direct);
        const u32 samples = impl.samplesOf(i);
        if (samples > 0)
        {
            const f32 scale = 1.0f / static_cast<f32>(samples);
            light.indirect = sum.indirect * scale;
            light.indirectDirection = averageDirection(sum.indirectDirection, sum.indirect);
            light.insideFraction = static_cast<f32>(sum.insideCount) * scale;
            light.litPaths = sum.litCount;
        }
    }
    return lights;
}

std::optional<std::vector<ProbeLight>> PathTracer::readProbes()
{
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(impl.receiver == Receiver::Probes, "PathTracer::readProbes: it has texels, not probes");
    KAY_ASSERT_MSG(isDone(0), "PathTracer::readProbes: the light of the lamps is not there yet");
    const std::optional<std::vector<GpuProbeSums>> sums = impl.readSums<GpuProbeSums>();
    if (!sums)
    {
        return std::nullopt; // logged
    }
    std::vector<ProbeLight> probes(sums->size() / impl.copies);
    for (usize i = 0; i < probes.size(); ++i)
    {
        ProbeLight& probe = probes[i];
        const usize first = i * impl.copies;
        probe.direct = math::illuminanceFrom(math::SphericalHarmonics{(*sums)[first].direct});
        std::copy_n((*sums)[first].distances.begin(), probe.distances.size(), probe.distances.begin());
        math::SphericalHarmonics light;
        u32 samples = 0;
        u32 insideCount = 0;
        for (usize copy = first; copy < first + impl.copies; ++copy)
        {
            light += math::SphericalHarmonics{(*sums)[copy].indirect};
            samples += impl.samplesOf(copy);
            insideCount += (*sums)[copy].insideCount;
        }
        const f32 scale = 1.0f / static_cast<f32>(std::max(samples, 1u));
        probe.indirect = math::illuminanceFrom(light);
        probe.indirect *= 4.0f * math::kPi * scale; // each sample stands for its part of the sphere
        probe.insideFraction = static_cast<f32>(insideCount) * scale;
    }
    return probes;
}

} // namespace kay::bake

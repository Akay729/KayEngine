// SPDX-License-Identifier: MIT
// The acceleration structures of rhi::Device, asked by the ray queries of a compute shader
// (tests/shaders/ray_query_test.slang). On a GPU without ray queries the tests say so and check nothing.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/rhi/AccelerationStructure.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"

using kay::f32;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::rhi::AccelerationStructureHandle;
using kay::rhi::BufferDesc;
using kay::rhi::BufferHandle;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::MemoryType;
using kay::rhi::RayGeometry;
using kay::rhi::RayInstance;

namespace
{

// As in the shader.
struct Ray
{
    std::array<f32, 3> origin{};
    f32 minDistance = 0.0f;
    std::array<f32, 3> direction{};
    f32 maxDistance = 100.0f;
};
struct Hit
{
    f32 distance = 0.0f;
    std::array<f32, 2> barycentrics{};
    u32 frontFace = 0;
    u32 instance = 0;
    u32 geometry = 0;
    u32 triangle = 0;
    u32 skipped = 0;
};
struct TraceConstants
{
    u64 scene = 0;
    u64 rays = 0;
    u64 hits = 0;
    u32 count = 0;
    u32 stopAtHoles = 0;
};

// nullopt, after a message, without a GPU that has ray queries.
[[nodiscard]] std::optional<Device> createRayDevice()
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    desc.rayQueries = true;
    std::optional<Device> device = Device::create(desc);
    REQUIRE(device.has_value());
    if (!device->rayQueriesSupported())
    {
        MESSAGE("no ray queries on " << device->gpuInfo().name << ": nothing is checked");
        return std::nullopt;
    }
    return device;
}

template <typename T>
[[nodiscard]] BufferHandle geometryBuffer(Device& device, std::span<const T> values)
{
    BufferDesc desc;
    desc.size = values.size_bytes();
    desc.rayGeometry = true;
    desc.debugName = "test: geometry";
    const BufferHandle buffer = device.createBuffer(desc);
    REQUIRE(buffer.isValid());
    REQUIRE(device.uploadBuffer(buffer, 0, std::as_bytes(values)));
    return buffer;
}

[[nodiscard]] std::vector<Hit> trace(Device& device, AccelerationStructureHandle scene,
                                     std::span<const Ray> rays, bool stopAtHoles = false)
{
    const auto shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "ray_query_test.spv");
    REQUIRE(shader.has_value());
    kay::rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = *shader;
    pipelineDesc.entryPoint = "csMain";
    pipelineDesc.debugName = "test: rays";
    const auto pipeline = device.createComputePipeline(pipelineDesc);
    REQUIRE(pipeline.isValid());
    BufferDesc desc;
    desc.size = rays.size_bytes();
    desc.memory = MemoryType::Upload;
    desc.debugName = "test: rays";
    const BufferHandle source = device.createBuffer(desc);
    desc.size = rays.size() * sizeof(Hit);
    desc.memory = MemoryType::Readback;
    desc.debugName = "test: hits";
    const BufferHandle result = device.createBuffer(desc);
    REQUIRE(source.isValid());
    REQUIRE(result.isValid());
    std::memcpy(device.mappedMemory(source).data(), rays.data(), rays.size_bytes());
    REQUIRE(device.submitImmediate(
        [&](CommandList& commands)
        {
            TraceConstants constants;
            constants.scene = device.accelerationStructureAddress(scene);
            constants.rays = device.bufferAddress(source);
            constants.hits = device.bufferAddress(result);
            constants.count = static_cast<u32>(rays.size());
            constants.stopAtHoles = stopAtHoles ? 1 : 0;
            commands.bindPipeline(pipeline);
            commands.pushConstants(constants);
            commands.dispatch((constants.count + 15) / 16);
            commands.bufferBarriers({&result, 1});
        }));
    std::vector<Hit> hits(rays.size());
    std::memcpy(hits.data(), device.mappedMemory(result).data(), hits.size() * sizeof(Hit));
    device.destroyPipeline(pipeline);
    device.destroyBuffer(source);
    device.destroyBuffer(result);
    return hits;
}

[[nodiscard]] Ray rayFrom(const std::array<f32, 3>& origin, const std::array<f32, 3>& direction)
{
    Ray ray;
    ray.origin = origin;
    ray.direction = direction;
    return ray;
}

// A square of the plane y = 0 from (0, 0) to (1, 1), seen from above, and one at y = 1 over its half with x <
// 0.5, which is not opaque: two geometries of a mesh, whose vertices have something else after the position.
struct Squares
{
    BufferHandle vertices;
    BufferHandle indices;
    AccelerationStructureHandle mesh;
};
[[nodiscard]] Squares makeSquares(Device& device)
{
    const std::array<std::array<f32, 5>, 8> vertices = {{{0.0f, 0.0f, 0.0f, 9.0f, 9.0f},
                                                         {1.0f, 0.0f, 0.0f, 9.0f, 9.0f},
                                                         {1.0f, 0.0f, 1.0f, 9.0f, 9.0f},
                                                         {0.0f, 0.0f, 1.0f, 9.0f, 9.0f},
                                                         {0.0f, 1.0f, 0.0f, 9.0f, 9.0f},
                                                         {0.5f, 1.0f, 0.0f, 9.0f, 9.0f},
                                                         {0.5f, 1.0f, 1.0f, 9.0f, 9.0f},
                                                         {0.0f, 1.0f, 1.0f, 9.0f, 9.0f}}};
    const std::array<u32, 12> indices = {0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6};
    Squares squares;
    squares.vertices = geometryBuffer<std::array<f32, 5>>(device, vertices);
    squares.indices = geometryBuffer<u32>(device, indices);
    RayGeometry floor;
    floor.vertices = squares.vertices;
    floor.vertexStride = sizeof(vertices[0]);
    floor.vertexCount = static_cast<u32>(vertices.size());
    floor.indices = squares.indices;
    floor.indexCount = 6;
    RayGeometry net = floor;
    net.firstIndex = 6;
    net.opaque = false;
    const std::array<RayGeometry, 2> geometries = {floor, net};
    squares.mesh = device.createRayMesh(geometries, "test: squares");
    REQUIRE(squares.mesh.isValid());
    return squares;
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

} // namespace

TEST_CASE("rhi::Device: ray queries are there only for who asks")
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    const std::optional<Device> device = Device::create(desc);
    REQUIRE(device.has_value());
    CHECK_FALSE(device->rayQueriesSupported());
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: ray queries find the nearest triangle, its place and its side")
{
    std::optional<Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    const Squares squares = makeSquares(*device);
    // One where it is, one moved by 10 along x, one mirrored in x around x = -10 and twice as large.
    std::array<RayInstance, 3> instances;
    for (RayInstance& instance : instances)
    {
        instance.mesh = squares.mesh;
    }
    instances[0].number = 7;
    instances[1].number = 0xabcdef;
    instances[1].worldFromObject[3] = 10.0f;
    instances[2].number = 1;
    instances[2].worldFromObject = {-2.0f, 0.0f, 0.0f, -10.0f, 0.0f, 2.0f,
                                    0.0f,  0.0f, 0.0f, 0.0f,   2.0f, 0.0f};
    const AccelerationStructureHandle scene = device->createRayScene(instances, "test: scene");
    REQUIRE(scene.isValid());
    CHECK(device->isAlive(scene));
    // The buffers and, for the GPU, the commands that built it are no longer needed.
    device->destroyBuffer(squares.vertices);
    device->destroyBuffer(squares.indices);

    const std::array<Ray, 6> rays = {
        rayFrom({0.75f, 3.0f, 0.25f}, {0.0f, -1.0f, 0.0f}), // 0: the floor, from above
        rayFrom({0.25f, 3.0f, 0.75f}, {0.0f, -1.0f, 0.0f}), // 1: through the net, or stopped by it
        rayFrom({0.75f, -2.0f, 0.25f}, {0.0f, 1.0f, 0.0f}), // 2: the floor, from below
        rayFrom({10.75f, 3.0f, 0.5f}, {0.0f, -1.0f, 0.0f}), // 3: the second instance
        rayFrom({-11.5f, 5.0f, 0.5f}, {0.0f, -1.0f, 0.0f}), // 4: the mirrored one, from above
        rayFrom({5.0f, 3.0f, 0.5f}, {0.0f, -1.0f, 0.0f})};  // 5: between them
    const std::vector<Hit> hits = trace(*device, scene, rays);
    CHECK(hits[0].distance == doctest::Approx(3.0f));
    CHECK(hits[0].instance == 7);
    CHECK(hits[0].geometry == 0);
    CHECK(hits[0].triangle == 0);
    CHECK(hits[0].frontFace == 1);
    // The triangle (0, 2, 1): the point is 0.25 of the vertex 2 and 0.5 of the vertex 1.
    CHECK(hits[0].barycentrics[0] == doctest::Approx(0.25f));
    CHECK(hits[0].barycentrics[1] == doctest::Approx(0.5f));
    CHECK(hits[0].skipped == 0);
    CHECK(hits[1].distance == doctest::Approx(3.0f));
    CHECK(hits[1].triangle == 1);
    CHECK(hits[1].skipped >= 1); // a triangle can be shown more than once
    CHECK(hits[2].distance == doctest::Approx(2.0f));
    CHECK(hits[2].frontFace == 0);
    CHECK(hits[3].distance == doctest::Approx(3.0f));
    CHECK(hits[3].instance == 0xabcdef);
    CHECK(hits[4].distance == doctest::Approx(5.0f));
    CHECK(hits[4].instance == 1);
    CHECK(hits[4].frontFace == 1); // the front is a matter of the mesh: to mirror it changes nothing
    CHECK(hits[5].distance == -1.0f);

    const std::vector<Hit> stopped = trace(*device, scene, rays, true);
    CHECK(stopped[1].distance == doctest::Approx(2.0f));
    CHECK(stopped[1].geometry == 1);
    CHECK(stopped[0].distance == doctest::Approx(3.0f));

    device->destroyAccelerationStructure(scene);
    CHECK_FALSE(device->isAlive(scene));
    device->destroyAccelerationStructure(scene); // stale: ignored
    device->destroyAccelerationStructure(squares.mesh);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: ray queries in a scene without instances, and structures that the device destroys")
{
    std::optional<Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    const AccelerationStructureHandle empty = device->createRayScene({}, "test: empty");
    REQUIRE(empty.isValid());
    const std::array<Ray, 1> rays = {rayFrom({0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f})};
    CHECK(trace(*device, empty, rays)[0].distance == -1.0f);

    const u64 before = device->memoryStats().videoMemoryUsed;
    CHECK(device->isAlive(makeSquares(*device).mesh));
    CHECK(device->memoryStats().videoMemoryUsed > before); // it is counted
    checkNoMessages(*device);
    // The rest goes with the device.
}

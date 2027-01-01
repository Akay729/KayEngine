// SPDX-License-Identifier: MIT
// kay::bake::ReflectionCapture: the picture all around a point is where the things around it are.
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/bake/ReflectionCapture.h"
#include "kay/core/Types.h"
#include "kay/math/Cubemap.h"
#include "kay/math/Math.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Device.h"

using kay::f32;
using kay::u32;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;

namespace
{

// A black ball with a radius of 1 meter that glows with `luminance` in cd/m².
[[nodiscard]] kay::assets::SceneAsset glowingBall(f32 luminance)
{
    kay::assets::SceneAsset asset;
    kay::assets::Material& material = asset.materials.emplace_back();
    material.baseColorFactor = {0.0f, 0.0f, 0.0f, 1.0f};
    material.metallicFactor = 0.0f;
    material.emissiveFactor = {1.0f, 1.0f, 1.0f};
    material.emissiveStrength = luminance;
    kay::assets::Mesh ball = kay::assets::makeSphere(1.0f, 64, 32);
    kay::assets::SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.name = "test: ball";
    mesh.vertices = std::move(ball.vertices);
    mesh.indices.assign(ball.indices.begin(), ball.indices.end());
    kay::assets::MeshPart& part = mesh.parts.emplace_back();
    part.indexCount = static_cast<u32>(mesh.indices.size());
    part.material = 0;
    kay::assets::computeBounds(mesh);
    return asset;
}

} // namespace

TEST_CASE(
    "bake::ReflectionCapture: what is around a point is in its direction, as large and as bright as it is")
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    std::optional<kay::rhi::Device> device = kay::rhi::Device::create(desc);
    REQUIRE(device.has_value());
    {
        // A ball for each face, never in its middle; the second and the fifth are across an edge.
        constexpr std::array<Vec3, 6> kDirections = {Vec3(1.0f, 0.3f, -0.2f), Vec3(-1.0f, 0.4f, 1.0f),
                                                     Vec3(0.2f, 1.0f, 0.35f), Vec3(-0.3f, -1.0f, 0.1f),
                                                     Vec3(0.3f, -1.0f, 1.0f), Vec3(0.25f, -0.35f, -1.0f)};
        constexpr f32 kDistance = 2.0f;
        constexpr f32 kRadius = 0.2f;
        constexpr u32 kSide = 64;
        const Vec3 eye(3.0f, 1.5f, -2.0f);
        const auto luminanceOf = [](usize ball)
        {
            return std::exp2(static_cast<f32>(ball));
        };

        kay::render::GpuAssets assets(*device);
        const kay::render::GpuLightmaps noLightmaps(*device);
        kay::render::RenderView view;
        view.background = Vec3(0.0f);
        for (usize i = 0; i < kDirections.size(); ++i)
        {
            const std::optional<u32> mesh = assets.addAsset(glowingBall(luminanceOf(i)));
            REQUIRE(mesh.has_value());
            view.instances.emplace_back(
                *mesh,
                glm::scale(glm::translate(Mat4(1.0f), eye + glm::normalize(kDirections[i]) * kDistance),
                           Vec3(kRadius)));
        }
        std::optional<kay::bake::ReflectionCapture> capture =
            kay::bake::ReflectionCapture::create(*device, assets, KAY_SHADER_DIR);
        REQUIRE(capture.has_value());
        const std::optional<std::vector<Vec3>> picture = capture->draw(view, noLightmaps, eye, kSide);
        REQUIRE(picture.has_value());
        REQUIRE(picture->size() == usize{kSide} * kSide * kay::math::kCubeFaceCount);

        // Where each ball is in the picture: the mean direction of its light, and how much of it there is.
        std::array<Vec3, kDirections.size()> sums{};
        for (usize i = 0; i < picture->size(); ++i)
        {
            const auto inFace = static_cast<u32>(i % (usize{kSide} * kSide));
            const u32 x = inFace % kSide;
            const u32 y = inFace / kSide;
            const Vec3 direction =
                kay::math::cubeDirection(static_cast<u32>(i / (usize{kSide} * kSide)),
                                         (static_cast<f32>(x) + 0.5f) / static_cast<f32>(kSide),
                                         (static_cast<f32>(y) + 0.5f) / static_cast<f32>(kSide));
            const Vec3 light = direction * (*picture)[i].y * kay::math::cubeTexelSolidAngle(x, y, kSide);
            for (usize ball = 0; ball < kDirections.size(); ++ball)
            {
                if (glm::dot(direction, glm::normalize(kDirections[ball])) > 0.98f)
                {
                    sums[ball] += light;
                }
            }
        }
        const f32 cosine = std::sqrt(1.0f - kRadius * kRadius / (kDistance * kDistance));
        const f32 solidAngle = 2.0f * kay::math::kPi * (1.0f - cosine);
        for (usize ball = 0; ball < kDirections.size(); ++ball)
        {
            CAPTURE(ball);
            CHECK(glm::distance(glm::normalize(sums[ball]), glm::normalize(kDirections[ball])) < 0.005f);
            CHECK(glm::length(sums[ball]) == doctest::Approx(luminanceOf(ball) * solidAngle).epsilon(0.03));
        }
    }
    CHECK(device->validationMessageCount() == 0);
}

// SPDX-License-Identifier: MIT
// The sandbox's bridge between scene and render (sandbox/src/SceneView.h, compiled into the tests): what a
// RenderView holds after fillRenderView.
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "SceneView.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/math/Math.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Scene.h"
#include "kay/scene/VisibleCells.h"
#include "scene/TestCells.h"

namespace
{

using kay::f32;
using kay::assets::LightType;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::RenderInstance;
using kay::render::RenderView;
using kay::scene::Entity;
using kay::scene::LightSource;
using kay::scene::MeshInstance;
using kay::scene::Scene;
using kay::scene::Transform;

void checkNear(const Vec3& actual, const Vec3& expected)
{
    CHECK(actual.x == doctest::Approx(expected.x));
    CHECK(actual.y == doctest::Approx(expected.y));
    CHECK(actual.z == doctest::Approx(expected.z));
}

[[nodiscard]] Entity createEntity(Scene& scene, Entity parent, const Mat4& local)
{
    kay::scene::EntityDesc desc;
    desc.parent = parent;
    desc.transform = local;
    return scene.createEntity(desc);
}

} // namespace

TEST_CASE("sandbox::fillRenderView: the camera, instances and lights of the scene, in world space")
{
    Scene scene;
    scene.camera().position = Vec3(1.0f, 2.0f, 3.0f);
    scene.camera().lookAt(Vec3(0.0f));
    scene.camera().nearPlane = 0.05f;
    scene.camera().aperture = 4.0f;
    const Entity parent = createEntity(scene, {}, glm::translate(Mat4(1.0f), Vec3(2.0f, 0.0f, 0.0f)));
    const Entity child = createEntity(scene, parent, glm::translate(Mat4(1.0f), Vec3(0.0f, 1.0f, 0.0f)));
    scene.world().add(parent, MeshInstance(3));
    scene.world().add(child, MeshInstance(4));
    // A spot light 4 m up, turned to shine down: its -Z axis becomes -Y. The scale lengthens the axis, and
    // the direction must still come out of unit length.
    const Entity lamp =
        createEntity(scene, {},
                     glm::translate(Mat4(1.0f), Vec3(0.0f, 4.0f, 0.0f)) *
                         glm::rotate(Mat4(1.0f), kay::math::radians(-90.0f), Vec3(1.0f, 0.0f, 0.0f)) *
                         glm::scale(Mat4(1.0f), Vec3(2.0f)));
    kay::assets::Light spot;
    spot.type = LightType::Spot;
    spot.color = {1.0f, 0.5f, 0.25f};
    spot.intensity = 100.0f;
    spot.range = 10.0f;
    spot.innerConeAngle = 0.2f;
    spot.outerConeAngle = 0.5f;
    scene.world().add(lamp, LightSource(spot));
    scene.updateTransforms();

    // What a previous frame left is cleared.
    RenderView view;
    view.instances.push_back(RenderInstance{99, Mat4(1.0f)});
    view.background = Vec3(1.0f);
    view.deltaSeconds = 1.0f;
    const f32 aspect = 16.0f / 9.0f;
    kay::sandbox::fillRenderView(scene, aspect, view);

    CHECK(view.camera.view == scene.camera().viewMatrix());
    CHECK(view.camera.projection == scene.camera().projectionMatrix(aspect));
    checkNear(view.camera.position, {1.0f, 2.0f, 3.0f});
    CHECK(view.camera.nearPlane == 0.05f);
    // The exposure value of the camera: f/4 lets in half the light of the default f/2.8.
    CHECK(view.camera.ev100 == scene.camera().ev100());
    CHECK(view.camera.ev100 == doctest::Approx(kay::scene::Camera{}.ev100() + 1.03f).epsilon(0.001));
    // The background and the time are the program's: the scene has none.
    CHECK(view.background == Vec3(0.0f));
    CHECK(view.deltaSeconds == 0.0f);

    REQUIRE(view.instances.size() == 2);
    std::vector<RenderInstance> instances = view.instances;
    std::sort(instances.begin(), instances.end(),
              [](const RenderInstance& a, const RenderInstance& b) { return a.mesh < b.mesh; });
    CHECK(instances[0].mesh == 3);
    checkNear(Vec3(instances[0].world[3]), {2.0f, 0.0f, 0.0f});
    CHECK(instances[1].mesh == 4);
    checkNear(Vec3(instances[1].world[3]), {2.0f, 1.0f, 0.0f});

    REQUIRE(view.lights.size() == 1);
    const kay::render::RenderLight& light = view.lights[0];
    CHECK(light.type == LightType::Spot);
    checkNear(light.position, {0.0f, 4.0f, 0.0f});
    checkNear(light.direction, {0.0f, -1.0f, 0.0f});
    checkNear(light.color, {1.0f, 0.5f, 0.25f});
    CHECK(light.intensity == doctest::Approx(100.0f));
    CHECK(light.range == doctest::Approx(10.0f));
    CHECK(light.innerConeAngle == doctest::Approx(0.2f));
    CHECK(light.outerConeAngle == doctest::Approx(0.5f));

    // A frame later, after the parent moved: the view follows, without growing.
    scene.world().get<Transform>(parent)->set(glm::translate(Mat4(1.0f), Vec3(-2.0f, 0.0f, 0.0f)));
    scene.updateTransforms();
    kay::sandbox::fillRenderView(scene, aspect, view);
    REQUIRE(view.instances.size() == 2);
    REQUIRE(view.lights.size() == 1);
    for (const RenderInstance& instance : view.instances)
    {
        CHECK(instance.world[3].x == doctest::Approx(-2.0f));
    }
}

TEST_CASE("sandbox::fillRenderView: each instance carries where its entity was in the frame before")
{
    Scene scene;
    const Entity parent = createEntity(scene, {}, glm::translate(Mat4(1.0f), Vec3(1.0f, 0.0f, 0.0f)));
    const Entity child = createEntity(scene, parent, glm::translate(Mat4(1.0f), Vec3(0.0f, 1.0f, 0.0f)));
    scene.world().add(child, MeshInstance(5));
    scene.updateTransforms();
    RenderView view;
    kay::sandbox::fillRenderView(scene, 1.0f, view);
    REQUIRE(view.instances.size() == 1);
    // Nothing has moved yet.
    REQUIRE(view.instances[0].previousWorld.has_value());
    CHECK(*view.instances[0].previousWorld == view.instances[0].world);

    // The parent moves 0.5 m along z: the child was where it stood before.
    scene.world().get<Transform>(parent)->set(glm::translate(Mat4(1.0f), Vec3(1.0f, 0.0f, 0.5f)));
    scene.updateTransforms();
    kay::sandbox::fillRenderView(scene, 1.0f, view);
    REQUIRE(view.instances.size() == 1);
    checkNear(Vec3(view.instances[0].world[3]), {1.0f, 1.0f, 0.5f});
    REQUIRE(view.instances[0].previousWorld.has_value());
    checkNear(Vec3((*view.instances[0].previousWorld)[3]), {1.0f, 1.0f, 0.0f});
}

TEST_CASE("sandbox::fillRenderView: only what is in the cells that the camera sees")
{
    // An object and a lamp that reaches 1 m in the middle of each of the three rooms, the number of the mesh
    // being that of the room, and an object outside of them.
    kay::assets::SceneAsset level = kay::tests::threeRooms();
    Scene scene;
    static_cast<void>(scene.addAsset(level));
    const kay::math::Aabb box{Vec3(-0.5f), Vec3(0.5f)};
    std::vector<Entity> lamps;
    for (kay::u32 room = 0; room < 3; ++room)
    {
        const Entity entity =
            createEntity(scene, {}, glm::translate(Mat4(1.0f), scene.cells().cells()[room].bounds.center()));
        scene.world().add(entity, MeshInstance(room, box));
        kay::assets::Light lamp;
        lamp.type = LightType::Spot;
        lamp.range = 1.0f;
        lamp.intensity = static_cast<f32>(room + 1);
        scene.world().add(entity, LightSource(lamp));
        lamps.push_back(entity);
    }
    scene.world().add(createEntity(scene, {}, glm::translate(Mat4(1.0f), Vec3(50.0f, 0.0f, 0.0f))),
                      MeshInstance(3, box));
    scene.updateTransforms();

    RenderView view;
    kay::scene::VisibleCells visible;
    kay::sandbox::HiddenFromView hidden;
    // The meshes in the view, "s" after those for the shadow alone, and then the lights.
    const auto seen = [&](const Vec3& target)
    {
        scene.camera().position = Vec3(2.0f, 1.0f, 1.5f); // in a, in front of the doors
        scene.camera().lookAt(target);
        visible.update(scene.cells(), scene.camera().position,
                       scene.camera().projectionMatrix(1.0f) * scene.camera().viewMatrix());
        hidden = kay::sandbox::fillRenderView(scene, 1.0f, view, &visible);
        std::vector<std::string> names;
        for (const RenderInstance& instance : view.instances)
        {
            names.push_back(std::to_string(instance.mesh) + (instance.shadowOnly ? "s" : ""));
        }
        std::ranges::sort(names);
        std::string text;
        for (const std::string& name : names)
        {
            text += name;
        }
        text += " ";
        for (const kay::render::RenderLight& light : view.lights)
        {
            text += std::to_string(static_cast<int>(light.intensity) - 1);
        }
        return text;
    };
    const Vec3 throughTheDoors(10.0f, 1.0f, 1.5f);
    const Vec3 toTheWall(-2.0f, 1.0f, 1.5f);
    CHECK(seen(throughTheDoors) == "0123 012");
    CHECK(hidden.instances + hidden.lights + hidden.shadowOnly == 0);
    CHECK(seen(toTheWall) == "03 0");
    CHECK(hidden.instances == 2);
    CHECK(hidden.lights == 2);
    CHECK(hidden.shadowOnly == 0);
    // Without the cells, or before their first update, everything is there.
    kay::sandbox::fillRenderView(scene, 1.0f, view);
    CHECK(view.instances.size() == 4);
    CHECK(view.lights.size() == 3);
    visible.showEverything();
    hidden = kay::sandbox::fillRenderView(scene, 1.0f, view, &visible);
    CHECK(view.instances.size() == 4);
    CHECK(hidden.instances == 0);

    // The lamp of the first room casts a shadow and reaches into the second: what is there can stop its
    // light on the way back, and stays for the shadow map. What is in the third cannot.
    kay::assets::Light& first = scene.world().get<LightSource>(lamps[0])->light;
    first.castsShadow = true;
    first.range = 3.0f;
    scene.updateTransforms();
    CHECK(seen(toTheWall) == "01s3 0");
    CHECK(hidden.instances == 1);
    CHECK(hidden.shadowOnly == 1);
    // One without a range reaches everywhere.
    first.range = 0.0f;
    scene.updateTransforms();
    CHECK(seen(toTheWall) == "01s2s3 0");
}

TEST_CASE("sandbox::fillRenderView: the instances and the lights of an asset, in the order of its nodes")
{
    const std::optional<kay::assets::SceneAsset> level =
        kay::import::loadGltf(std::filesystem::path(KAY_TEST_DATA_DIR) / "scene" / "data" / "level.glb");
    REQUIRE(level.has_value());
    Scene scene;
    static_cast<void>(scene.addAsset(*level));
    scene.updateTransforms();
    RenderView view;
    kay::sandbox::fillRenderView(scene, 1.0f, view);
    std::size_t instance = 0;
    std::size_t light = 0;
    std::size_t wrong = 0;
    for (const kay::assets::Node& node : level->nodes)
    {
        const Vec3 position(node.worldTransform[12], node.worldTransform[13], node.worldTransform[14]);
        if (node.mesh != kay::assets::kNoIndex)
        {
            REQUIRE(instance < view.instances.size());
            const RenderInstance& found = view.instances[instance++];
            wrong += found.mesh == node.mesh && glm::distance(Vec3(found.world[3]), position) < 0.001f &&
                             found.previousWorld == found.world
                         ? 0u
                         : 1u;
        }
        if (node.light != kay::assets::kNoIndex)
        {
            REQUIRE(light < view.lights.size());
            const kay::render::RenderLight& found = view.lights[light++];
            wrong += found.intensity == level->lights[node.light].intensity &&
                             glm::distance(found.position, position) < 0.001f
                         ? 0u
                         : 1u;
        }
    }
    CHECK(wrong == 0);
    CHECK(instance > 100);
    CHECK(instance == view.instances.size());
    CHECK(light == view.lights.size());
}

TEST_CASE("sandbox::addFallbackLight: a scene without lights gets a directional light from above")
{
    Scene scene;
    CHECK(kay::sandbox::addFallbackLight(scene));
    CHECK(scene.world().store<LightSource>().size() == 1);
    scene.updateTransforms();
    RenderView view;
    kay::sandbox::fillRenderView(scene, 1.0f, view);
    REQUIRE(view.lights.size() == 1);
    const kay::render::RenderLight& light = view.lights[0];
    CHECK(light.type == LightType::Directional);
    CHECK(light.intensity == kay::sandbox::kFallbackLightIlluminance);
    checkNear(light.color, {1.0f, 1.0f, 1.0f});
    // It shines along fallbackLightDirection: down, toward the faces the sandbox's cube shows first.
    const Vec3 direction = kay::sandbox::fallbackLightDirection();
    CHECK(glm::length(direction) == doctest::Approx(1.0f));
    checkNear(light.direction, direction);
    CHECK(direction.y < -0.5f);
    for (const Vec3& face : {Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f)})
    {
        CHECK(glm::dot(face, -direction) > 0.0f);
    }

    // A scene that has lights, its own or the fallback one, gets no other.
    CHECK_FALSE(kay::sandbox::addFallbackLight(scene));
    CHECK(scene.world().store<LightSource>().size() == 1);
}

TEST_CASE("sandbox::addLightCircle: point lights on a circle around a point, with the intensity shared")
{
    Scene scene;
    const Vec3 center(1.0f, 1.6f, -2.0f);
    kay::sandbox::addLightCircle(scene, center, 8);
    CHECK(scene.world().store<LightSource>().size() == 8);
    scene.updateTransforms();
    RenderView view;
    kay::sandbox::fillRenderView(scene, 1.0f, view);
    REQUIRE(view.lights.size() == 8);
    f32 total = 0.0f;
    for (const kay::render::RenderLight& light : view.lights)
    {
        CHECK(light.type == LightType::Point);
        CHECK(light.range == 0.0f);
        CHECK(light.position.y == doctest::Approx(center.y));
        CHECK(glm::length(light.position - center) == doctest::Approx(kay::sandbox::kLightCircleRadius));
        total += light.intensity;
    }
    CHECK(total == doctest::Approx(kay::sandbox::kLightCircleIntensity));
    // A scene with these lights gets no fallback light.
    CHECK_FALSE(kay::sandbox::addFallbackLight(scene));
}

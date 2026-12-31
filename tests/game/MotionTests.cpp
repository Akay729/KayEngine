// SPDX-License-Identifier: MIT
// What the game moves: fixed steps, and the frames drawn between them.
#include <cmath>
#include <initializer_list>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/game/SceneView.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Scene.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::game::beginStep;
using kay::game::interpolateMotion;
using kay::game::Motion;
using kay::math::Mat4;
using kay::math::Pose;
using kay::math::Vec3;
using kay::scene::Entity;
using kay::scene::Scene;
using kay::scene::Transform;
using kay::scene::WorldTransform;

[[nodiscard]] Pose at(f32 x)
{
    Pose pose;
    pose.position.x = x;
    return pose;
}

// An entity at `x` that the game moves.
[[nodiscard]] Entity createMoving(Scene& scene, f32 x)
{
    kay::scene::EntityDesc desc;
    desc.transform = at(x).matrix();
    const Entity entity = scene.createEntity(desc);
    scene.world().add(entity, Motion(desc.transform));
    return entity;
}

// Where the scene draws it.
[[nodiscard]] f32 drawnX(const Scene& scene, Entity entity)
{
    return scene.world().get<WorldTransform>(entity)->matrix()[3].x;
}

} // namespace

TEST_CASE("game::Motion: a frame is drawn between the last two steps")
{
    Scene scene;
    kay::game::registerComponents(scene.world());
    const Entity entity = createMoving(scene, 1.0f);
    const auto frame = [&](f32 alpha)
    {
        interpolateMotion(scene.world(), alpha);
        scene.updateTransforms();
        return drawnX(scene, entity);
    };
    CHECK(frame(0.7f) == 1.0f);

    beginStep(scene.world());
    scene.world().get<Motion>(entity)->move(at(3.0f));
    CHECK(frame(0.0f) == doctest::Approx(1.0f));
    CHECK(frame(0.25f) == doctest::Approx(1.5f));
    CHECK(frame(0.75f) == doctest::Approx(2.5f));
    // Where the frame before drew it, for the velocity: also when no step has run in between.
    CHECK(scene.world().get<WorldTransform>(entity)->previous()[3].x == doctest::Approx(1.5f));

    beginStep(scene.world());
    scene.world().get<Motion>(entity)->move(at(4.0f));
    CHECK(frame(0.5f) == doctest::Approx(3.5f));
    // A step that does not move it: it arrives, and stands still.
    beginStep(scene.world());
    CHECK(frame(0.5f) == 4.0f);
    CHECK(scene.world().get<WorldTransform>(entity)->moved());
    beginStep(scene.world());
    CHECK(frame(0.25f) == 4.0f);
    CHECK_FALSE(scene.world().get<WorldTransform>(entity)->moved()); // the scene has nothing to compute
    CHECK(scene.world().get<WorldTransform>(entity)->previous()[3].x == 4.0f);

    // A teleport is not a movement: no frame shows it halfway.
    scene.world().get<Motion>(entity)->place(at(20.0f));
    CHECK(frame(0.5f) == 20.0f);
}

TEST_CASE("game::Motion: the rotation turns at a constant rate, and children follow")
{
    Scene scene;
    kay::game::registerComponents(scene.world());
    const Entity entity = createMoving(scene, 0.0f);
    kay::scene::EntityDesc desc;
    desc.parent = entity;
    desc.transform = at(1.0f).matrix();
    const Entity child = scene.createEntity(desc);

    beginStep(scene.world());
    Pose turned;
    turned.rotation = glm::angleAxis(kay::math::radians(90.0f), Vec3(0.0f, 1.0f, 0.0f));
    scene.world().get<Motion>(entity)->move(turned);
    interpolateMotion(scene.world(), 1.0f / 3.0f);
    scene.updateTransforms();
    // 30 degrees around +Y, from +X towards -Z.
    const Vec3 position(scene.world().get<WorldTransform>(child)->matrix()[3]);
    CHECK(position.x == doctest::Approx(std::cos(kay::math::radians(30.0f))));
    CHECK(position.z == doctest::Approx(-0.5f));
}

TEST_CASE("game::Motion: what the program placed is not touched until it moves")
{
    Scene scene;
    kay::game::registerComponents(scene.world());
    const Entity furniture = scene.createEntity({"Table", {}, at(5.0f).matrix()});
    const Entity moving = createMoving(scene, 0.0f);
    // A component without a Transform, or on an entity destroyed since: nothing to draw.
    const Entity placeless = scene.world().create();
    scene.world().add(placeless, Motion(at(1.0f)));
    scene.updateTransforms();
    beginStep(scene.world());
    scene.world().get<Motion>(moving)->move(at(1.0f));
    scene.world().get<Motion>(placeless)->move(at(2.0f));
    interpolateMotion(scene.world(), 0.5f);
    scene.updateTransforms();
    CHECK_FALSE(scene.world().get<WorldTransform>(furniture)->moved());
    CHECK(drawnX(scene, furniture) == 5.0f);
    CHECK(drawnX(scene, moving) == doctest::Approx(0.5f));
    scene.world().destroy(moving);
    beginStep(scene.world());
    interpolateMotion(scene.world(), 0.5f);
}

TEST_CASE("game: the same inputs give the same game at every frame rate")
{
    // A ball with a velocity and gravity, pushed while the player holds a key: a state that depends on how
    // long the steps are, and how many.
    struct Result
    {
        Pose pose;
        u64 steps = 0;
        f32 drawn = 0.0f;
    };
    const auto play = [](u32 framesPerSecond)
    {
        Scene scene;
        kay::game::registerComponents(scene.world());
        const Entity ball = createMoving(scene, 0.0f);
        kay::game::FixedStepClock clock;
        kay::game::TimeControl control;
        Vec3 velocity(0.0f, 5.0f, 0.0f);
        const u64 second = 1'000'000'000ull;
        for (u64 frame = 0; frame < framesPerSecond; ++frame)
        {
            const u64 length = second * (frame + 1) / framesPerSecond - second * frame / framesPerSecond;
            for (u32 step = clock.advance(length, control); step > 0; --step)
            {
                beginStep(scene.world());
                Motion& motion = *scene.world().get<Motion>(ball);
                velocity += Vec3(2.0f, -9.81f, 0.0f) * kay::game::kStepSeconds;
                velocity *= 0.99f;
                Pose next = motion.current();
                next.position += velocity * kay::game::kStepSeconds;
                next.rotation = glm::normalize(
                    glm::angleAxis(velocity.x * kay::game::kStepSeconds, Vec3(0.0f, 0.0f, 1.0f)) *
                    next.rotation);
                motion.move(next);
            }
            interpolateMotion(scene.world(), clock.alpha());
            scene.updateTransforms();
        }
        return Result{scene.world().get<Motion>(ball)->current(), clock.stepCount(), drawnX(scene, ball)};
    };
    const Result reference = play(60);
    CHECK(reference.steps == 59);
    CHECK(reference.pose.position.x > 0.5f);
    for (const u32 framesPerSecond : {30u, 50u, 144u, 500u})
    {
        CAPTURE(framesPerSecond);
        const Result result = play(framesPerSecond);
        CHECK(result.steps == reference.steps);
        CHECK((result.pose == reference.pose)); // to the last bit
        CHECK(result.drawn == doctest::Approx(reference.drawn));
    }
}

TEST_CASE("game: the copy for render has where a moving object was drawn in the frame before")
{
    Scene scene;
    kay::game::registerComponents(scene.world());
    const Entity entity = createMoving(scene, 0.0f);
    scene.world().add(entity, kay::scene::MeshInstance(0));
    kay::render::RenderView view;
    beginStep(scene.world());
    scene.world().get<Motion>(entity)->move(at(1.0f));
    for (const f32 alpha : {0.25f, 0.5f})
    {
        interpolateMotion(scene.world(), alpha);
        scene.updateTransforms();
        kay::game::fillRenderView(scene, 1.0f, view);
    }
    REQUIRE(view.instances.size() == 1);
    CHECK(view.instances[0].world[3].x == doctest::Approx(0.5f));
    REQUIRE(view.instances[0].previousWorld.has_value());
    CHECK((*view.instances[0].previousWorld)[3].x == doctest::Approx(0.25f));
}

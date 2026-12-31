// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "audio/AudioFixture.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
#include "kay/game/Character.h"
#include "kay/game/ContactSounds.h"
#include "kay/game/Motion.h"
#include "kay/math/Math.h"
#include "kay/physics/Surface.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

using namespace kay;
using kay::game::ContactSounds;
using kay::math::Vec3;
using kay::physics::BodyMotion;
using kay::physics::CollisionLayer;
using kay::physics::CollisionShape;
using kay::physics::surfaceId;

namespace
{

// Somewhere to walk, 60 by 60 m, whose top is at y = 0, with the events of a test.
struct Place
{
    tests::PhysicsFixture physics;
    tests::EventsFixture sounds;
    scene::Scene scene;
    ContactSounds contacts;

    Place(std::string_view events, std::string_view floor) : sounds(events), contacts(*sounds.player)
    {
        game::registerComponents(scene.world());
        add(Vec3(30.0f, 0.5f, 30.0f), {0.0f, -0.5f, 0.0f}, floor, 0.0f);
    }

    scene::Entity add(const Vec3& halfExtents, const Vec3& position, std::string_view surface, f32 mass)
    {
        scene::EntityDesc desc;
        desc.transform = glm::translate(math::Mat4(1.0f), position);
        const scene::Entity entity = scene.createEntity(desc);
        physics::BodyDesc body;
        body.shape = CollisionShape::box(halfExtents, Vec3(0.0f), surfaceId(surface));
        body.motion = mass > 0.0f ? BodyMotion::Dynamic : BodyMotion::Static;
        body.layer = mass > 0.0f ? CollisionLayer::Dynamic : CollisionLayer::Static;
        body.mass = mass;
        REQUIRE(game::addBody(scene.world(), physics.world, entity, body));
        return entity;
    }
    game::Character& addWalker(const Vec3& feet)
    {
        scene::EntityDesc desc;
        desc.transform = glm::translate(math::Mat4(1.0f), feet);
        const scene::Entity entity = scene.createEntity(desc);
        game::addCharacter(scene.world(), physics.world, entity);
        return *scene.world().get<game::Character>(entity);
    }
    void run(u32 steps)
    {
        for (u32 i = 0; i < steps; ++i)
        {
            game::beginStep(scene.world());
            game::stepPhysics(scene.world(), physics.world);
            contacts.play(scene.world(), physics.world);
        }
        sounds.player->update();
    }
    // Lets a cube fall from 0.8 m, up to its first hit: then it bounces.
    void drop(std::string_view surface, f32 mass)
    {
        add(Vec3(0.2f), {0.0f, 1.0f, 0.0f}, surface, mass);
        const u32 before = sounds.player->instanceCount();
        for (u32 i = 0; i < 120 && sounds.player->instanceCount() == before; ++i)
        {
            run(1);
        }
    }
};

} // namespace

TEST_CASE("game::ContactSounds: who walks is heard at every step of the way")
{
    Place place(R"("Footstep.wood": {"sounds": ["long.wav"]}, "Footstep": {"sounds": ["long.wav"]},
                   "Landing.wood": {"sounds": ["long.wav"]})",
                "wood");
    game::Character& walker = place.addWalker({0.0f, 0.0f, 20.0f});
    place.run(10);
    CHECK(place.sounds.player->instanceCount() == 0); // it stands still

    // 24 m at 3 m/s: a footstep every 1.3 m or so.
    walker.setInput({.move = {0.0f, 1.0f}});
    const f32 stride = walker.movement().walkSpeed / 2.3f;
    place.run(8 * 60);
    const auto steps = static_cast<f32>(place.sounds.playing("Footstep.wood").size());
    CHECK(steps == doctest::Approx(24.0f / stride).epsilon(0.06));
    CHECK(place.sounds.playing("Footstep").empty()); // that one is for the other surfaces
    CHECK(place.sounds.playing("Landing.wood").empty());
    CHECK(place.sounds.playing("Footstep.wood").front().loudness ==
          doctest::Approx(ContactSounds::footstepVolume(3.0f)).epsilon(0.02));

    walker.setInput({.jump = true});
    place.run(90);
    REQUIRE(place.sounds.playing("Landing.wood").size() == 1);
    // From 1 m it comes back at 4.4 m/s.
    CHECK(place.sounds.playing("Landing.wood").front().loudness ==
          doctest::Approx(ContactSounds::landingVolume(4.43f)).epsilon(0.05));
}

TEST_CASE("game::ContactSounds: a hit has the sounds of what has met")
{
    Place place(R"("Hit.wood": {"sounds": ["long.wav"]}, "Hit.metal": {"sounds": ["long.wav"]},
                   "Hit": {"sounds": ["long.wav"]})",
                "wood");
    place.drop("metal", 2.0f);
    CHECK(place.sounds.playing("Hit.metal").size() == 1);
    CHECK(place.sounds.playing("Hit.wood").size() == 1);
    CHECK(place.sounds.playing("Hit").empty());
    // 2 kg at 4 m/s.
    CHECK(place.sounds.playing("Hit.metal").front().loudness ==
          doctest::Approx(ContactSounds::hitVolume(8.0f)).epsilon(0.1));
}

TEST_CASE("game::ContactSounds: the same surface twice sounds once, and one without an event as the others")
{
    Place place(R"("Hit.wood": {"sounds": ["long.wav"]}, "Hit": {"sounds": ["long.wav"]})", "wood");
    std::string_view surface;
    usize others = 0;
    SUBCASE("wood on wood")
    {
        surface = "wood";
    }
    SUBCASE("something else on wood")
    {
        surface = "jelly";
        others = 1;
    }
    SUBCASE("nobody has said what on wood")
    {
        surface = "";
        others = 1;
    }
    place.drop(surface, 10.0f);
    CHECK(place.sounds.playing("Hit.wood").size() == 1);
    CHECK(place.sounds.playing("Hit").size() == others);
}

TEST_CASE("game::ContactSounds: without events there is silence")
{
    // Names that only begin like the others.
    Place place(R"("Footsteps": {"sounds": ["short.wav"]}, "Hit.": {"sounds": ["short.wav"]})", "wood");
    place.drop("wood", 10.0f);
    CHECK(place.sounds.player->instanceCount() == 0);
}

TEST_CASE("game::ContactSounds: many at once ask for no memory, and keep to the limits of their events")
{
    Place place(R"("Footstep": {"sounds": ["long.wav"], "maxInstances": 2},
                   "Hit": {"sounds": ["long.wav"], "maxInstances": 4, "whenFull": "stop-quietest"})",
                "wood");
    game::Character& walker = place.addWalker({0.0f, 0.0f, 5.0f});
    for (u32 i = 0; i < 20; ++i)
    {
        place.add(Vec3(0.2f), {-4.0f + static_cast<f32>(i % 5), 1.0f + 0.5f * static_cast<f32>(i / 5), 0.0f},
                  "wood", 10.0f);
    }
    place.run(30);
    game::CharacterInput input{.move = {0.0f, 1.0f}};
    const tests::AllocationCounter allocations;
    for (u32 i = 0; i < 8; ++i)
    {
        input.yaw += math::kPi; // back and forth
        walker.setInput(input);
        place.run(30);
    }
    CHECK(allocations.count() == 0);
    CHECK(place.sounds.playing("Footstep").size() == 2);
    CHECK(place.sounds.playing("Hit").size() == 4);
}

TEST_CASE("game::ContactSounds: harder is louder")
{
    CHECK(ContactSounds::footstepVolume(0.0f) == 0.0f);
    CHECK(ContactSounds::footstepVolume(1.5f) < ContactSounds::footstepVolume(3.0f));
    CHECK(ContactSounds::footstepVolume(5.5f) == 1.0f);
    CHECK(ContactSounds::footstepVolume(9.0f) == 1.0f);
    CHECK(ContactSounds::landingVolume(3.0f) == doctest::Approx(0.5f));
    CHECK(ContactSounds::landingVolume(20.0f) == 1.0f);
    CHECK(ContactSounds::hitVolume(0.5f) > 0.1f);
    CHECK(ContactSounds::hitVolume(5.0f) == doctest::Approx(0.5f));
    CHECK(ContactSounds::hitVolume(500.0f) == 1.0f);
}

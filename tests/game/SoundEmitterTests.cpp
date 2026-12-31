// SPDX-License-Identifier: MIT
#include <optional>
#include <utility>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "audio/AudioFixture.h"
#include "kay/core/Types.h"
#include "kay/game/Motion.h"
#include "kay/game/SoundEmitter.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Components.h"
#include "kay/scene/Scene.h"

using namespace kay;
using kay::game::SoundEmitter;
using kay::math::Vec3;

namespace
{

// Every event is at 1 up to 1 m, and at nothing from 11 m: 0.1 less for each meter. Who listens is where the
// world has its origin, until the test moves the camera.
struct Place
{
    tests::EventsFixture sounds;
    scene::Scene scene;
    scene::Camera camera;

    explicit Place(std::string_view events) : sounds(events) { game::registerComponents(scene.world()); }

    scene::Entity add(std::string_view event, const Vec3& position, const Vec3& offset = Vec3(0.0f),
                      scene::Entity parent = {})
    {
        scene::EntityDesc desc;
        desc.transform = glm::translate(math::Mat4(1.0f), position);
        desc.parent = parent;
        const scene::Entity entity = scene.createEntity(desc);
        const std::optional<audio::SoundEventId> id = sounds.player->find(event);
        REQUIRE(id.has_value());
        scene.world().add(entity, SoundEmitter(*sounds.player, *id, offset));
        return entity;
    }
    void frame(f64 seconds = 0.02)
    {
        game::updateSounds(scene.world(), *sounds.player, camera);
        sounds.player->update();
        sounds.mixer->update();
        static_cast<void>(tests::render(*sounds.mixer, seconds));
    }
    [[nodiscard]] f32 loudness(std::string_view event) const
    {
        const auto infos = sounds.playing(event);
        REQUIRE(infos.size() == 1);
        return infos.front().loudness;
    }
};

constexpr std::string_view kLoop =
    R"("Fan": {"sounds": ["long.wav"], "distance": [1, 11], "attenuation": "linear", "loops": true})";

} // namespace

TEST_CASE("game::SoundEmitter: the sound is where the entity is, and ends with it")
{
    Place place(kLoop);
    const scene::Entity parent = place.scene.createEntity({});
    const scene::Entity fan = place.add("Fan", {3.0f, 0.0f, 0.0f}, {0.0f, 4.0f, 0.0f}, parent);
    CHECK(place.sounds.player->instanceCount() == 0);
    place.frame();
    CHECK(place.scene.world().get<SoundEmitter>(fan)->isPlaying());
    CHECK(place.loudness("Fan") == doctest::Approx(0.6f)); // 5 m from there

    // What carries it moves, then who listens.
    place.scene.world().get<scene::Transform>(parent)->set(
        glm::translate(math::Mat4(1.0f), Vec3(-3.0f, 0.0f, 0.0f)));
    place.frame();
    CHECK(place.loudness("Fan") == doctest::Approx(0.7f));
    place.camera.position = {0.0f, 12.0f, 0.0f};
    place.frame();
    CHECK(place.loudness("Fan") == doctest::Approx(0.3f));
    place.scene.world().get<SoundEmitter>(fan)->setVolume(0.5f);
    place.frame();
    CHECK(place.loudness("Fan") == doctest::Approx(0.15f));

    place.scene.world().destroy(fan);
    place.frame();
    CHECK(place.sounds.player->instanceCount() == 0);
}

TEST_CASE("game::SoundEmitter: a sound that moves to another component goes on")
{
    Place place(kLoop);
    std::optional<SoundEmitter> first;
    const scene::Entity fan = place.add("Fan", Vec3(0.0f));
    place.frame();
    first.emplace(std::move(*place.scene.world().get<SoundEmitter>(fan)));
    place.scene.world().destroy(fan);
    CHECK(first->isPlaying());
    CHECK(place.sounds.player->instanceCount() == 1);
    SoundEmitter second = std::move(*first);
    first.reset();
    CHECK(second.isPlaying());
    // One that takes its place gives it its own, which ends with it.
    const std::optional<audio::SoundEventId> event = place.sounds.player->find("Fan");
    {
        SoundEmitter third(*place.sounds.player, *event);
        second = std::move(third);
        CHECK_FALSE(second.isPlaying());
    }
    CHECK(place.sounds.player->instanceCount() == 0);
}

TEST_CASE("game::SoundEmitter: an event that does not loop plays once")
{
    Place place(R"("Bell": {"sounds": ["short.wav"]})");
    const scene::Entity bell = place.add("Bell", Vec3(0.0f));
    place.frame();
    CHECK(place.scene.world().get<SoundEmitter>(bell)->isPlaying());
    for (u32 i = 0; i < 20; ++i)
    {
        place.frame();
    }
    CHECK_FALSE(place.scene.world().get<SoundEmitter>(bell)->isPlaying());
    CHECK(place.sounds.player->instanceCount() == 0);
}

TEST_CASE("game::SoundEmitter: of many the nearest are heard, wherever one goes")
{
    Place place(
        R"("Fan": {"sounds": ["long.wav"], "distance": [1, 11], "attenuation": "linear", "loops": true,
                           "maxInstances": 2, "whenFull": "stop-quietest"})");
    std::vector<scene::Entity> fans;
    for (u32 i = 0; i < 6; ++i)
    {
        fans.push_back(place.add("Fan", {3.0f * static_cast<f32>(i), 0.0f, 0.0f}));
    }
    const auto heard = [&]
    {
        // The first frame puts the others back in the race, the second one sees who has won it.
        place.frame();
        place.frame();
        std::vector<u32> indices;
        for (u32 i = 0; i < fans.size(); ++i)
        {
            if (place.scene.world().get<SoundEmitter>(fans[i])->isPlaying())
            {
                indices.push_back(i);
            }
        }
        return indices;
    };
    CHECK((heard() == std::vector<u32>{0, 1}));
    place.camera.position = {13.0f, 0.0f, 0.0f};
    CHECK((heard() == std::vector<u32>{4, 5}));

    const tests::AllocationCounter allocations;
    game::updateSounds(place.scene.world(), *place.sounds.player, place.camera);
    CHECK(allocations.count() == 0);
}

TEST_CASE("game::SoundEmitter: with a limit that stops the oldest, it does not come back")
{
    Place place(R"("Fan": {"sounds": ["long.wav"], "loops": true, "maxInstances": 1})");
    const scene::Entity first = place.add("Fan", Vec3(0.0f));
    const scene::Entity second = place.add("Fan", Vec3(0.0f));
    for (u32 i = 0; i < 3; ++i)
    {
        place.frame();
        CHECK_FALSE(place.scene.world().get<SoundEmitter>(first)->isPlaying());
        CHECK(place.scene.world().get<SoundEmitter>(second)->isPlaying());
    }
}

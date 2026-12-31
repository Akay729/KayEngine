// SPDX-License-Identifier: MIT
// What there is to hear in the game (sandbox/src/GameEvents.h, compiled into the tests): the footsteps of who
// walks and the hits of what falls, with the names of what they are made of.
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>

#include "AllocationCounter.h"
#include "GameEvents.h"
#include "GameLoop.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
#include "kay/game/Character.h"
#include "kay/game/FixedStepClock.h"
#include "kay/math/Math.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

namespace
{

using kay::u32;
using kay::math::Vec3;
using kay::physics::BodyMotion;
using kay::physics::CollisionLayer;
using kay::physics::CollisionShape;
using kay::physics::surfaceId;
using kay::sandbox::GameEvent;
using kay::sandbox::GameEvents;
using kay::scene::Entity;

[[nodiscard]] std::vector<kay::assets::Material> materials()
{
    std::vector<kay::assets::Material> materials(4);
    materials[0].surface = "wood";
    materials[2].surface = "metal"; // the second has none, and the last is of wood too
    materials[3].surface = "wood";
    return materials;
}

// A floor of wood whose top is at y = 0, in a game that somebody listens to.
struct Place
{
    kay::tests::PhysicsFixture physics;
    kay::scene::Scene scene;
    kay::game::TimeControl time;
    kay::sandbox::GameLoop game{scene, time, &physics.world};
    GameEvents events{materials()};

    Place()
    {
        game.setEvents(&events);
        add("Floor", {5.0f, 0.5f, 5.0f}, {0.0f, -0.5f, 0.0f}, "wood", 0.0f);
    }

    Entity add(const char* name, const Vec3& halfExtents, const Vec3& position, const char* surface,
               kay::f32 mass)
    {
        kay::scene::EntityDesc desc;
        desc.name = name;
        desc.transform = glm::translate(kay::math::Mat4(1.0f), position);
        const Entity entity = scene.createEntity(desc);
        kay::physics::BodyDesc body;
        body.shape = CollisionShape::box(halfExtents, Vec3(0.0f), surfaceId(surface));
        body.motion = mass > 0.0f ? BodyMotion::Dynamic : BodyMotion::Static;
        body.layer = mass > 0.0f ? CollisionLayer::Dynamic : CollisionLayer::Static;
        body.mass = mass;
        REQUIRE(kay::game::addBody(scene.world(), physics.world, entity, body));
        return entity;
    }
    void run(u32 steps)
    {
        for (u32 i = 0; i < steps; ++i)
        {
            game.update(kay::game::kStepNanoseconds);
        }
    }
};

} // namespace

TEST_CASE("sandbox::GameEvents: a crate that falls, and the steps of who walks")
{
    Place place;
    CHECK(place.events.nameOf(surfaceId("metal")) == "metal");
    CHECK(place.events.nameOf(surfaceId("glass")).empty());
    CHECK(place.events.nameOf(kay::physics::SurfaceId::None).empty());

    const Entity crate = place.add("Crate", Vec3(0.25f), {2.0f, 1.25f, 0.0f}, "metal", 10.0f);
    place.run(60);
    REQUIRE(place.events.total() >= 1);
    // The first one: after it, the crate may have bounced.
    const GameEvent& hit = place.events.last(static_cast<u32>(place.events.total()) - 1);
    CHECK((hit.kind == GameEvent::Kind::Hit));
    const u32 crateIndex = hit.entities[0] == crate ? 0 : 1;
    CHECK((hit.entities[crateIndex] == crate));
    CHECK((hit.surfaces[crateIndex] == surfaceId("metal")));
    CHECK((hit.surfaces[1 - crateIndex] == surfaceId("wood")));
    CHECK(hit.strength > 30.0f);

    const kay::u64 before = place.events.total();
    const Entity walker = place.scene.createEntity({});
    kay::game::addCharacter(place.scene.world(), place.physics.world, walker);
    kay::game::CharacterInput input;
    input.move = {0.0f, 1.0f};
    place.scene.world().get<kay::game::Character>(walker)->setInput(input);
    place.run(60);
    CHECK(place.events.total() == before + 2);
    CHECK((place.events.last(0).kind == GameEvent::Kind::Footstep));
    CHECK((place.events.last(0).entities[0] == walker));
    CHECK((place.events.last(0).surfaces[0] == surfaceId("wood")));

    // Many more than it remembers, without asking for memory.
    input.yaw = 0.0f;
    const kay::tests::AllocationCounter allocations;
    for (u32 i = 0; i < 40; ++i)
    {
        input.yaw += kay::math::kPi; // back and forth
        place.scene.world().get<kay::game::Character>(walker)->setInput(input);
        place.run(30);
    }
    CHECK(allocations.count() == 0);
    CHECK(place.events.total() > GameEvents::kCount);
    CHECK((place.events.last(GameEvents::kCount - 1).entities[0] == walker));

    // In the panel, also when who made them has gone.
    place.scene.world().destroy(walker);
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = kay::game::kStepSeconds;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
    ImGui::NewFrame();
    ImGui::SetNextItemOpen(true);
    place.events.drawPanelSection(place.scene.world());
    ImGui::EndFrame();
    ImGui::DestroyContext();
}

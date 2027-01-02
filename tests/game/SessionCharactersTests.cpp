// SPDX-License-Identifier: MIT
// The characters of two players on two computers, some time away from each other: each does at once what its
// player asks, and ends up where the host says.
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
#include "kay/game/Character.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/HostClock.h"
#include "kay/game/Motion.h"
#include "kay/game/SessionCharacters.h"
#include "kay/game/SharedMotion.h"
#include "kay/math/Math.h"
#include "kay/net/MemoryNetwork.h"
#include "kay/net/Session.h"
#include "kay/net/SharedTypes.h"
#include "kay/net/SharedWorld.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

using namespace kay;
using kay::game::CharacterInput;
using kay::math::Vec3;
using kay::scene::Entity;

namespace
{

// A floor with a wall, a step to climb and a platform that goes up and down.
struct Computer
{
    physics::PhysicsWorld physics;
    scene::Scene scene;
    net::SharedTypes types;
    std::unique_ptr<net::Session> session;
    std::optional<game::SessionCharacters> characters;
    std::unique_ptr<net::WorldHost> host;
    std::unique_ptr<net::WorldGuest> guest;
    game::HostClock clock;
    Entity platform;
    u32 steps = 0;

    explicit Computer(JobSystem& jobs) : physics(jobs)
    {
        game::registerComponents(scene.world());
        const auto box = [this](const Vec3& center, const Vec3& half, physics::BodyMotion motion)
        {
            scene::EntityDesc desc;
            desc.transform = glm::translate(math::Mat4(1.0f), center);
            const Entity entity = scene.createEntity(desc);
            physics::BodyDesc body;
            body.shape = physics::CollisionShape::box(half);
            body.motion = motion;
            body.layer = motion == physics::BodyMotion::Static ? physics::CollisionLayer::Static
                                                               : physics::CollisionLayer::Dynamic;
            REQUIRE(game::addBody(scene.world(), physics, entity, std::move(body)));
            return entity;
        };
        box({0.0f, -0.5f, 0.0f}, {20.0f, 0.5f, 20.0f}, physics::BodyMotion::Static);
        box({0.0f, 1.0f, -6.0f}, {20.0f, 1.0f, 0.5f}, physics::BodyMotion::Static);
        box({4.0f, 0.1f, 0.0f}, {1.0f, 0.1f, 1.0f}, physics::BodyMotion::Static);
        platform = box({-8.0f, 0.0f, 0.0f}, {2.0f, 0.1f, 2.0f}, physics::BodyMotion::Kinematic);
        game::shareMotion(types);
        characters.emplace(scene.world(), physics, types);
    }

    void start(std::unique_ptr<net::Transport> transport, std::string name)
    {
        net::SessionDesc desc;
        desc.contentHash = types.hash();
        desc.players = {std::move(name)};
        session = std::make_unique<net::Session>(std::move(transport), desc);
    }
    [[nodiscard]] net::PlayerId player() const
    {
        for (const net::Player& player : session->players())
        {
            if (player.peer == session->localPeer())
            {
                return player.id;
            }
        }
        return net::PlayerId::None;
    }
    void step(const CharacterInput& input)
    {
        session->update(game::kStepSeconds);
        while (const net::SessionEvent* const event = session->next())
        {
            if (event->kind == net::SessionEvent::Kind::Joined)
            {
                const std::array<Entity, 1> level = {platform};
                guest = std::make_unique<net::WorldGuest>(*session, scene.world(), types);
                guest->shareFromStart(level);
                characters->begin(session.get());
            }
            if (host != nullptr)
            {
                host->take(*event);
            }
            if (guest != nullptr && guest->take(*event) && guest->takenMoment())
            {
                clock.arrived(*guest->takenMoment());
            }
            characters->take(*event);
        }
        ++steps;
        game::beginStep(scene.world());
        if (guest != nullptr)
        {
            clock.step();
            game::followHost(scene.world(), physics, clock.shown());
        }
        else
        {
            math::Pose pose = scene.world().get<game::Motion>(platform)->current();
            pose.position.y = 0.5f - 0.5f * std::cos(static_cast<f32>(steps) * game::kStepSeconds);
            scene.world().get<game::Motion>(platform)->move(pose);
        }
        characters->setInput(player(), input);
        characters->beginStep();
        game::stepPhysics(scene.world(), physics);
        characters->endStep();
        if (host != nullptr)
        {
            host->update(game::kStepSeconds, steps);
        }
        if (guest != nullptr)
        {
            guest->update(game::kStepSeconds);
        }
        characters->send();
        session->flush();
    }
    [[nodiscard]] Vec3 position(net::PlayerId player) const
    {
        const Entity entity = characters->find(player);
        REQUIRE(entity.isValid());
        return scene.world().get<game::Motion>(entity)->current().position;
    }
};

struct TwoComputers
{
    physics::PhysicsLibrary library;
    JobSystem jobs = tests::PhysicsFixture::createJobs(0);
    net::MemoryNetwork network;
    Computer host{jobs};
    Computer guest{jobs};
    net::PlayerId anna = net::PlayerId::None;
    net::PlayerId bruno = net::PlayerId::None;

    explicit TwoComputers(const net::NetworkConditions& conditions, const Vec3& place = {0.0f, 0.0f, 0.0f})
    {
        host.start(network.createTransport(), "Anna");
        host.session->host();
        REQUIRE(host.session->open(net::Address::thisComputer(0)));
        host.host = std::make_unique<net::WorldHost>(*host.session, host.scene.world(), host.types);
        const std::array<Entity, 1> level = {host.platform};
        host.host->shareFromStart(level);
        host.characters->begin(host.session.get());
        guest.start(network.createTransport(), "Bruno");
        REQUIRE(guest.session->join(host.session->address()));
        run(30);
        anna = host.player();
        bruno = guest.player();
        REQUIRE((bruno != net::PlayerId::None));
        give(anna, {6.0f, 0.0f, 6.0f});
        give(bruno, place);
        network.setConditions(conditions);
        run(60);
        REQUIRE(guest.characters->find(bruno).isValid());
    }
    void give(net::PlayerId player, const Vec3& feet)
    {
        scene::EntityDesc desc;
        desc.transform = glm::translate(math::Mat4(1.0f), feet);
        const Entity entity = host.scene.createEntity(desc);
        host.characters->add(player, entity);
        host.host->share(entity);
    }
    void run(u32 count, const CharacterInput& ofGuest = {}, const CharacterInput& ofHost = {})
    {
        for (u32 i = 0; i < count; ++i)
        {
            network.advance(game::kStepNanoseconds);
            host.step(ofHost);
            guest.step(ofGuest);
        }
    }
    [[nodiscard]] const game::CharacterPrediction::Statistics& prediction() const
    {
        return *guest.characters->prediction(bruno);
    }
};

// Around the room: against the wall, over the step, running, jumping and crouched.
template <typename Each>
void walkAround(TwoComputers& computers, Each&& each)
{
    for (u32 i = 0; i < 1200; ++i)
    {
        CharacterInput input;
        const f32 time = static_cast<f32>(i) / 60.0f;
        input.move = {0.0f, 1.0f};
        input.yaw = i < 200 ? 0.01f : time * 0.7f;
        input.run = i % 300 > 150;
        input.jump = i % 90 == 50;
        input.crouch = i % 400 > 330;
        computers.run(1, input);
        each(i);
    }
    computers.run(90);
}

} // namespace

TEST_CASE("game::SessionCharacters: a guest walks at once, and where the host will say")
{
    net::NetworkConditions conditions;
    conditions.delayMilliseconds = 75.0f; // 150 there and back
    TwoComputers computers(conditions);
    const Vec3 start = computers.guest.position(computers.bruno);
    CharacterInput forward;
    forward.move = {0.0f, 1.0f};
    computers.run(4, forward); // 67 milliseconds: nothing has reached the host
    CHECK(computers.guest.position(computers.bruno).z < start.z - 0.05f);
    CHECK(computers.host.position(computers.bruno).z == start.z); // it does not know yet
    f32 farthest = 0.0f;
    walkAround(computers,
               [&](u32)
               {
                   farthest = std::max(farthest, glm::distance(computers.guest.position(computers.bruno),
                                                               computers.host.position(computers.bruno)));
               });
    // Without losses, and with nothing that moves around it, they have done the same things.
    CHECK(computers.prediction().corrections == 0);
    CHECK(glm::distance(computers.guest.position(computers.bruno), computers.host.position(computers.bruno)) <
          1e-3f);
    CHECK(farthest < 1.5f); // 5.5 meters per second, a tenth of a second and the steps that wait
    CHECK(computers.prediction().waiting < 16);
}

TEST_CASE("game::SessionCharacters: with what a bad network loses nobody stays behind")
{
    net::NetworkConditions conditions;
    conditions.delayMilliseconds = 75.0f;
    conditions.jitterMilliseconds = 15.0f;
    conditions.loss = 0.05f;
    conditions.reordered = 0.05f;
    TwoComputers computers(conditions);
    walkAround(computers, [](u32) {});
    CHECK(computers.prediction().corrections == 0); // each input is sent many times
    CHECK(glm::distance(computers.guest.position(computers.bruno), computers.host.position(computers.bruno)) <
          1e-3f);

    // For half a second nothing passes: it catches up.
    conditions.loss = 1.0f;
    computers.network.setConditions(conditions);
    CharacterInput input;
    input.move = {1.0f, 0.0f};
    computers.run(25, input);
    conditions.loss = 0.0f;
    computers.network.setConditions(conditions);
    computers.run(120);
    CHECK(glm::distance(computers.guest.position(computers.bruno), computers.host.position(computers.bruno)) <
          1e-3f);
    CHECK(computers.prediction().corrections <= 1);
}

TEST_CASE(
    "game::SessionCharacters: what the host does to a character of a guest is put right there, smoothly")
{
    net::NetworkConditions conditions;
    conditions.delayMilliseconds = 50.0f;
    TwoComputers computers(conditions);
    const Entity entity = computers.host.characters->find(computers.bruno);
    game::Character& character = *computers.host.scene.world().get<game::Character>(entity);
    game::CharacterState state = character.state();
    state.position.x += 0.5f;
    character.restore(state, *computers.host.scene.world().get<game::Motion>(entity));
    CharacterInput input;
    input.move = {0.0f, 1.0f};
    f32 longestWay = 0.0f;
    const auto shown = [&]
    {
        return computers.guest.position(computers.bruno) +
               computers.guest.characters->offset(computers.bruno);
    };
    Vec3 before = shown();
    for (u32 i = 0; i < 60; ++i)
    {
        computers.run(1, input);
        longestWay = std::max(longestWay, glm::distance(shown(), before));
        before = shown();
    }
    CHECK(computers.prediction().corrections == 1);
    CHECK(longestWay < 0.3f); // not half a meter at once
    CHECK(glm::length(computers.guest.characters->offset(computers.bruno)) < 0.01f);
    computers.run(60);
    CHECK(glm::distance(computers.guest.position(computers.bruno), computers.host.position(computers.bruno)) <
          1e-3f);
}

TEST_CASE("game::SessionCharacters: on a platform that the guest sees late its character stands still")
{
    net::NetworkConditions conditions;
    conditions.delayMilliseconds = 75.0f;
    TwoComputers computers(conditions, {-8.0f, 0.2f, 0.0f});
    computers.run(120);
    const u32 corrections = computers.prediction().corrections;
    f32 farthest = 0.0f;
    for (u32 i = 0; i < 600; ++i)
    {
        computers.run(1);
        const f32 above =
            computers.guest.position(computers.bruno).y -
            computers.guest.scene.world().get<game::Motion>(computers.guest.platform)->current().position.y;
        farthest = std::max(farthest, std::abs(above - 0.1f));
    }
    CHECK(farthest < 0.06f);
    const u32 more = computers.prediction().corrections - corrections;
    MESSAGE(more, " corrections, at most ", farthest, " m off it");
    CHECK(more < 60); // of 300 answers
}

TEST_CASE("game::SessionCharacters: each sees the other walk, and finds it in the way")
{
    net::NetworkConditions conditions;
    conditions.delayMilliseconds = 30.0f;
    TwoComputers computers(conditions);
    CharacterInput right;
    right.move = {1.0f, 0.0f};
    Vec3 before = computers.guest.position(computers.anna);
    f32 longest = 0.0f;
    f32 shortest = 1.0f;
    for (u32 i = 0; i < 90; ++i)
    {
        computers.run(1, {}, right);
        const Vec3 now = computers.guest.position(computers.anna);
        if (i > 40)
        {
            longest = std::max(longest, now.x - before.x);
            shortest = std::min(shortest, now.x - before.x);
        }
        before = now;
    }
    CHECK(longest < 0.06f); // 3 meters per second are 0.05 at each step
    CHECK(shortest > 0.04f);
    CharacterInput crouched;
    crouched.crouch = true;
    computers.run(30, {}, crouched);
    const Entity anna = computers.guest.characters->find(computers.anna);
    CHECK(computers.guest.scene.world().get<game::PlayerCharacter>(anna)->height == doctest::Approx(1.1f));
    CHECK(computers.guest.scene.world().has<game::FollowedCharacter>(anna));
    CHECK_FALSE(computers.guest.scene.world().has<game::Character>(anna));
    const std::optional<physics::QueryHit> hit = computers.guest.physics.castRay(
        computers.guest.position(computers.anna) + Vec3(0.0f, 0.5f, 3.0f), {0.0f, 0.0f, -1.0f}, 5.0f);
    REQUIRE(hit.has_value());
    CHECK((game::entityOf(hit->userData) == anna));
}

TEST_CASE("game::SessionCharacters: who sends too many inputs does not run faster")
{
    TwoComputers computers({});
    CharacterInput forward;
    forward.move = {1.0f, 0.0f};
    const f32 start = computers.host.position(computers.bruno).x;
    for (u32 i = 0; i < 120; ++i)
    {
        computers.network.advance(game::kStepNanoseconds);
        computers.host.step({});
        computers.guest.step(forward); // three steps of its own for each of the host
        computers.guest.step(forward);
        computers.guest.step(forward);
    }
    // 2 seconds at 3 meters per second, and half a second more that it may have been late.
    CHECK(computers.host.position(computers.bruno).x - start < 7.7f);
}

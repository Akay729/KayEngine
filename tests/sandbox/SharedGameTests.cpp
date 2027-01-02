// SPDX-License-Identifier: MIT
// Two computers that play the scene of --scene physics in one session (sandbox/src/SharedGame.h, compiled
// into the tests): what moves for the host moves for its guest too, which asks for what it wants.
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "GameLoop.h"
#include "PhysicsScene.h"
#include "ScenePhysics.h"
#include "SceneSetup.h"
#include "SharedGame.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/game/SceneBodies.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/net/MemoryNetwork.h"
#include "kay/net/Session.h"
#include "kay/scene/Components.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

using namespace kay;
using kay::math::Vec3;
using kay::sandbox::PhysicsPlayground;
using kay::sandbox::SceneSetup;
using kay::sandbox::SharedGame;
using kay::scene::Entity;

namespace
{

struct Computer
{
    physics::PhysicsWorld physics;
    scene::Scene scene;
    game::TimeControl time;
    sandbox::GameLoop loop{scene, time, &physics};
    std::optional<PhysicsPlayground> objects;
    Entity barrel; // of the scene, as the objects of a level are
    std::optional<SharedGame> game;
    std::unique_ptr<net::Session> session;

    Computer(JobSystem& jobs, const SceneSetup& setup, std::span<const physics::MeshShapes> shapes)
        : physics(jobs)
    {
        static_cast<void>(scene.addAsset(setup.asset));
        game::addMeshBodies(scene.world(), physics, shapes, 0);
        scene::EntityDesc desc;
        desc.name = "Barrel";
        desc.transform = glm::translate(math::Mat4(1.0f), Vec3(-7.0f, 0.25f, 5.0f));
        barrel = scene.createEntity(desc);
        physics::BodyDesc body;
        body.shape = physics::CollisionShape::box(Vec3(0.25f));
        body.motion = physics::BodyMotion::Dynamic;
        body.layer = physics::CollisionLayer::Dynamic;
        body.mass = 10.0f;
        body.asleep = true;
        REQUIRE(game::addBody(scene.world(), physics, barrel, std::move(body)));
        objects.emplace(scene, physics, shapes, 0);
        game.emplace(scene, physics, loop, &*objects);
    }

    void start(std::unique_ptr<net::Transport> transport, std::string name)
    {
        net::SessionDesc desc;
        desc.contentHash = game->hash();
        desc.players = {std::move(name)};
        session = std::make_unique<net::Session>(std::move(transport), desc);
    }
    // As sandbox::Multiplayer does.
    void frame()
    {
        if (session != nullptr)
        {
            session->update(game::kStepSeconds);
            while (const net::SessionEvent* const event = session->next())
            {
                if (event->kind == net::SessionEvent::Kind::Ended)
                {
                    game->end();
                    session.reset();
                    break;
                }
                if (event->kind == net::SessionEvent::Kind::Joined)
                {
                    game->begin(*session);
                }
                game->take(*event);
            }
        }
        loop.update(game::kStepNanoseconds);
        objects->update();
        scene.updateTransforms();
        game->update(game::kStepSeconds);
        if (session != nullptr)
        {
            session->flush();
        }
    }
    [[nodiscard]] Vec3 position(Entity entity) const
    {
        return scene.world().get<game::Motion>(entity)->current().position;
    }
    void push(Entity entity, const Vec3& impulse)
    {
        physics.addImpulse(scene.world().get<game::Body>(entity)->id(), impulse);
    }
    [[nodiscard]] std::unordered_map<u32, Entity> shared() const
    {
        std::unordered_map<u32, Entity> found;
        scene.world().each<const net::Shared>([&](Entity entity, const net::Shared& id)
                                              { found[id.id.number] = entity; });
        return found;
    }
};

struct TwoComputers
{
    physics::PhysicsLibrary library;
    JobSystem jobs = tests::PhysicsFixture::createJobs(0);
    SceneSetup setup = *sandbox::setUpScene(sandbox::kPhysicsSceneName, {});
    std::vector<physics::MeshShapes> shapes = sandbox::collisionShapes(setup, io::FileSystem(), jobs);
    net::MemoryNetwork network;
    Computer host{jobs, setup, shapes};
    Computer guest{jobs, setup, shapes};

    void open()
    {
        host.start(network.createTransport(), "Anna");
        host.session->host();
        REQUIRE(host.session->open(net::Address::thisComputer(0)));
        host.game->begin(*host.session);
    }
    void join()
    {
        guest.start(network.createTransport(), "Bruno");
        REQUIRE(guest.session->join(host.session->address()));
    }
    void run(f32 seconds)
    {
        for (u32 i = 0; i < static_cast<u32>(std::lround(seconds * 60.0f)); ++i)
        {
            network.advance(game::kStepNanoseconds);
            host.frame();
            guest.frame();
        }
    }
    // How far from where the host has it the farthest object of the guest is, and that none is missing.
    [[nodiscard]] f32 farthest() const
    {
        const std::unordered_map<u32, Entity> ours = host.shared();
        const std::unordered_map<u32, Entity> theirs = guest.shared();
        CHECK(ours.size() == theirs.size());
        f32 most = 0.0f;
        for (const auto& [id, entity] : ours)
        {
            const auto found = theirs.find(id);
            REQUIRE((found != theirs.end()));
            most = std::max(most, glm::length(host.position(entity) - guest.position(found->second)));
            const auto* const mesh = host.scene.world().get<scene::MeshInstance>(entity);
            const auto* const other = guest.scene.world().get<scene::MeshInstance>(found->second);
            REQUIRE((mesh == nullptr) == (other == nullptr));
            CHECK((mesh == nullptr || mesh->mesh() == other->mesh()));
        }
        return most;
    }
};

} // namespace

TEST_CASE("sandbox::SharedGame: what falls for the host falls for its guest too, within the bytes it has")
{
    TwoComputers computers;
    Computer& host = computers.host;
    Computer& guest = computers.guest;
    CHECK(host.game->hash() == guest.game->hash());
    computers.open();
    computers.run(0.5f); // the tower is falling when the guest enters
    // On its own the guest has done something else: nothing of it remains.
    guest.push(guest.barrel, {0.0f, 20.0f, 60.0f});
    guest.objects->throwBall(Vec3(0.0f, 1.0f, 6.0f), Vec3(0.0f, 0.0f, -1.0f));
    computers.run(0.5f);
    computers.join();
    computers.run(0.5f);
    REQUIRE((guest.game->guest() != nullptr));
    CHECK(guest.game->guest()->isComplete());
    CHECK(guest.objects->ballCount() == 0);

    const u32 objects = host.objects->objectCount();
    CHECK(host.shared().size() == objects + 1);
    for (u32 i = 0; i < 8; ++i)
    {
        host.objects->throwBall(Vec3(-2.0f, 1.0f, 6.0f), Vec3(0.3f, 0.0f, -1.0f));
        computers.run(0.25f);
        // A fast ball does 18 meters per second: what has been sent is a twentieth of a second old at most.
        CHECK(computers.farthest() < 1.0f);
        CHECK(host.game->host()->statistics().bytesPerSecond < 64u * 1024);
    }
    MESSAGE(doctest::String(std::to_string(host.game->host()->statistics().bytesPerSecond).c_str()),
            " bytes per second, ", host.game->host()->statistics().milliseconds, " ms");
    host.push(host.barrel, {0.0f, 0.0f, 20.0f});
    computers.run(20.0f);
    CHECK(computers.farthest() < 0.003f);
    CHECK(host.position(host.barrel).z > 5.1f);
    CHECK(guest.objects->ballCount() == host.objects->ballCount());
    // Of what rests there is nothing to say: what moves is the platform, with what it carries, and a few
    // balls.
    u32 moving = 0;
    host.scene.world().each<const net::Shared, const game::Body>(
        [&](const net::Shared&, const game::Body& body)
        { moving += host.physics.isActive(body.id()) ? 1u : 0u; });
    CHECK(moving >= 1);
    CHECK(moving < host.objects->objectCount() / 2);
    CHECK(host.game->host()->statistics().changed <= moving);
}

TEST_CASE("sandbox::SharedGame: a guest asks for a ball, and for everything to go back to its place")
{
    TwoComputers computers;
    Computer& host = computers.host;
    Computer& guest = computers.guest;
    computers.open();
    computers.join();
    computers.run(0.5f);
    guest.game->throwBall(Vec3(0.0f, 1.0f, 6.0f), Vec3(0.0f, 0.0f, -1.0f));
    CHECK(guest.objects->ballCount() == 0); // the host decides
    computers.run(0.2f);
    CHECK(host.objects->ballCount() == 1);
    CHECK(guest.objects->ballCount() == 1);
    guest.game->throwBall(Vec3(0.0f, 1.0f, 6.0f), Vec3(0.0f)); // towards nowhere
    computers.run(0.2f);
    CHECK(host.objects->ballCount() == 1);
    guest.game->resetPlayground();
    computers.run(0.5f);
    CHECK(host.objects->ballCount() == 0);
    CHECK(guest.objects->ballCount() == 0);
    CHECK(computers.farthest() < 0.2f);
    // Who hosts plays without waiting.
    host.game->throwBall(Vec3(0.0f, 1.0f, 6.0f), Vec3(0.0f, 0.0f, -1.0f));
    CHECK(host.objects->ballCount() == 1);
}

TEST_CASE("sandbox::SharedGame: after the session the guest has a world of its own again")
{
    TwoComputers computers;
    Computer& host = computers.host;
    Computer& guest = computers.guest;
    const auto bodyMotion = [](Computer& computer)
    {
        return computer.scene.world().get<game::Body>(computer.barrel)->motion();
    };
    computers.open();
    computers.join();
    computers.run(0.5f);
    CHECK((bodyMotion(host) == physics::BodyMotion::Dynamic));
    CHECK((bodyMotion(guest) == physics::BodyMotion::Kinematic));
    host.push(host.barrel, {0.0f, 0.0f, 20.0f});
    computers.run(2.0f);
    const Vec3 left = host.position(host.barrel);
    host.game->end();
    host.session.reset();
    computers.run(1.0f);
    REQUIRE((guest.session == nullptr));
    CHECK(guest.shared().empty());
    CHECK((bodyMotion(guest) == physics::BodyMotion::Dynamic));
    CHECK(glm::length(guest.position(guest.barrel) - left) < 0.01f);
    CHECK(guest.objects->objectCount() == host.objects->objectCount());
    guest.push(guest.barrel, {0.0f, 0.0f, -20.0f});
    guest.game->throwBall(Vec3(0.0f, 1.0f, 6.0f), Vec3(0.0f, 0.0f, -1.0f)); // alone: at once
    CHECK(guest.objects->ballCount() == 1);
    computers.run(1.0f);
    CHECK(guest.position(guest.barrel).z < left.z - 0.1f);

    // It can host in its turn, from how things are now.
    computers.guest.start(computers.network.createTransport(), "Bruno");
    guest.session->host();
    REQUIRE(guest.session->open(net::Address::thisComputer(0)));
    guest.game->begin(*guest.session);
    host.start(computers.network.createTransport(), "Anna");
    REQUIRE(host.session->join(guest.session->address()));
    computers.run(3.0f);
    REQUIRE((host.game->guest() != nullptr));
    CHECK(host.game->guest()->isComplete());
    CHECK(host.shared().size() == guest.shared().size());
    CHECK(glm::length(guest.position(guest.barrel) - host.position(host.barrel)) < 0.01f);
}

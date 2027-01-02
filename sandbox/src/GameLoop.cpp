// SPDX-License-Identifier: MIT
#include "GameLoop.h"

#include <cmath>

#include <imgui.h>

#include "GameEvents.h"
#include "PhysicsScene.h"
#include "Player.h"
#include "SharedGame.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/game/Body.h"
#include "kay/game/Motion.h"
#include "kay/scene/CommandBuffer.h"
#include "kay/scene/Components.h"

namespace kay::sandbox
{
namespace
{

constexpr u64 kAveragesNanoseconds = 1'000'000'000;
constexpr f64 kNanosecondsPerSecond = 1e9;

// The system of Spin. The pose comes from the start and the angle, not from the pose before: rounding does
// not carry the object away, however long it turns.
void updateSpin(scene::World& world)
{
    KAY_PROFILE_ZONE("Spin");
    world.each<Spin, game::Motion>(
        [](Spin& spin, game::Motion& motion)
        {
            spin.angle =
                std::remainder(spin.angle + spin.radiansPerSecond * game::kStepSeconds, 2.0f * math::kPi);
            const math::Quat turn = glm::angleAxis(spin.angle, spin.axis);
            math::Pose pose = spin.start;
            pose.rotation = turn * spin.start.rotation;
            pose.position = spin.center + turn * (spin.start.position - spin.center);
            motion.move(pose);
        });
}

} // namespace

GameLoop::GameLoop(scene::Scene& scene, game::TimeControl& time, physics::PhysicsWorld* physics)
    : m_scene(&scene), m_time(&time), m_physics(physics)
{
    game::registerComponents(scene.world());
    scene.world().registerComponent<Spin>("Spin");
    scene.world().registerComponent<Shuttle>("Shuttle");
    scene.world().registerComponent<PlaygroundObject>("PlaygroundObject");
    scene.world().registerComponent<PlayerLook>("PlayerLook");
}

void GameLoop::spinMeshes(f32 degreesPerSecond)
{
    scene::World& world = m_scene->world();
    scene::CommandBuffer commands(world);
    world.each<const scene::MeshInstance, const scene::Transform>(
        [&](scene::Entity entity, const scene::MeshInstance& mesh, const scene::Transform& transform)
        {
            Spin spin;
            spin.start = math::poseFromMatrix(transform.matrix());
            const math::Vec3 middle = mesh.bounds().isEmpty() ? math::Vec3(0.0f) : mesh.bounds().center();
            spin.center = math::Vec3(transform.matrix() * math::Vec4(middle, 1.0f));
            spin.radiansPerSecond = math::radians(degreesPerSecond);
            // The vertical of the world, as the parent sees it.
            if (const scene::Entity parent = world.parent(entity); parent.isValid())
            {
                const auto* const place = world.get<scene::WorldTransform>(parent);
                if (place != nullptr && glm::determinant(math::Mat3(place->matrix())) != 0.0f)
                {
                    const math::Mat3 toParent = glm::inverse(math::Mat3(place->matrix()));
                    spin.axis = glm::normalize(toParent * math::Vec3(0.0f, 1.0f, 0.0f));
                }
            }
            commands.add(entity, game::Motion(spin.start));
            commands.add(entity, spin);
        });
    commands.apply();
}

void GameLoop::update(u64 frameNanoseconds)
{
    KAY_PROFILE_ZONE("Game");
    const Stopwatch stopwatch;
    m_physicsMilliseconds = 0.0;
    const u32 steps = m_clock.advance(frameNanoseconds, *m_time);
    for (u32 i = 0; i < steps; ++i)
    {
        step();
    }
    if (steps == 0 && m_time->paused && m_player != nullptr)
    {
        m_player->skipSteps();
    }
    game::interpolateMotion(m_scene->world(), m_clock.alpha());
    m_milliseconds = stopwatch.elapsedMilliseconds();

    m_measuring.nanoseconds += frameNanoseconds;
    m_measuring.steps += steps;
    ++m_measuring.frames;
    m_measuring.milliseconds += m_milliseconds;
    m_measuring.physicsMilliseconds += m_physicsMilliseconds;
    if (m_measuring.nanoseconds >= kAveragesNanoseconds)
    {
        m_shown = m_measuring;
        m_measuring = {};
    }
}

void GameLoop::step()
{
    KAY_PROFILE_ZONE("Step");
    scene::World& world = m_scene->world();
    game::beginStep(world);
    if (m_player != nullptr)
    {
        m_player->step();
    }
    // On a guest the host moves the rest.
    if (m_shared == nullptr || !m_shared->beginStep())
    {
        updateSpin(world);
        updateShuttles(world);
    }
    if (m_physics != nullptr)
    {
        const Stopwatch stopwatch;
        game::stepPhysics(world, *m_physics);
        m_physicsMilliseconds += stopwatch.elapsedMilliseconds();
        if (m_shared != nullptr)
        {
            m_shared->endStep();
        }
        if (m_events != nullptr)
        {
            m_events->collect(world, *m_physics);
        }
        if (m_sounds != nullptr)
        {
            m_sounds->play(world, *m_physics);
        }
    }
}

f64 GameLoop::shownPhysicsMilliseconds() const
{
    return m_shown.steps > 0 ? m_shown.physicsMilliseconds / static_cast<f64>(m_shown.steps) : 0.0;
}

void GameLoop::drawPanelSection()
{
    if (!ImGui::CollapsingHeader("Game"))
    {
        return;
    }
    ImGui::Checkbox("Pause", &m_time->paused);
    ImGui::SetItemTooltip("Stops what moves in the scene. The free camera goes on flying.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_time->paused);
    if (ImGui::Button("One step"))
    {
        ++m_time->singleSteps;
    }
    ImGui::EndDisabled();
    ImGui::SliderFloat("Speed", &m_time->speed, game::kMinTimeSpeed, game::kMaxTimeSpeed, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::Text("Step %llu, %.1f s", static_cast<unsigned long long>(m_clock.stepCount()),
                static_cast<f64>(m_clock.stepCount() * game::kStepNanoseconds) / kNanosecondsPerSecond);
    if (m_shown.frames > 0)
    {
        ImGui::Text("%.0f steps per second, %.3f ms per frame",
                    static_cast<f64>(m_shown.steps) * kNanosecondsPerSecond /
                        static_cast<f64>(m_shown.nanoseconds),
                    m_shown.milliseconds / static_cast<f64>(m_shown.frames));
    }
    ImGui::Text("Lost to long frames %.2f s",
                static_cast<f64>(m_clock.lostNanoseconds()) / kNanosecondsPerSecond);
    ImGui::SetItemTooltip("A frame runs %u steps at most: below %u frames per second the game slows down.",
                          game::kMaxStepsPerFrame, game::kStepsPerSecond / game::kMaxStepsPerFrame);
}

} // namespace kay::sandbox

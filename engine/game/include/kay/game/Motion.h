// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/scene/World.h"

namespace kay::game
{

// The component of an entity that the game moves: where it was before the last fixed step and where it is
// after it, relative to its parent, as its Transform is. The systems of a step read current() and call move;
// interpolateMotion then writes the Transform of the frame, between the two. An entity without a Motion is
// placed by its Transform alone, as the furniture that never moves.
class Motion
{
public:
    // Standing still at `start`.
    explicit Motion(const math::Pose& start) : m_previous(start), m_current(start) {}
    // Standing still where a Transform puts the entity. A shear is lost (math::poseFromMatrix).
    explicit Motion(const math::Mat4& start) : Motion(math::poseFromMatrix(start)) {}

    // In the game, as of the last step.
    [[nodiscard]] const math::Pose& current() const { return m_current; }
    // The one before it.
    [[nodiscard]] const math::Pose& previous() const { return m_previous; }

    // Within a step: the entity goes to `next`, along the way that the frames will show.
    void move(const math::Pose& next) { m_current = next; }
    // The entity is at `place` without having gone there, as through a teleport: no frame shows it on the
    // way.
    void place(const math::Pose& place)
    {
        m_previous = place;
        m_current = place;
        m_settled = false;
        ++m_jumps;
    }
    // How many times it has been placed, then 0 again after 255: who looks from time to time, as the other
    // computers of a session do, knows that it has not gone all the way.
    [[nodiscard]] u8 jumps() const { return m_jumps; }

private:
    friend void beginStep(scene::World& world);
    friend void interpolateMotion(scene::World& world, f32 alpha);

    math::Pose m_previous;
    math::Pose m_current;
    bool m_settled = false; // still, and its Transform says so already
    u8 m_jumps = 0;
};

// Registers the components of game in `world`: once, before adding any.
void registerComponents(scene::World& world);

// The system that opens a fixed step, before those that move entities: where each one is becomes where it
// was.
void beginStep(scene::World& world);

// The system that follows the steps of a frame, or their absence, before scene::Scene::updateTransforms: puts
// the Transform of each entity with a Motion at `alpha` (FixedStepClock::alpha) between its last two steps.
// The Transforms of those that stand still are not touched, so the scene does not compute them again.
void interpolateMotion(scene::World& world, f32 alpha);

} // namespace kay::game

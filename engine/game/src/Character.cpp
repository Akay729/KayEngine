// SPDX-License-Identifier: MIT
#include "kay/game/Character.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/game/Body.h"
#include "kay/game/FixedStepClock.h"
#include "kay/math/Pose.h"
#include "kay/math/Reflection.h"
#include "kay/scene/Components.h"

namespace kay::game
{

KAY_REFLECT(CharacterMovement, "game.CharacterMovement", 1, KAY_FIELD(walkSpeed, .unit = "m/s"),
            KAY_FIELD(runSpeed, .unit = "m/s"), KAY_FIELD(crouchSpeed, .unit = "m/s"),
            KAY_FIELD(acceleration), KAY_FIELD(airAcceleration), KAY_FIELD(jumpHeight, .unit = "m"))
// What a stick and a mouse can tell apart, and no more: a guest sends 60 of them a second.
KAY_REFLECT(CharacterInput, "game.CharacterInput", 1,
            KAY_FIELD(move, .min = -1, .max = 1, .step = 1.0 / 128.0), KAY_FIELD(yaw, .step = 0.0005),
            KAY_FIELD(faceForward), KAY_FIELD(run), KAY_FIELD(crouch), KAY_FIELD(jump))
KAY_REFLECT(CharacterState, "game.CharacterState", 1, KAY_FIELD(position), KAY_FIELD(velocity),
            KAY_FIELD(yaw), KAY_FIELD(height), KAY_FIELD(onGround), KAY_FIELD(followsGround),
            KAY_FIELD(canJump), KAY_FIELD(airSeconds), KAY_FIELD(jumpSeconds), KAY_FIELD(fallSpeed),
            KAY_FIELD(stride))
namespace
{

using math::Vec2;
using math::Vec3;

// Faster than this, away from the ground, it is leaving it.
constexpr f32 kLeavingSpeed = 0.1f; // m/s
// Nobody jumps exactly on the edge: a jump works a little after the ground has gone, and one asked for a
// little before landing waits for it. Going down a step it is also in the air for some steps.
constexpr f32 kJumpTolerance = 0.1f; // seconds
constexpr f32 kMaxFallSpeed = 50.0f; // m/s
// Slower than this part of what it wanted, it is against something: the steepest slope that it climbs leaves
// it a half.
constexpr f32 kBlockedFraction = 0.4f;
constexpr f32 kTurnSpeed = 12.0f;     // radians per second, towards where it goes
constexpr f32 kCrouchSeconds = 0.15f; // for the eyes to come down, or up
// The eyes make up for a step climbed by the feet in about this time, and lag behind by no more than this.
constexpr f32 kEyeSmoothing = 0.07f; // seconds
constexpr f32 kMaxEyeOffset = 0.5f;  // meters
// The way between two footsteps grows with the speed, and so does their number: 1.8 per second crouched, 2.3
// walking and 2.7 running, about those of a person.
constexpr f32 kShortestStride = 0.4f;  // meters
constexpr f32 kStrideSeconds = 0.3f;   // more for each m/s
constexpr f32 kMinStrideSpeed = 0.3f;  // m/s: slower it only shifts its weight
constexpr f32 kMinLandingSpeed = 1.5f; // m/s, after a fall of 11 cm: going down stairs it falls less

[[nodiscard]] Vec2 horizontal(const Vec3& v)
{
    return {v.x, v.z};
}

// From `value` towards `target`, by at most `step`.
[[nodiscard]] Vec2 approach(const Vec2& value, const Vec2& target, f32 step)
{
    const Vec2 way = target - value;
    const f32 distance = glm::length(way);
    return distance <= step ? target : value + way * (step / distance);
}
[[nodiscard]] f32 approach(f32 value, f32 target, f32 step)
{
    return value + std::clamp(target - value, -step, step);
}

[[nodiscard]] math::Quat turnedBy(f32 yaw)
{
    return glm::angleAxis(yaw, Vec3(0.0f, 1.0f, 0.0f));
}

} // namespace

CharacterActions addCharacterActions(ActionMap& actions)
{
    ActionContextDesc desc;
    desc.name = "player";
    CharacterActions character;
    character.context = actions.addContext(desc);
    character.move = actions.addAction(character.context, "Move", ActionType::Axis2D);
    character.look = actions.addAction(character.context, "Look", ActionType::Look);
    character.jump = actions.addAction(character.context, "Jump", ActionType::Button);
    character.crouch = actions.addAction(character.context, "Crouch", ActionType::Button);
    character.run = actions.addAction(character.context, "Run", ActionType::Button);
    character.interact = actions.addAction(character.context, "Interact", ActionType::Button);
    character.switchView = actions.addAction(character.context, "SwitchView", ActionType::Button);
    return character;
}

CharacterInput characterInput(const ActionMap& actions, const CharacterActions& character, f32 yaw)
{
    CharacterInput input;
    input.move = actions.stepState(character.move).value;
    input.yaw = yaw;
    input.run = actions.stepState(character.run).down;
    input.crouch = actions.stepState(character.crouch).down;
    input.jump = actions.stepState(character.jump).pressed;
    return input;
}

Character::Character(physics::PhysicsWorld& world, const CharacterDesc& desc, f32 yaw)
    : m_body(world, desc.body), m_movement(desc.movement), m_standingHeight(desc.body.height),
      m_crouchedHeight(desc.crouchedHeight), m_eyesBelowTop(desc.eyesBelowTop), m_yaw(yaw),
      m_eyeHeight(desc.body.height - desc.eyesBelowTop),
      m_eyes(m_body.position() + Vec3(0.0f, m_eyeHeight, 0.0f)), m_previousEyes(m_eyes)
{
    KAY_ASSERT_MSG(m_crouchedHeight <= m_standingHeight, "A character that crouches is not taller");
}

void Character::walk(const physics::Ground& ground)
{
    // In the plane of X and Z, as scene::Camera turns.
    const Vec2 forward(-std::sin(m_input.yaw), -std::cos(m_input.yaw));
    const Vec2 right(-forward.y, forward.x);
    Vec2 wanted = right * m_input.move.x + forward * m_input.move.y;
    if (const f32 length = glm::length(wanted); length > 1.0f)
    {
        wanted /= length;
    }
    if (m_input.faceForward || wanted != Vec2(0.0f))
    {
        const f32 towards = m_input.faceForward ? m_input.yaw : std::atan2(-wanted.x, -wanted.y);
        const f32 turn = std::remainder(towards - m_yaw, 2.0f * math::kPi);
        const f32 most = kTurnSpeed * kStepSeconds;
        m_yaw = std::remainder(m_yaw + std::clamp(turn, -most, most), 2.0f * math::kPi);
    }
    wanted *= isCrouched()  ? m_movement.crouchSpeed
              : m_input.run ? m_movement.runSpeed
                            : m_movement.walkSpeed;
    // On what moves it walks relative to that.
    const Vec2 carried = m_onGround ? horizontal(ground.velocity) : Vec2(0.0f);
    const f32 acceleration = m_onGround ? m_movement.acceleration : m_movement.airAcceleration;
    // In the air it goes on as it was, when nothing is asked for.
    const bool drifts = !m_onGround && wanted == Vec2(0.0f);
    const Vec2 velocity =
        drifts ? horizontal(m_velocity)
               : carried + approach(horizontal(m_velocity) - carried, wanted, acceleration * kStepSeconds);
    m_velocity.x = velocity.x;
    m_velocity.z = velocity.y;
}

bool Character::startsJump(const physics::Ground& ground)
{
    m_jumpSeconds = m_input.jump ? kJumpTolerance : m_jumpSeconds - kStepSeconds;
    m_input.jump = false;
    m_airSeconds = m_onGround ? 0.0f : m_airSeconds + kStepSeconds;
    m_canJump = m_onGround || (m_canJump && m_airSeconds <= kJumpTolerance);
    if (m_jumpSeconds <= 0.0f || !m_canJump)
    {
        return false;
    }
    m_jumpSeconds = 0.0f;
    m_canJump = false;
    m_velocity.y = m_onGround ? ground.velocity.y : 0.0f;
    m_onGround = false;
    return true;
}

void Character::crouch()
{
    const f32 height = m_input.crouch ? m_crouchedHeight : m_standingHeight;
    // Under a low ceiling it stays down, and tries again in the next step.
    static_cast<void>(m_body.setHeight(height));
    const f32 speed = (m_standingHeight - m_crouchedHeight) / kCrouchSeconds;
    m_eyeHeight = approach(m_eyeHeight, m_body.height() - m_eyesBelowTop, speed * kStepSeconds);
}

void Character::putFootDown(f32 landing)
{
    m_footstep.reset();
    const physics::Ground ground = m_body.ground();
    if (ground.state != physics::Ground::State::Walkable)
    {
        return;
    }
    const f32 speed = glm::length(horizontal(m_body.velocity() - ground.velocity));
    if (landing > kMinLandingSpeed)
    {
        m_footstep = Footstep{ground.position, ground.surface, landing, true};
        m_stride = 0.0f;
        return;
    }
    if (speed < kMinStrideSpeed)
    {
        m_stride = 0.5f; // the first foot is already half way when it starts again
        return;
    }
    m_stride += speed * kStepSeconds / (kShortestStride + kStrideSeconds * speed);
    if (m_stride >= 1.0f)
    {
        m_stride -= 1.0f;
        m_footstep = Footstep{ground.position, ground.surface, speed, false};
    }
}

void Character::keepVelocity(const Vec3& asked)
{
    const Vec3 done = m_body.velocity();
    const Vec2 wanted = horizontal(asked);
    if (!m_onGround || glm::dot(horizontal(done), wanted) < kBlockedFraction * glm::dot(wanted, wanted))
    {
        m_velocity.x = done.x;
        m_velocity.z = done.z;
    }
    if (!m_onGround)
    {
        // A ceiling stops the jump, and a slope too steep to stand on slows the fall down; nothing makes it
        // go faster.
        const f32 kept = m_velocity.y + done.y - asked.y;
        m_velocity.y =
            m_velocity.y > 0.0f ? std::clamp(kept, 0.0f, m_velocity.y) : std::clamp(kept, m_velocity.y, 0.0f);
    }
}

void Character::setInputs(std::span<const CharacterInput> inputs)
{
    KAY_ASSERT_MSG(inputs.size() <= kMaxInputs, "{} inputs for one step", inputs.size());
    std::ranges::copy(inputs, m_inputs.begin());
    m_inputCount = inputs.size();
}

CharacterState Character::state() const
{
    return {.position = m_body.position(),
            .velocity = m_velocity,
            .yaw = m_yaw,
            .height = m_body.height(),
            .onGround = m_onGround,
            .followsGround = m_body.followsGround(),
            .canJump = m_canJump,
            .airSeconds = m_airSeconds,
            .jumpSeconds = m_jumpSeconds,
            .fallSpeed = m_fallSpeed,
            .stride = m_stride};
}

void Character::restore(const CharacterState& state, Motion& motion)
{
    // Down first: where it was crouched there may be no room to stand.
    static_cast<void>(m_body.setHeight(std::min(state.height, m_body.height())));
    m_body.restore(state.position, state.followsGround);
    static_cast<void>(m_body.setHeight(std::clamp(state.height, m_crouchedHeight, m_standingHeight)));
    m_velocity = state.velocity;
    m_yaw = state.yaw;
    m_onGround = state.onGround;
    m_canJump = state.canJump;
    m_airSeconds = state.airSeconds;
    m_jumpSeconds = state.jumpSeconds;
    m_fallSpeed = state.fallSpeed;
    m_stride = state.stride;
    m_eyes = state.position + Vec3(0.0f, m_eyeHeight + m_eyeOffset, 0.0f);
    m_previousEyes = m_eyes;
    motion.move({state.position, turnedBy(m_yaw), motion.current().scale});
}

void Character::simulate(Motion& motion, const CharacterInput& input, f32 gravity)
{
    m_input = input;
    stepOnce(motion, gravity);
}

void Character::step(Motion& motion, f32 gravity)
{
    m_footstep.reset();
    std::optional<Footstep> heard;
    const Vec3 eyes = m_eyes;
    for (CharacterInput& input : std::span(m_inputs).first(m_inputCount))
    {
        simulate(motion, input, gravity);
        input.jump = false; // once, if the same is done again
        heard = m_footstep ? m_footstep : heard;
    }
    m_footstep = heard;
    m_previousEyes = eyes;
}

void Character::stepOnce(Motion& motion, f32 gravity)
{
    const physics::Ground ground = m_body.ground();
    const bool wasOnGround = m_onGround;
    m_onGround = ground.state == physics::Ground::State::Walkable &&
                 (wasOnGround || m_velocity.y - ground.velocity.y < kLeavingSpeed);
    const f32 landing = m_onGround && !wasOnGround ? m_fallSpeed + ground.velocity.y : 0.0f;
    crouch();
    walk(ground);
    if (startsJump(ground))
    {
        m_velocity.y += std::sqrt(2.0f * gravity * m_movement.jumpHeight);
    }
    else if (m_onGround)
    {
        m_velocity.y = ground.velocity.y;
    }

    // In the air, the mean of the velocities at the two ends of the step: the way of something that falls
    // does not depend on how long the steps are.
    Vec3 asked = m_velocity;
    if (!m_onGround)
    {
        const f32 falling = std::max(m_velocity.y - gravity * kStepSeconds, -kMaxFallSpeed);
        asked.y = 0.5f * (m_velocity.y + falling);
        m_velocity.y = falling;
        m_fallSpeed = -falling;
    }
    const Vec3 from = m_body.position();
    m_body.move(asked, kStepSeconds);
    keepVelocity(asked);
    putFootDown(landing);

    // What the feet have climbed, or gone down, beyond what the velocity explains.
    const Vec3 feet = m_body.position();
    if (m_onGround && m_body.ground().state == physics::Ground::State::Walkable)
    {
        m_eyeOffset -= feet.y - from.y - asked.y * kStepSeconds;
    }
    m_eyeOffset =
        std::clamp(m_eyeOffset * std::exp(-kStepSeconds / kEyeSmoothing), -kMaxEyeOffset, kMaxEyeOffset);
    m_previousEyes = m_eyes;
    m_eyes = feet + Vec3(0.0f, m_eyeHeight + m_eyeOffset, 0.0f);
    motion.move({feet, turnedBy(m_yaw), motion.current().scale});
}

void addCharacter(scene::World& world, physics::PhysicsWorld& physics, scene::Entity entity,
                  const CharacterDesc& desc)
{
    const auto* const transform = world.get<scene::Transform>(entity);
    KAY_ASSERT_MSG(transform != nullptr && !world.parent(entity).isValid(),
                   "A character is an entity with a Transform and no parent");
    math::Pose pose = math::poseFromMatrix(transform->matrix());
    const Vec3 forward = pose.rotation * Vec3(0.0f, 0.0f, -1.0f);
    CharacterDesc filled = desc;
    filled.body.position = pose.position;
    filled.body.userData = entity.bits();
    const f32 yaw = std::atan2(-forward.x, -forward.z);
    pose.rotation = turnedBy(yaw);
    world.add(entity, Motion(pose));
    world.add(entity, Character(physics, filled, yaw));
}

std::optional<Vec3> findStandingPlace(const physics::PhysicsWorld& physics,
                                      const physics::CharacterDesc& desc, const Vec3& from, f32 maxDrop)
{
    // Under the point first, then around it, farther and farther.
    constexpr std::array<f32, 4> kDistances = {0.0f, 0.4f, 0.8f, 1.4f};
    constexpr u32 kDirections = 8;
    // Above the ground by a little, so as not to touch it.
    constexpr f32 kClearance = 0.02f;
    const physics::CollisionShape foot = physics::CollisionShape::sphere(desc.radius);
    const physics::CollisionShape body =
        physics::CollisionShape::capsule(desc.radius - kClearance, 0.5f * desc.height - desc.radius);
    std::vector<physics::BodyId> touched;
    for (const f32 distance : kDistances)
    {
        for (u32 i = 0; i < (distance > 0.0f ? kDirections : 1); ++i)
        {
            const f32 angle = 2.0f * math::kPi * static_cast<f32>(i) / static_cast<f32>(kDirections);
            const Vec3 start = from + distance * Vec3(std::cos(angle), 0.0f, std::sin(angle));
            const std::optional<physics::QueryHit> hit =
                physics.sweep(foot, {start}, Vec3(0.0f, -1.0f, 0.0f), maxDrop);
            // At distance 0 the point is inside something, or against it.
            if (!hit || hit->distance <= 0.0f || hit->normal.y < std::cos(desc.maxSlope))
            {
                continue;
            }
            const Vec3 feet = start - Vec3(0.0f, hit->distance + desc.radius, 0.0f);
            physics.overlap(body, {feet + Vec3(0.0f, 0.5f * desc.height + kClearance, 0.0f)}, touched);
            if (touched.empty())
            {
                return feet;
            }
        }
    }
    return std::nullopt;
}

} // namespace kay::game

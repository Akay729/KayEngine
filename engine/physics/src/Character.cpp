// SPDX-License-Identifier: MIT
#include "kay/physics/Character.h"

#include <utility>

#include "Jolt.h"
#include "LayerFilters.h"
#include "WorldImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Profile.h"

namespace kay::physics
{
namespace
{

// What stops it: not the triggers, which it only goes through.
constexpr LayerMask kObstacles =
    LayerMask(CollisionLayer::Static) | CollisionLayer::Dynamic | CollisionLayer::Character;

// The body that the others see is this much thinner than the character, which stays out of what it touches:
// it is the character that pushes a crate, with the force it has, and not its body, which nothing resists.
constexpr f32 kBodyFraction = 0.9f;
// How deep in something it can be when it stands up: a little, since it leans on what it touches.
constexpr f32 kMaxStandingPenetration = 0.03f;

// A capsule with its lowest point at the origin.
[[nodiscard]] JPH::RefConst<JPH::Shape> standingCapsule(f32 radius, f32 height)
{
    KAY_ASSERT_MSG(radius > 0.0f && height > 2.0f * radius, "A character is taller than wide");
    return new JPH::RotatedTranslatedShape(JPH::Vec3(0.0f, 0.5f * height, 0.0f), JPH::Quat::sIdentity(),
                                           new JPH::CapsuleShape(0.5f * height - radius, radius));
}

// The one of its body: thinner all around, but with its feet as low, so that what rolls meets it.
[[nodiscard]] JPH::RefConst<JPH::Shape> bodyCapsule(f32 radius, f32 height)
{
    return standingCapsule(radius * kBodyFraction, height - radius * (1.0f - kBodyFraction));
}

} // namespace

struct Character::Impl
{
    PhysicsWorld::Impl* world = nullptr;
    JPH::Ref<JPH::CharacterVirtual> character;
    JPH::CharacterVirtual::ExtendedUpdateSettings steps;
    f32 radius = 0.0f;
    f32 height = 0.0f;
    math::Vec3 velocity{0.0f};
    MaskTreeFilter trees{kObstacles};
    MaskLayerFilter layers{kObstacles};
};

Character::Character(PhysicsWorld& world, const CharacterDesc& desc) : m_impl(std::make_unique<Impl>())
{
    m_impl->world = world.m_impl.get();
    m_impl->radius = desc.radius;
    m_impl->height = desc.height;
    JPH::CharacterVirtualSettings settings;
    settings.mShape = standingCapsule(desc.radius, desc.height);
    settings.mMass = desc.mass;
    settings.mMaxStrength = desc.pushForce;
    settings.mMaxSlopeAngle = desc.maxSlope;
    settings.mInnerBodyShape = bodyCapsule(desc.radius, desc.height);
    settings.mInnerBodyLayer = physics::toJolt(CollisionLayer::Character);
    m_impl->character =
        new JPH::CharacterVirtual(&settings, physics::toJolt(desc.position), JPH::Quat::sIdentity(),
                                  desc.userData, &m_impl->world->system);
    // A little more than the step, since the character stands a little above the ground.
    const f32 step = desc.maxStep > 0.0f ? desc.maxStep + settings.mCharacterPadding : 0.0f;
    m_impl->steps.mWalkStairsStepUp = JPH::Vec3(0.0f, step, 0.0f);
    m_impl->steps.mStickToFloorStepDown = JPH::Vec3(0.0f, -step, 0.0f);
    setPosition(desc.position);
}

Character::~Character() = default;
Character::Character(Character&& other) noexcept = default;
Character& Character::operator=(Character&& other) noexcept = default;

void Character::move(const math::Vec3& velocity, f32 seconds)
{
    KAY_PROFILE_ZONE("Move the character");
    KAY_ASSERT(seconds > 0.0f);
    JPH::CharacterVirtual& character = *m_impl->character;
    const math::Vec3 from = position();
    character.SetLinearVelocity(physics::toJolt(velocity));
    character.ExtendedUpdate(seconds, physics::toJolt(m_impl->world->gravity), m_impl->steps, m_impl->trees,
                             m_impl->layers, {}, {}, m_impl->world->stepMemory);
    m_impl->velocity = (position() - from) / seconds;
}

void Character::setPosition(const math::Vec3& position)
{
    m_impl->character->SetPosition(physics::toJolt(position));
    m_impl->character->SetLinearVelocity(JPH::Vec3::sZero());
    m_impl->character->RefreshContacts(m_impl->trees, m_impl->layers, {}, {}, m_impl->world->stepMemory);
    m_impl->velocity = math::Vec3(0.0f);
}

bool Character::setHeight(f32 height)
{
    if (height == m_impl->height)
    {
        return true;
    }
    if (!m_impl->character->SetShape(standingCapsule(m_impl->radius, height), kMaxStandingPenetration,
                                     m_impl->trees, m_impl->layers, {}, {}, m_impl->world->stepMemory))
    {
        return false;
    }
    m_impl->character->SetInnerBodyShape(bodyCapsule(m_impl->radius, height));
    m_impl->height = height;
    return true;
}

math::Vec3 Character::position() const
{
    return physics::fromJolt(m_impl->character->GetPosition());
}

f32 Character::height() const
{
    return m_impl->height;
}

f32 Character::radius() const
{
    return m_impl->radius;
}

math::Vec3 Character::velocity() const
{
    return m_impl->velocity;
}

Ground Character::ground() const
{
    const JPH::CharacterVirtual& character = *m_impl->character;
    Ground ground;
    switch (character.GetGroundState())
    {
        case JPH::CharacterBase::EGroundState::OnGround:
            ground.state = Ground::State::Walkable;
            break;
        case JPH::CharacterBase::EGroundState::OnSteepGround:
            ground.state = Ground::State::Steep;
            break;
        case JPH::CharacterBase::EGroundState::NotSupported:
        case JPH::CharacterBase::EGroundState::InAir:
            return ground;
    }
    ground.position = physics::fromJolt(character.GetGroundPosition());
    ground.normal = physics::fromJolt(character.GetGroundNormal());
    ground.velocity = physics::fromJolt(character.GetGroundVelocity());
    ground.body = fromJolt(character.GetGroundBodyID());
    ground.userData = character.GetGroundUserData();
    return ground;
}

BodyId Character::body() const
{
    return fromJolt(m_impl->character->GetInnerBodyID());
}

} // namespace kay::physics

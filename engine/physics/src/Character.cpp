// SPDX-License-Identifier: MIT
#include "kay/physics/Character.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "Jolt.h"
#include "LayerFilters.h"
#include "ShapeImpl.h"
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

// Jolt pushes a body with the whole force of the character each time that it meets it, and in one move it
// meets it again and again: while it slides, and then while it tries to step on it. Here only the first one
// counts, so that the force is the one of CharacterDesc::pushForce.
class PushOnce final : public JPH::CharacterContactListener
{
public:
    explicit PushOnce(f32 force) : m_force(force) { m_pushed.reserve(kUsualContacts); }

    void setCharacter(JPH::CharacterVirtual& character)
    {
        m_character = &character;
        character.SetListener(this);
    }

    void beginMove() { m_pushed.clear(); }

    // Before each push, and also when nothing comes of it.
    bool OnContactValidate(const JPH::CharacterVirtual* /*character*/,
                           const JPH::CharacterContact& contact) override
    {
        const bool pushed = std::ranges::find(m_pushed, contact.mBodyB) != m_pushed.end();
        m_character->SetMaxStrength(pushed ? 0.0f : m_force);
        return true;
    }

    // Just before the first push of a move through a contact, and only then.
    void OnContactAdded(const JPH::CharacterVirtual* /*character*/, const JPH::CharacterContact& contact,
                        JPH::CharacterContactSettings& /*settings*/) override
    {
        m_pushed.push_back(contact.mBodyB);
    }

    void OnContactPersisted(const JPH::CharacterVirtual* character, const JPH::CharacterContact& contact,
                            JPH::CharacterContactSettings& settings) override
    {
        OnContactAdded(character, contact, settings);
    }

private:
    // More than those of who walks among the furniture: beyond them, the list grows.
    static constexpr usize kUsualContacts = 32;

    JPH::CharacterVirtual* m_character = nullptr;
    f32 m_force;
    std::vector<JPH::BodyID> m_pushed; // in this move
};

} // namespace

struct Character::Impl
{
    explicit Impl(const CharacterDesc& desc)
        : radius(desc.radius), height(desc.height), pushes(desc.pushForce)
    {
    }

    PhysicsWorld::Impl* world = nullptr;
    JPH::Ref<JPH::CharacterVirtual> character;
    JPH::CharacterVirtual::ExtendedUpdateSettings steps;
    f32 radius;
    f32 height;
    PushOnce pushes;
    math::Vec3 velocity{0.0f};
    // It was on ground where it could stand, and has not been in the air since then: it follows the ground
    // down.
    bool followsGround = false;
    MaskTreeFilter trees{kObstacles};
    MaskLayerFilter layers{kObstacles};

    void updateGround()
    {
        // On something too steep it goes on as it was: going down a step, its edge is that for a while.
        const JPH::CharacterBase::EGroundState state = character->GetGroundState();
        if (state != JPH::CharacterBase::EGroundState::OnSteepGround)
        {
            followsGround = state == JPH::CharacterBase::EGroundState::OnGround;
        }
    }
};

Character::Character(PhysicsWorld& world, const CharacterDesc& desc) : m_impl(std::make_unique<Impl>(desc))
{
    m_impl->world = world.m_impl.get();
    JPH::CharacterVirtualSettings settings;
    settings.mShape = standingCapsule(desc.radius, desc.height);
    settings.mMass = desc.mass;
    settings.mMaxSlopeAngle = desc.maxSlope;
    // Only what touches the lower half sphere holds it: not a ceiling.
    settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -desc.radius);
    settings.mInnerBodyShape = bodyCapsule(desc.radius, desc.height);
    settings.mInnerBodyLayer = physics::toJolt(CollisionLayer::Character);
    m_impl->character =
        new JPH::CharacterVirtual(&settings, physics::toJolt(desc.position), JPH::Quat::sIdentity(),
                                  desc.userData, &m_impl->world->system);
    m_impl->pushes.setCharacter(*m_impl->character);
    if (desc.maxStep > 0.0f)
    {
        // Once it has lifted its feet, their round shape climbs on its own an edge that is higher by this.
        const f32 roundness = desc.radius * (1.0f - std::cos(desc.maxSlope));
        // A little more, since the character stands a little above the ground.
        const f32 up = std::max(desc.maxStep - roundness, 0.0f) + settings.mCharacterPadding;
        m_impl->steps.mWalkStairsStepUp = JPH::Vec3(0.0f, up, 0.0f);
        m_impl->steps.mStickToFloorStepDown =
            JPH::Vec3(0.0f, -desc.maxStep - settings.mCharacterPadding, 0.0f);
    }
    else
    {
        m_impl->steps.mWalkStairsStepUp = JPH::Vec3::sZero();
        m_impl->steps.mStickToFloorStepDown = JPH::Vec3::sZero();
    }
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
    m_impl->pushes.beginMove();
    character.SetLinearVelocity(physics::toJolt(velocity));
    JPH::CharacterVirtual::ExtendedUpdateSettings steps = m_impl->steps;
    if (!m_impl->followsGround)
    {
        // Jolt would do it after a wall too, which holds nobody who falls along it.
        steps.mStickToFloorStepDown = JPH::Vec3::sZero();
    }
    character.ExtendedUpdate(seconds, physics::toJolt(m_impl->world->gravity), steps, m_impl->trees,
                             m_impl->layers, {}, {}, m_impl->world->stepMemory);
    m_impl->velocity = (position() - from) / seconds;
    m_impl->updateGround();
}

void Character::setPosition(const math::Vec3& position)
{
    m_impl->character->SetPosition(physics::toJolt(position));
    m_impl->character->SetLinearVelocity(JPH::Vec3::sZero());
    m_impl->character->RefreshContacts(m_impl->trees, m_impl->layers, {}, {}, m_impl->world->stepMemory);
    m_impl->velocity = math::Vec3(0.0f);
    m_impl->followsGround = false;
    m_impl->updateGround();
}

void Character::restore(const math::Vec3& position, bool followsGround)
{
    setPosition(position);
    m_impl->followsGround = followsGround;
}

bool Character::followsGround() const
{
    return m_impl->followsGround;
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
    if (const JPH::Body* const body =
            m_impl->world->system.GetBodyLockInterfaceNoLock().TryGetBody(character.GetGroundBodyID()))
    {
        ground.surface = surfaceOf(*body->GetShape(), character.GetGroundSubShapeID());
    }
    return ground;
}

BodyId Character::body() const
{
    return fromJolt(m_impl->character->GetInnerBodyID());
}

} // namespace kay::physics

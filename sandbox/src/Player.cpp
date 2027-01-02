// SPDX-License-Identifier: MIT
#include "Player.h"

#include <array>
#include <cmath>
#include <string>
#include <vector>

#include <imgui.h>

#include "SharedGame.h"
#include "kay/assets/Mesh.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/game/Body.h"
#include "kay/scene/Components.h"

namespace kay::sandbox
{
namespace
{

using math::Vec3;

// From the middle of the character to its hand.
constexpr f32 kArm = 0.55f; // meters
constexpr f32 kHandBelowEyes = 0.1f;

constexpr u32 kSlices = 32;
constexpr u32 kStacks = 17; // odd: a band across the middle, which becomes the side of the capsule
constexpr Vec3 kVisorSize{0.36f, 0.13f, 0.16f};
constexpr Vec3 kVisorPlace{0.0f, 1.6f, -0.25f};

[[nodiscard]] u32 addMaterial(assets::SceneAsset& asset, std::string name, const Vec3& color, f32 roughness)
{
    assets::Material& material = asset.materials.emplace_back();
    material.name = std::move(name);
    material.baseColorFactor = {color.r, color.g, color.b, 1.0f};
    material.metallicFactor = 0.0f;
    material.roughnessFactor = roughness;
    return static_cast<u32>(asset.materials.size() - 1);
}

// Adds `part` to the end of `mesh`, with its vertices at `offset` and `size` times as large.
void append(assets::SceneMesh& mesh, const assets::Mesh& part, const Vec3& offset, const Vec3& size,
            u32 material)
{
    const auto firstVertex = static_cast<u32>(mesh.vertices.size());
    assets::MeshPart& added = mesh.parts.emplace_back();
    added.firstIndex = static_cast<u32>(mesh.indices.size());
    added.indexCount = static_cast<u32>(part.indices.size());
    added.material = material;
    for (assets::MeshVertex vertex : part.vertices)
    {
        for (usize axis = 0; axis < 3; ++axis)
        {
            const int i = static_cast<int>(axis);
            vertex.position[axis] = vertex.position[axis] * size[i] + offset[i];
        }
        mesh.vertices.push_back(vertex);
    }
    for (const u16 index : part.indices)
    {
        mesh.indices.push_back(firstVertex + index);
    }
}

} // namespace

std::optional<PlayerView> parsePlayerView(std::string_view text)
{
    if (text == "first")
    {
        return PlayerView::FirstPerson;
    }
    if (text == "third")
    {
        return PlayerView::ThirdPerson;
    }
    return std::nullopt;
}

assets::SceneAsset makePlayerAsset()
{
    const physics::CharacterDesc size;
    assets::SceneAsset asset;
    const u32 glass = addMaterial(asset, "Visor", {0.02f, 0.03f, 0.05f}, 0.1f);
    assets::Mesh capsule = assets::makeSphere(size.radius, kSlices, kStacks);
    const f32 halfSide = 0.5f * size.height - size.radius;
    for (assets::MeshVertex& vertex : capsule.vertices)
    {
        vertex.position[1] += vertex.position[1] > 0.0f ? halfSide : -halfSide;
    }
    constexpr std::array<Vec3, kPlayerColors> kSuits = {
        {{0.85f, 0.30f, 0.04f}, {0.05f, 0.35f, 0.80f}, {0.15f, 0.60f, 0.10f}, {0.70f, 0.60f, 0.08f}}};
    for (const Vec3& color : kSuits)
    {
        const u32 suit = addMaterial(asset, "Suit", color, 0.55f);
        assets::SceneMesh& mesh = asset.meshes.emplace_back();
        mesh.name = "Player";
        append(mesh, capsule, {0.0f, 0.5f * size.height, 0.0f}, Vec3(1.0f), suit);
        append(mesh, assets::makeCube(1.0f), kVisorPlace, kVisorSize, glass);
        assets::computeBounds(mesh);
    }
    return asset;
}

Player::Player(SharedGame& game, scene::Scene& scene, physics::PhysicsWorld& physics, PlayerInput& input,
               game::CharacterSettings& settings, u32 mesh)
    : m_game(&game), m_scene(&scene), m_physics(&physics), m_input(&input), m_settings(&settings),
      m_mesh(mesh), m_meshBounds(makePlayerAsset().meshes.front().bounds)
{
}

game::Character& Player::character() const
{
    auto* const character = m_scene->world().get<game::Character>(m_entity);
    KAY_ASSERT_MSG(character != nullptr, "Nobody walks");
    return *character;
}

bool Player::enter(PlayerView view)
{
    KAY_ASSERT_MSG(!isWalking(), "Somebody walks already");
    m_view = view;
    if (!m_game->walk(m_scene->camera()))
    {
        return false; // already logged why
    }
    find();
    return true;
}

void Player::leave()
{
    m_game->stopWalking();
    find();
}

void Player::find()
{
    const scene::Entity found = m_game->character();
    if (found == m_entity)
    {
        return;
    }
    const bool wasWalking = isWalking();
    m_entity = found;
    if (!isWalking())
    {
        m_mouseFree = false;
        m_scene->camera().verticalFov = m_freeFieldOfView;
        m_input->enablePlayer(false);
        m_reached.reset();
        return;
    }
    m_eyes = character().eyes(1.0f);
    m_behind.restart();
    if (!wasWalking)
    {
        m_freeFieldOfView = m_scene->camera().verticalFov;
        m_mouseFree = false;
        m_input->enablePlayer(true);
    }
}

void Player::reach()
{
    // From behind, in third person, the way to the eyes is not counted; the character is not in the way.
    const scene::Camera& camera = m_scene->camera();
    const std::optional<physics::QueryHit> hit =
        m_physics->castRay(camera.position, camera.forward(), glm::distance(camera.position, m_eyes) + kReach,
                           physics::kSolidLayers.without(physics::CollisionLayer::Character));
    m_reached.reset();
    if (hit)
    {
        m_reached = Reached{game::entityOf(hit->userData), hit->distance};
        m_reachedSeconds = kReachSeconds;
    }
}

void Player::show(PlayerView view)
{
    m_view = view;
    m_behind.restart();
}

void Player::showCharacters(f32 alpha)
{
    scene::World& world = m_scene->world();
    m_toShow.clear();
    world.each<const game::PlayerCharacter>([&](scene::Entity entity, const game::PlayerCharacter&)
                                            { m_toShow.push_back(entity); });
    for (const scene::Entity entity : m_toShow)
    {
        const bool isOwn = entity == m_entity;
        const bool isShown = !isOwn || m_view == PlayerView::ThirdPerson;
        auto* look = world.get<PlayerLook>(entity);
        if (!isShown)
        {
            if (look != nullptr)
            {
                world.destroy(look->body);
                world.remove<PlayerLook>(entity);
            }
            continue;
        }
        const game::PlayerCharacter player = *world.get<game::PlayerCharacter>(entity);
        if (look == nullptr)
        {
            scene::EntityDesc desc;
            desc.name = "Player body";
            desc.parent = entity;
            const scene::Entity body = m_scene->createEntity(desc);
            world.add(body, scene::MeshInstance(m_mesh + m_game->slotOf(player.id()) % kPlayerColors,
                                                m_meshBounds));
            world.add(entity, PlayerLook{body});
            look = world.get<PlayerLook>(entity);
        }
        // Until it can bend its knees, it gets shorter.
        const f32 squeeze = player.height / m_game->characterDesc().body.height;
        Vec3 place(0.0f);
        if (isOwn)
        {
            const auto* const motion = world.get<game::Motion>(entity);
            const math::Pose pose = math::interpolate(motion->previous(), motion->current(), alpha);
            place = glm::inverse(pose.rotation) * m_game->characterOffset();
        }
        const math::Mat4 matrix =
            glm::scale(glm::translate(math::Mat4(1.0f), place), Vec3(1.0f, squeeze, 1.0f));
        auto* const transform = world.get<scene::Transform>(look->body);
        if (transform->matrix() != matrix)
        {
            transform->set(matrix);
        }
    }
}

void Player::beginFrame()
{
    find();
    if (m_input->togglesWalking())
    {
        if (isWalking())
        {
            leave();
        }
        else
        {
            enter(m_view); // a failure is in the log
        }
        return;
    }
    if (!isWalking())
    {
        return;
    }
    if (m_input->togglesMouse())
    {
        m_mouseFree = !m_mouseFree;
    }
    if (m_input->switchesView())
    {
        show(m_view == PlayerView::FirstPerson ? PlayerView::ThirdPerson : PlayerView::FirstPerson);
    }
    game::turnCamera(m_scene->camera(), m_input->look());
    if (m_input->interacts())
    {
        reach();
    }
}

void Player::step()
{
    m_input->beginStep();
    if (!isWalking())
    {
        return;
    }
    const f32 yaw = m_scene->camera().yaw;
    game::CharacterInput input = m_input->character(yaw);
    input.faceForward = m_view == PlayerView::FirstPerson;
    if (m_towards != math::Vec2(0.0f))
    {
        const math::Vec2 forward(-std::sin(yaw), -std::cos(yaw));
        const math::Vec2 right(-forward.y, forward.x);
        const math::Vec2 towards = glm::normalize(m_towards);
        input.move += math::Vec2(glm::dot(towards, right), glm::dot(towards, forward));
    }
    m_game->setInput(input, m_settings->movement);
}

void Player::skipSteps()
{
    m_input->beginStep();
}

void Player::endFrame(f32 alpha, f32 seconds)
{
    find(); // who has fallen out of the scene is another by now
    showCharacters(alpha);
    if (!isWalking())
    {
        return;
    }
    scene::Camera& camera = m_scene->camera();
    camera.verticalFov = math::radians(m_settings->fieldOfView);
    m_eyes = character().eyes(alpha) + m_game->characterOffset();
    m_reachedSeconds -= seconds;
    if (m_reachedSeconds <= 0.0f)
    {
        m_reached.reset();
    }
    if (m_view == PlayerView::FirstPerson)
    {
        camera.position = m_eyes;
        return;
    }
    m_behind.update(camera, m_eyes, *m_physics, m_settings->thirdPerson, seconds);
}

Vec3 Player::hand(f32 radius) const
{
    const f32 yaw = m_scene->camera().yaw;
    const Vec3 ahead(-std::sin(yaw), 0.0f, -std::cos(yaw));
    const Vec3 shoulder = m_eyes - Vec3(0.0f, kHandBelowEyes, 0.0f);
    const std::optional<physics::QueryHit> wall = m_physics->sweep(
        physics::CollisionShape::sphere(radius), {shoulder}, ahead, kArm, m_settings->thirdPerson.obstacles);
    return shoulder + ahead * (wall ? wall->distance : kArm);
}

void Player::drawPanelSection()
{
    if (!ImGui::CollapsingHeader("Player"))
    {
        return;
    }
    if (ImGui::Button(isWalking() ? "Back to the free camera (P)" : "Walk from here (P)"))
    {
        if (isWalking())
        {
            leave();
        }
        else
        {
            enter(m_view); // a failure is in the log
        }
    }
    int view = static_cast<int>(m_view);
    bool changed = ImGui::RadioButton("First person", &view, static_cast<int>(PlayerView::FirstPerson));
    ImGui::SameLine();
    changed |= ImGui::RadioButton("Third person (V)", &view, static_cast<int>(PlayerView::ThirdPerson));
    if (changed && isWalking())
    {
        show(static_cast<PlayerView>(view));
    }
    m_view = static_cast<PlayerView>(view);

    constexpr ImGuiSliderFlags kFlags = ImGuiSliderFlags_AlwaysClamp;
    ImGui::SliderFloat("Field of view", &m_settings->fieldOfView, game::kMinFieldOfView,
                       game::kMaxFieldOfView, "%.0f\xC2\xB0", kFlags);
    ImGui::SetItemTooltip("Vertical, of who walks.");
    ImGui::SliderFloat("Camera distance", &m_settings->thirdPerson.distance, game::kMinCameraDistance,
                       game::kMaxCameraDistance, "%.1f m", kFlags);
    ImGui::SliderFloat("Camera height", &m_settings->thirdPerson.height, 0.0f, game::kMaxCameraHeight,
                       "%.2f m", kFlags);
    ImGui::SetItemTooltip("Above the eyes, in third person.");
    game::CharacterMovement& movement = m_settings->movement;
    ImGui::SliderFloat("Walking speed", &movement.walkSpeed, game::kMinCharacterSpeed,
                       game::kMaxCharacterSpeed, "%.1f m/s", kFlags);
    ImGui::SliderFloat("Running speed", &movement.runSpeed, game::kMinCharacterSpeed,
                       game::kMaxCharacterSpeed, "%.1f m/s", kFlags);
    ImGui::SliderFloat("Jump", &movement.jumpHeight, 0.0f, game::kMaxJumpHeight, "%.2f m", kFlags);
    if (isWalking())
    {
        const game::Character& who = character();
        const Vec3 velocity = who.velocity();
        ImGui::Text("%s%s, %.2f m/s", who.isOnGround() ? "On the ground" : "In the air",
                    who.isCrouched() ? ", crouched" : "",
                    static_cast<f64>(std::hypot(velocity.x, velocity.z)));
        if (m_reached)
        {
            const auto* const name = m_scene->world().get<scene::Name>(m_reached->entity);
            ImGui::Text("Interact: %s, %.2f m", name != nullptr ? name->text.c_str() : "?",
                        static_cast<f64>(m_reached->distance));
        }
        else
        {
            ImGui::TextUnformatted("Interact (E): nothing");
        }
        ImGui::TextUnformatted(m_mouseFree ? "Tab: the mouse turns the view"
                                           : "Tab: the mouse is for the panel");
    }
}

} // namespace kay::sandbox

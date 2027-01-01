// SPDX-License-Identifier: MIT
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h> // to take a widget by its id

#include "PropertyGrid.h"
#include "kay/core/Guid.h"
#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/Reflection.h"

namespace kay::tests
{

enum class PropertyShape : u8
{
    Round,
    Flat,
};

struct PropertyInner
{
    f32 angle = 0.5f; // radians
    bool on = false;
};

// One field for each widget.
struct Properties
{
    bool flag = false;
    i32 count = 3;
    u32 level = 2;
    u32 size = 1024;
    f32 mass = 1.0f;
    f32 speed = 2.0f;
    PropertyShape shape = PropertyShape::Round;
    std::array<f32, 3> color{1.0f, 0.5f, 0.0f};
    math::Vec3 position{1.0f, 2.0f, 3.0f};
    math::Quat rotation = glm::identity<math::Quat>();
    std::string name = "before";
    Guid mesh{1, 2};
    std::optional<PropertyInner> inner;
};

KAY_DESCRIBED(PropertyShape);
KAY_DESCRIBED(PropertyInner);
KAY_DESCRIBED(Properties);

namespace
{
constexpr std::array<u32, 3> kSizes{512, 1024, 2048};
} // namespace

KAY_REFLECT_ENUM(PropertyShape, "tests.PropertyShape", KAY_ENUM_VALUE(Round, "round"),
                 KAY_ENUM_VALUE(Flat, "flat"))
KAY_REFLECT(PropertyInner, "tests.PropertyInner", 1,
            KAY_FIELD(angle, .description = "How wide", .unit = "rad", .min = 0.0, .max = 1.5,
                      .hint = FieldHint::Angle),
            KAY_FIELD(on))
KAY_REFLECT(Properties, "tests.Properties", 1, KAY_FIELD(flag, .description = "Yes or no"), KAY_FIELD(count),
            KAY_FIELD(level, .min = 1.0, .max = 8.0), KAY_FIELD(size, .choices = kSizes),
            KAY_FIELD(mass, .unit = "kg", .min = 0.0, .max = 50000.0),
            KAY_FIELD(speed, .unit = "%", .min = 0.0), KAY_FIELD(shape),
            KAY_FIELD(color, .min = 0.0, .hint = FieldHint::Color), KAY_FIELD(position, .unit = "m"),
            KAY_FIELD(rotation), KAY_FIELD(name), KAY_FIELD(mesh), KAY_FIELD(inner))

} // namespace kay::tests

namespace
{

using kay::f32;
using kay::u32;
using kay::editor::PropertyEdit;
using kay::editor::PropertyGrid;
using kay::tests::Properties;

// An ImGui with nobody who draws it, and a window with a grid in it.
struct GridFixture
{
    ImGuiContext* context = ImGui::CreateContext();
    PropertyGrid grid;
    PropertyGrid::Options options;
    Properties object;
    std::optional<PropertyEdit> edit; // the last one
    u32 edits = 0;

    GridFixture()
    {
        ImGui::SetCurrentContext(context);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.ConfigDebugIsDebuggerPresent = false;
        frames(3);
    }
    ~GridFixture()
    {
        for (ImTextureData* const texture : ImGui::GetPlatformIO().Textures)
        {
            texture->SetStatus(ImTextureStatus_Destroyed);
        }
        ImGui::DestroyContext(context);
    }
    GridFixture(const GridFixture&) = delete;
    GridFixture& operator=(const GridFixture&) = delete;

    void frame(const std::function<void()>& during = {})
    {
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(800.0f, 800.0f);
        io.DeltaTime = 1.0f / 60.0f;
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(600.0f, 800.0f));
        ImGui::Begin("Grid", nullptr, ImGuiWindowFlags_NoSavedSettings);
        if (during)
        {
            during();
        }
        if (std::optional<PropertyEdit> now = grid.draw(kay::typeOf<Properties>(), &object, options))
        {
            edit = std::move(now);
            ++edits;
        }
        ImGui::End();
        ImGui::Render();
        for (ImTextureData* const texture : ImGui::GetPlatformIO().Textures)
        {
            if (texture->Status != ImTextureStatus_Destroyed)
            {
                texture->SetTexID(ImTextureID{1});
                texture->SetStatus(ImTextureStatus_OK);
            }
        }
    }
    void frames(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            frame();
        }
    }

    // The widget of a field; `part` is the component of a vector.
    [[nodiscard]] static ImGuiID idOf(std::string_view path, const char* label = "##value", int part = -1)
    {
        const ImGuiWindow* const window = ImGui::FindWindowByName("Grid");
        ImGuiID id = ImHashStr(path.data(), path.size(), window->ID);
        id = ImHashStr(label, 0, id);
        return part < 0 ? id : ImHashData(&part, sizeof(part), id);
    }
    // As the keyboard does: a box changes, a list opens, a number becomes a text to write.
    void activate(ImGuiID id, ImGuiActivateFlags flags = ImGuiActivateFlags_None)
    {
        frame(
            [this, id, flags]
            {
                ImGui::ActivateItemByID(id);
                context->NavNextActivateFlags = flags;
            });
        frames(2);
    }
    void type(ImGuiID id, const char* text)
    {
        activate(id, ImGuiActivateFlags_PreferInput);
        key(ImGuiKey_A, true); // all of it, to write over it
        ImGui::GetIO().AddInputCharactersUTF8(text);
        frames(2);
        key(ImGuiKey_Enter);
        frames(2);
    }
    void key(ImGuiKey key, bool withCtrl = false)
    {
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, withCtrl);
        io.AddKeyEvent(key, true);
        frames(2);
        io.AddKeyEvent(key, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frames(2);
    }
    // An entry of the list that is open.
    void choose(const char* label)
    {
        const ImGuiWindow* const popup = ImGui::GetTopMostPopupModal() != nullptr
                                             ? ImGui::GetTopMostPopupModal()
                                             : context->OpenPopupStack.back().Window;
        REQUIRE(popup != nullptr);
        activate(ImHashStr(label, 0, popup->ID));
    }
};

[[nodiscard]] std::string pathOf(const std::optional<PropertyEdit>& edit)
{
    return edit ? edit->path : std::string();
}

} // namespace

TEST_CASE("editor::labelOf: a name as people read it")
{
    CHECK(kay::editor::labelOf("innerConeAngle") == "Inner cone angle");
    CHECK(kay::editor::labelOf("mass") == "Mass");
    CHECK(kay::editor::labelOf("").empty());
}

TEST_CASE("editor::PropertyGrid: each widget writes its own field and nothing else")
{
    GridFixture fixture;
    CHECK(fixture.edits == 0);
    Properties expected;
    const auto check = [&](std::string_view path)
    {
        CAPTURE(path);
        CHECK(pathOf(fixture.edit) == path);
        CHECK(kay::equalValues(kay::typeOf<Properties>(), &fixture.object, &expected));
        // What the program makes of it goes on from there.
        expected = fixture.object;
        fixture.edit.reset();
    };

    fixture.activate(GridFixture::idOf("flag"));
    expected.flag = true;
    check("flag");

    fixture.type(GridFixture::idOf("count"), "-12");
    expected.count = -12;
    check("count");

    fixture.type(GridFixture::idOf("level"), "99"); // beyond its range
    expected.level = 8;
    check("level");

    fixture.activate(GridFixture::idOf("size"));
    fixture.choose("2048");
    expected.size = 2048;
    check("size");

    fixture.type(GridFixture::idOf("mass"), "75.5");
    expected.mass = 75.5f;
    check("mass");

    fixture.type(GridFixture::idOf("speed"), "-3"); // below its only end
    expected.speed = 0.0f;
    check("speed");

    fixture.activate(GridFixture::idOf("shape"));
    fixture.choose("Flat");
    expected.shape = kay::tests::PropertyShape::Flat;
    check("shape");

    fixture.type(GridFixture::idOf("position", "##value", 1), "4.25");
    expected.position.y = 4.25f;
    check("position");

    fixture.type(GridFixture::idOf("name"), "after");
    expected.name = "after";
    check("name");

    // The rotation in degrees, around the three axes.
    fixture.type(GridFixture::idOf("rotation", "##value", 1), "60");
    const kay::math::Quat turned =
        glm::angleAxis(kay::math::radians(60.0f), kay::math::Vec3(0.0f, 1.0f, 0.0f));
    CHECK(pathOf(fixture.edit) == "rotation");
    CHECK(std::abs(glm::dot(fixture.object.rotation, turned)) == doctest::Approx(1.0));
    expected.rotation = fixture.object.rotation;
    check("rotation");

    // A struct that may not be there, and a field in it, in degrees too.
    fixture.activate(GridFixture::idOf("inner", "Has a inner"));
    REQUIRE(fixture.object.inner.has_value());
    expected.inner.emplace();
    check("inner");
    fixture.activate(ImHashStr("##value", 0, GridFixture::idOf("inner", "inner.on")));
    expected.inner->on = true;
    check("inner.on");
    fixture.type(ImHashStr("##value", 0, GridFixture::idOf("inner", "inner.angle")), "45");
    CHECK(fixture.object.inner->angle == doctest::Approx(kay::math::radians(45.0f)));
    expected.inner->angle = fixture.object.inner->angle;
    check("inner.angle");

    // A color as the screen shows it, which is linear in the field: the other channels do not change.
    fixture.type(ImHashStr("##Z", 0, GridFixture::idOf("color")), "0.5");
    CHECK(fixture.object.color[2] == doctest::Approx(0.214).epsilon(0.01));
    expected.color[2] = fixture.object.color[2];
    check("color");
}

TEST_CASE("editor::PropertyGrid: a hidden field is not there, and a Guid is up to the program")
{
    GridFixture fixture;
    const std::array<std::string_view, 1> hidden{"flag"};
    fixture.options.hidden = hidden;
    u32 asked = 0;
    fixture.options.chooseGuid = [&asked](const kay::FieldInfo& field, kay::Guid& guid)
    {
        CHECK(field.name == "mesh");
        ++asked;
        guid = kay::Guid{3, 4};
        return asked == 2;
    };
    fixture.activate(GridFixture::idOf("flag"));
    CHECK_FALSE(fixture.object.flag);
    CHECK(asked == 3);
    CHECK(pathOf(fixture.edit) == "mesh");
    CHECK(fixture.edits == 1);
    CHECK((fixture.object.mesh == kay::Guid{3, 4}));
}

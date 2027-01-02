// SPDX-License-Identifier: MIT
// The descriptions of the types (kay/core/Reflection.h): their fields, read and written by name.
#include <array>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/Reflection.h"
#include "kay/core/CVar.h"
#include "kay/core/Guid.h"
#include "kay/core/Reflection.h"
#include "kay/core/ReflectionCVars.h"
#include "kay/core/Types.h"
#include "kay/math/Reflection.h"
#include "kay/render/Reflection.h"
#include "kay/render/RenderCVars.h"
#include "kay/scene/Reflection.h"

namespace kay::tests
{
namespace
{

enum class Shape : u8
{
    Round,
    Flat,
    Tall,
};

// Values with a sign, and far apart.
enum class Level : i16
{
    Below = -300,
    Ground = 0,
    Above = 300,
};

struct Bulb
{
    f32 power = 40.0f;
    Shape shape = Shape::Flat;
};

struct Lamp
{
    static constexpr std::array<u32, 3> kSockets = {14, 27, 40};

    std::string name = "lamp";
    bool lit = true;
    i32 floor = -1;
    u8 dimmer = 255;
    u32 socket = 27;
    f64 hours = 0.1;
    Level level = Level::Ground;
    math::Vec3 color{1.0f, 0.5f, 0.25f};
    std::array<f32, 2> size = {1.0f, 2.0f};
    math::Quat turn = glm::identity<math::Quat>();
    Guid model;
    Bulb bulb;
    std::vector<Bulb> spares;
    std::vector<f32> scratches;
    std::optional<Bulb> night;   // a second light, if it has one
    std::optional<f32> discount; // in the shop
    // A lamp with lamps on it.
    std::vector<Lamp> branches;
    int secret = 7; // not described
};

// Beside the types, in their namespace.
KAY_REFLECT_ENUM(Shape, "tests.Shape", KAY_ENUM_VALUE(Round, "round"), KAY_ENUM_VALUE(Flat, "flat"),
                 KAY_ENUM_VALUE(Tall, "tall"))
KAY_REFLECT_ENUM(Level, "tests.Level", KAY_ENUM_VALUE(Below, "below"), KAY_ENUM_VALUE(Ground, "ground"),
                 KAY_ENUM_VALUE(Above, "above"))
KAY_REFLECT(Bulb, "tests.Bulb", 3,
            KAY_FIELD(power, .description = "How much it uses", .unit = "W", .min = 0.0, .max = 100.0),
            KAY_FIELD(shape))
KAY_REFLECT(Lamp, "tests.Lamp", 2, KAY_FIELD(name), KAY_FIELD(lit), KAY_FIELD(floor, .min = -3, .max = 9),
            KAY_FIELD(dimmer), KAY_FIELD(socket, .choices = Self::kSockets), KAY_FIELD(hours, .min = 0.1),
            KAY_FIELD(level), KAY_FIELD(color, .min = 0.0, .hint = FieldHint::Color), KAY_FIELD(size),
            KAY_FIELD(turn), KAY_FIELD(model), KAY_FIELD(bulb), KAY_FIELD(spares),
            KAY_FIELD(scratches, .max = 0.1), KAY_FIELD(night), KAY_FIELD(discount, .min = 0.0, .max = 1.0),
            KAY_FIELD_NAMED("arms", branches))

static_assert(typeId("render.Light") != typeId("render.light"));
static_assert(typeId("") == 0xcbf2'9ce4'8422'2325u);
static_assert(typeId("a") == 0xaf63'dc4c'8601'ec8cu); // the reference value of FNV-1a

TEST_CASE("core::Reflection: the fields come in the order of the description, with what it says of them")
{
    const TypeInfo& type = typeOf<Lamp>();
    CHECK((type.kind == TypeKind::Struct));
    CHECK(type.name == "tests.Lamp");
    CHECK(type.id == typeId("tests.Lamp"));
    CHECK(type.version == 2);
    CHECK(type.size == sizeof(Lamp));
    const std::vector<std::string_view> expected = {
        "name", "lit",   "floor", "dimmer", "socket",    "hours", "level",    "color", "size",
        "turn", "model", "bulb",  "spares", "scratches", "night", "discount", "arms"};
    std::vector<std::string_view> names;
    for (const FieldInfo& field : type.fields)
    {
        names.push_back(field.name);
    }
    CHECK((names == expected));

    const FieldInfo* const power = findField(typeOf<Bulb>(), "power");
    REQUIRE(power != nullptr);
    CHECK(power->meta.description == "How much it uses");
    CHECK(power->meta.unit == "W");
    CHECK(power->meta.min == 0.0);
    CHECK(power->meta.max == 100.0);
    CHECK((power->meta.hint == FieldHint::None));
    CHECK((findField(type, "color")->meta.hint == FieldHint::Color));
    CHECK_FALSE(findField(type, "lit")->meta.hasRange());
    CHECK(findField(type, "secret") == nullptr);
    CHECK(findField(type, "branches") == nullptr);

    // A list of itself.
    const TypeInfo& arms = findField(type, "arms")->type();
    CHECK((arms.kind == TypeKind::List));
    CHECK(&arms.element() == &type);
}

TEST_CASE("core::Reflection: an optional is a list of none or one")
{
    const TypeInfo& type = findField(typeOf<Lamp>(), "night")->type();
    CHECK((type.kind == TypeKind::Optional));
    CHECK(&type.element() == &typeOf<Bulb>());
    CHECK(isSameType(type, typeOf<std::optional<Bulb>>()));
    CHECK_FALSE(isSameType(type, typeOf<std::vector<Bulb>>()));
    CHECK_FALSE(isSameType(type, typeOf<std::optional<f32>>()));

    std::optional<Bulb> bulb;
    CHECK(listSize(type, &bulb) == 0);
    type.list->resize(&bulb, 1);
    REQUIRE(bulb.has_value());
    CHECK(bulb->power == 40.0f);
    bulb->power = 2.0f;
    type.list->resize(&bulb, 1); // there already
    CHECK(bulb->power == 2.0f);
    CHECK(listElement(type, &bulb, 0) == &*bulb);
    type.list->resize(&bulb, 0);
    CHECK_FALSE(bulb.has_value());

    Lamp lamp;
    CHECK(writeField(lamp, "night", std::optional<Bulb>(Bulb{3.0f, Shape::Tall})));
    REQUIRE(lamp.night.has_value());
    CHECK(lamp.night->power == 3.0f);
    CHECK(writeField(lamp, "discount", std::optional<f32>(0.5f)));
    Lamp other;
    CHECK_FALSE(equalValues(typeOf<Lamp>(), &lamp, &other));
    copyValue(typeOf<Lamp>(), &other, &lamp);
    CHECK(equalValues(typeOf<Lamp>(), &lamp, &other));
    CHECK(writeField(lamp, "night", std::optional<Bulb>()));
    CHECK_FALSE(lamp.night.has_value());

    // The range of what it holds.
    const ExpectedErrors errors;
    CHECK_FALSE(writeField(lamp, "discount", std::optional<f32>(1.5f)));
    other.night->power = -1.0f;
    CHECK(findInvalid(typeOf<Lamp>(), &other) == "night.power is -1: it must be from 0 to 100");
    other.night.reset();
    other.discount = 2.0f;
    CHECK(findInvalid(typeOf<Lamp>(), &other) == "discount is 2: it must be from 0 to 1");
}

TEST_CASE("core::Reflection: a field is read and written by name")
{
    Lamp lamp;
    CHECK((readField<std::string>(lamp, "name") == "lamp"));
    CHECK((readField<f32>(lamp, "bulb.power") == 40.0f));
    CHECK((readField<Shape>(lamp, "bulb.shape") == Shape::Flat));

    CHECK(writeField(lamp, "name", std::string("desk")));
    CHECK(writeField(lamp, "lit", false));
    CHECK(writeField(lamp, "floor", 9));
    CHECK(writeField(lamp, "dimmer", u8{3}));
    CHECK(writeField(lamp, "socket", 14u));
    CHECK(writeField(lamp, "hours", 0.1)); // the end of the range
    CHECK(writeField(lamp, "level", Level::Below));
    CHECK(writeField(lamp, "color", math::Vec3(0.0f, 3.0f, 1.0f)));
    CHECK(writeField(lamp, "size", std::array<f32, 2>{-1.0f, 5.0f}));
    CHECK(writeField(lamp, "turn", math::Quat(0.0f, 1.0f, 0.0f, 0.0f)));
    CHECK(writeField(lamp, "model", Guid{1, 2}));
    CHECK(writeField(lamp, "bulb.power", 100.0f));
    CHECK(writeField(lamp, "bulb", Bulb{5.0f, Shape::Tall}));
    CHECK(writeField(lamp, "spares", std::vector<Bulb>{{1.0f, Shape::Round}, {2.0f, Shape::Tall}}));
    CHECK(writeField(lamp, "scratches", std::vector<f32>{0.1f, -8.0f})); // 0.1f is a little above 0.1

    CHECK(lamp.name == "desk");
    CHECK_FALSE(lamp.lit);
    CHECK(lamp.floor == 9);
    CHECK(lamp.dimmer == 3);
    CHECK(lamp.socket == 14);
    CHECK(lamp.hours == 0.1);
    CHECK((lamp.level == Level::Below));
    CHECK((lamp.color == math::Vec3(0.0f, 3.0f, 1.0f)));
    CHECK((lamp.size == std::array<f32, 2>{-1.0f, 5.0f}));
    CHECK((lamp.turn == math::Quat(0.0f, 1.0f, 0.0f, 0.0f)));
    CHECK((lamp.model == Guid{1, 2}));
    CHECK(lamp.bulb.power == 5.0f);
    CHECK((lamp.bulb.shape == Shape::Tall));
    REQUIRE(lamp.spares.size() == 2);
    CHECK((lamp.spares[1].shape == Shape::Tall));
    CHECK(lamp.scratches.size() == 2);
    CHECK(lamp.secret == 7);
}

TEST_CASE("core::Reflection: another type or an unknown name changes nothing")
{
    const ExpectedErrors errors;
    Lamp lamp;
    CHECK_FALSE(writeField(lamp, "bulb.power", 1.0)); // an f64
    CHECK_FALSE(writeField(lamp, "bulb.power", 1));
    CHECK_FALSE(writeField(lamp, "floor", 1u));
    CHECK_FALSE(writeField(lamp, "level", Shape::Round));
    CHECK_FALSE(writeField(lamp, "color", math::Vec4(0.0f)));
    CHECK_FALSE(writeField(lamp, "spares", std::vector<f32>{1.0f}));
    CHECK_FALSE(writeField(lamp, "secret", 1));
    CHECK_FALSE(writeField(lamp, "bulb.", 1.0f));
    CHECK_FALSE(writeField(lamp, "", 1.0f));
    CHECK_FALSE(writeField(lamp, "name.size", 1.0f)); // a string has no fields
    CHECK_FALSE(readField<i32>(lamp, "bulb.power").has_value());
    CHECK_FALSE(readField<f32>(lamp, "bulb.energy").has_value());
    CHECK(equalValues(typeOf<Lamp>(), &lamp, std::array{Lamp()}.data()));
}

TEST_CASE("core::Reflection: a value out of its range is refused")
{
    const ExpectedErrors errors;
    Lamp lamp;
    CHECK_FALSE(writeField(lamp, "bulb.power", -1.0f));
    CHECK_FALSE(writeField(lamp, "bulb.power", 100.01f));
    CHECK_FALSE(writeField(lamp, "bulb.power", std::numeric_limits<f32>::quiet_NaN()));
    CHECK_FALSE(
        writeField(lamp, "hours", std::numeric_limits<f64>::infinity())); // it only has a lowest value
    CHECK_FALSE(writeField(lamp, "floor", -4));
    CHECK_FALSE(writeField(lamp, "floor", 10));
    CHECK_FALSE(writeField(lamp, "socket", 15u));
    CHECK_FALSE(writeField(lamp, "color", math::Vec3(1.0f, -0.1f, 1.0f)));
    CHECK_FALSE(writeField(lamp, "size", std::array{0.0f, std::numeric_limits<f32>::infinity()}));
    CHECK_FALSE(writeField(lamp, "scratches", std::vector<f32>{0.0f, 0.2f}));
    CHECK_FALSE(writeField(lamp, "bulb", Bulb{-5.0f, Shape::Tall})); // the range of a field of the struct
    CHECK_FALSE(writeField(lamp, "bulb.shape", static_cast<Shape>(9)));
    CHECK(equalValues(typeOf<Lamp>(), &lamp, std::array{Lamp()}.data()));

    // The message says where it is, and what is accepted.
    lamp.spares.resize(3);
    lamp.spares[2].power = 101.0f;
    CHECK(findInvalid(typeOf<Lamp>(), &lamp) == "spares[2].power is 101: it must be from 0 to 100");
    lamp.spares.clear();
    lamp.color.y = -0.5f;
    CHECK(findInvalid(typeOf<Lamp>(), &lamp) == "color.y is -0.5: it must be at least 0");
    lamp.color.y = 0.0f;
    lamp.socket = 15;
    CHECK(findInvalid(typeOf<Lamp>(), &lamp) == "socket is 15: it must be one of 14, 27, 40");
    lamp.socket = 40;
    lamp.scratches = {0.0f, 0.5f};
    CHECK(findInvalid(typeOf<Lamp>(), &lamp) == "scratches[1] is 0.5: it must be at most 0.1");
    lamp.scratches.clear();
    CHECK(findInvalid(typeOf<Lamp>(), &lamp).empty());
}

TEST_CASE("core::Reflection: an enum from and to its names")
{
    CHECK(enumToText(Shape::Tall) == "tall");
    CHECK((enumFromText<Shape>("round") == Shape::Round));
    CHECK_FALSE(enumFromText<Shape>("Round").has_value());
    CHECK_FALSE(enumFromText<Shape>("").has_value());
    CHECK(enumToText(static_cast<Shape>(9)).empty());
    CHECK(enumToText(Level::Below) == "below");
    CHECK((enumFromText<Level>("above") == Level::Above));

    Level level = Level::Ground;
    CHECK(integerValue(typeOf<Level>(), &level) == 0);
    CHECK(setIntegerValue(typeOf<Level>(), &level, -300));
    CHECK((level == Level::Below));
    CHECK_FALSE(setIntegerValue(typeOf<Level>(), &level, 1));
    CHECK((level == Level::Below));
}

TEST_CASE("core::Reflection: an integer that does not fit is refused")
{
    u8 small = 1;
    CHECK(setIntegerValue(typeOf<u8>(), &small, 255));
    CHECK_FALSE(setIntegerValue(typeOf<u8>(), &small, 256));
    CHECK_FALSE(setIntegerValue(typeOf<u8>(), &small, -1));
    CHECK(small == 255);
    i32 whole = 0;
    CHECK(setIntegerValue(typeOf<i32>(), &whole, -2147483648LL));
    CHECK(integerValue(typeOf<i32>(), &whole) == -2147483648LL);
    CHECK_FALSE(setIntegerValue(typeOf<i32>(), &whole, 2147483648LL));
    u64 large = 0;
    CHECK(setIntegerValue(typeOf<u64>(), &large, std::numeric_limits<i64>::max()));
    CHECK(integerValue(typeOf<u64>(), &large) == std::numeric_limits<i64>::max());
    CHECK_FALSE(setIntegerValue(typeOf<u64>(), &large, -1));
}

TEST_CASE("core::Reflection: values are copied and compared field by field")
{
    const TypeInfo& type = typeOf<Lamp>();
    Lamp a;
    a.name = "a name long enough to be on the heap";
    a.branches.resize(2);
    a.branches[1].spares.resize(4);
    a.secret = 1;
    Lamp b;
    b.branches.resize(5);
    CHECK_FALSE(equalValues(type, &a, &b));
    copyValue(type, &b, &a);
    CHECK(equalValues(type, &a, &b));
    CHECK(b.name == a.name);
    REQUIRE(b.branches.size() == 2);
    CHECK(b.branches[1].spares.size() == 4);
    CHECK(b.secret == 7); // not described, not copied
    b.branches[1].spares[3].power = 1.0f;
    CHECK_FALSE(equalValues(type, &a, &b));
    copyValue(type, &a, &a);
    CHECK(a.branches.size() == 2);
}

TEST_CASE("core::TypeRegistry: a type is found by name and by id with the types in it")
{
    TypeRegistry registry;
    CHECK(registry.find("tests.Lamp") == nullptr);
    registry.add<Lamp>();
    registry.add<Bulb>(); // there already
    registry.add<f32>();  // nothing to find it by
    CHECK(registry.find("tests.Lamp") == &typeOf<Lamp>());
    CHECK(registry.find(typeId("tests.Bulb")) == &typeOf<Bulb>());
    CHECK(registry.find("tests.Shape") == &typeOf<Shape>());
    CHECK(registry.find("tests.lamp") == nullptr);
    CHECK(registry.types().size() == 4); // Lamp, Bulb, Shape and Level
}

struct Options
{
    bool on = true;
    u32 count = 5;
    f32 amount = 0.5f;
    std::string text = "hello";
    Shape shape = Shape::Round;
};

KAY_REFLECT(Options, "tests.Options", 1, KAY_FIELD(on, .description = "Whether", .flags = FieldFlags::Saved),
            KAY_FIELD(count, .description = "How many", .min = 1, .max = 10),
            KAY_FIELD(amount, .description = "How much", .min = 0.0, .max = 1.0),
            KAY_FIELD(text, .description = "What", .flags = FieldFlags::Development),
            KAY_FIELD(shape, .description = "Which", .variable = "o.other"))

TEST_CASE("core::addVariables: the variables are the fields")
{
    Options options;
    CVarRegistry registry;
    addVariables(registry, "o", options);
    CHECK(registry.variables().size() == 5);
    CHECK((registry.find("o.on")->flags() == CVarFlags::Saved));
    CHECK((registry.find("o.text")->flags() == CVarFlags::Development));
    CHECK(registry.find("o.count")->description() == "How many");
    CHECK(registry.find("o.shape") == nullptr);
    CHECK(registry.execute("o.on off").succeeded);
    CHECK(registry.execute("o.count 99").succeeded); // the nearest end of the range
    CHECK(registry.execute("o.amount 0.25").succeeded);
    CHECK(registry.execute("o.text bye").succeeded);
    CHECK(registry.execute("o.other tall").succeeded);
    CHECK_FALSE(registry.execute("o.other wide").succeeded);
    CHECK_FALSE(options.on);
    CHECK(options.count == 10);
    CHECK(options.amount == 0.25f);
    CHECK(options.text == "bye");
    CHECK((options.shape == Shape::Tall));
    options.shape = Shape::Flat;
    CHECK(registry.find("o.other")->textOf(registry.find("o.other")->value()) == "flat");
}

// The fields of `type` that are not structs, those of the structs inside it included.
[[nodiscard]] usize leafCount(const TypeInfo& type)
{
    usize count = 0;
    for (const FieldInfo& field : type.fields)
    {
        count += field.type().kind == TypeKind::Struct ? leafCount(field.type()) : 1;
    }
    return count;
}

TEST_CASE("render::RenderSettings: every described field is a variable and a valid default")
{
    render::RenderSettings settings;
    CVarRegistry registry;
    render::registerCVars(registry, settings); // no passes declared: only the fields
    CHECK(registry.variables().size() == leafCount(typeOf<render::RenderSettings>()));
    CHECK(registry.variables().size() == 56);
    CHECK(findInvalid(typeOf<render::RenderSettings>(), &settings).empty());
}

// The names of an enum in the files are those that its toString gives, as the console writes them.
template <typename Values>
void checkNames(const Values& values)
{
    CHECK(typeOf<typename Values::value_type>().enumValues.size() == values.size());
    for (const auto value : values)
    {
        CHECK(enumToText(value) == cvarValueName(toString(value)));
    }
}

TEST_CASE("render::RenderSettings: the enums are described with the names they have elsewhere")
{
    checkNames(render::kFrameRateLimits);
    checkNames(render::kGBufferViews);
    checkNames(render::kAmbientOcclusionQualities);
    checkNames(render::kShadowFilters);
    checkNames(render::kExposureModes);
    checkNames(render::kTonemappers);
    checkNames(render::kAntiAliasings);
}

TEST_CASE("core::Reflection: the defaults of the engine's types are valid")
{
    const auto check = []<typename T>(const T& value)
    {
        CHECK(findInvalid(typeOf<T>(), &value) == "");
    };
    check(math::Pose());
    check(assets::Light());
    check(scene::Camera());
    check(scene::Name());
    check(render::RenderLight());
    TypeRegistry registry;
    registry.add<render::RenderSettings>();
    registry.add<render::RenderLight>();
    registry.add<assets::Light>();
    registry.add<scene::Camera>();
    registry.add<math::Pose>();
    CHECK(registry.find("assets.LightType") != nullptr);
    CHECK(registry.find("render.ExposureSettings") != nullptr);
}

} // namespace
} // namespace kay::tests

namespace kay::tests
{

struct DoorRang
{
};
struct Traveller
{
    f32 height = 1.0f;
    i32 seen = 0;
};
KAY_DESCRIBED(DoorRang);
KAY_DESCRIBED(Traveller);
KAY_REFLECT_EMPTY(DoorRang, "tests.DoorRang", 3)
KAY_REFLECT(Traveller, "tests.Traveller", 1, KAY_FIELD(height, .step = 0.01),
            KAY_FIELD(seen, .flags = FieldFlags::Local))

} // namespace kay::tests

TEST_CASE("core::Reflection: a struct without fields, and what is for the other computers of a session")
{
    const kay::TypeInfo& empty = kay::typeOf<kay::tests::DoorRang>();
    CHECK((empty.kind == kay::TypeKind::Struct));
    CHECK(empty.name == "tests.DoorRang");
    CHECK(empty.version == 3);
    CHECK(empty.fields.empty());

    const kay::TypeInfo& type = kay::typeOf<kay::tests::Traveller>();
    CHECK(type.fields[0].meta.step == 0.01);
    CHECK_FALSE(kay::hasFlag(type.fields[0].meta.flags, kay::FieldFlags::Local));
    CHECK(type.fields[1].meta.step == 0.0);
    CHECK(kay::hasFlag(type.fields[1].meta.flags, kay::FieldFlags::Local));
}

// SPDX-License-Identifier: MIT
// Any described type to JSON and to a binary block, and back (kay/io/Serialize.h).
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/core/Guid.h"
#include "kay/core/Log.h"
#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/io/Json.h"
#include "kay/io/Serialize.h"
#include "kay/math/Reflection.h"
#include "kay/render/Reflection.h"

namespace kay::tests
{
namespace
{

using io::BinaryValue;
using io::Json;
using io::JsonReadOptions;
using io::Migrations;

enum class Kind : u8
{
    Chair,
    Table,
};

enum class Side : i32
{
    Left = -1,
    Right = 1,
};

// Without padding, described from the first field to the last: the same bytes in a block and in memory.
struct Corner
{
    math::Vec3 position{0.0f};
    f32 weight = 1.0f;
};

struct Item
{
    std::string name;
    Kind kind = Kind::Chair;
    bool heavy = false;
    i8 tiny = -8;
    u8 small = 200;
    i16 shorter = -30000;
    u16 port = 60000;
    i32 whole = -2'000'000'000;
    u32 count = 4'000'000'000u;
    i64 large = std::numeric_limits<i64>::min();
    u64 id = static_cast<u64>(std::numeric_limits<i64>::max());
    f32 weight = 0.1f;
    f64 price = 0.1;
    Side side = Side::Left;
    math::Vec2 size{1.0f, 2.0f};
    math::Vec3 position{0.3f, -0.0f, 1e-20f};
    math::Vec4 color{0.1f, 0.2f, 0.3f, 1.0f};
    std::array<f32, 3> tint = {1.0f, 1.0f, 1.0f};
    math::Quat rotation{0.5f, 0.5f, -0.5f, 0.5f};
    Guid model;
    math::Pose pose;
    std::vector<Corner> corners;
    std::vector<f32> samples;
    std::vector<std::string> tags;
    std::optional<Corner> label;
    std::optional<std::string> owner;
    std::vector<Item> parts; // items inside the item
};

struct Room
{
    std::string name;
    std::vector<Item> items;
    f32 height = 3.0f;
};

KAY_REFLECT_ENUM(Kind, "tests.Kind", KAY_ENUM_VALUE(Chair, "chair"), KAY_ENUM_VALUE(Table, "table"))
KAY_REFLECT_ENUM(Side, "tests.Side", KAY_ENUM_VALUE(Left, "left"), KAY_ENUM_VALUE(Right, "right"))
KAY_REFLECT(Corner, "tests.Corner", 1, KAY_FIELD(position), KAY_FIELD(weight, .min = 0.0))
KAY_REFLECT(Item, "tests.Item", 1, KAY_FIELD(name), KAY_FIELD(kind), KAY_FIELD(heavy), KAY_FIELD(tiny),
            KAY_FIELD(small), KAY_FIELD(shorter), KAY_FIELD(port), KAY_FIELD(whole), KAY_FIELD(count),
            KAY_FIELD(large), KAY_FIELD(id), KAY_FIELD(weight, .min = 0.0, .max = 500.0), KAY_FIELD(price),
            KAY_FIELD(side), KAY_FIELD(size), KAY_FIELD(position), KAY_FIELD(color, .min = 0.0, .max = 1.0),
            KAY_FIELD(tint), KAY_FIELD(rotation), KAY_FIELD(model),
            KAY_FIELD(pose, .flags = FieldFlags::OmitDefault), KAY_FIELD(corners), KAY_FIELD(samples),
            KAY_FIELD(tags), KAY_FIELD(label), KAY_FIELD(owner, .flags = FieldFlags::OmitDefault),
            KAY_FIELD(parts, .flags = FieldFlags::OmitDefault))
KAY_REFLECT(Room, "tests.Room", 1, KAY_FIELD(name), KAY_FIELD(items), KAY_FIELD(height, .min = 1.0))

[[nodiscard]] Room sampleRoom()
{
    Room room;
    room.name = "caffè \"☕\" [1, 2]";
    room.items.resize(3);
    Item& item = room.items[1];
    item.name = "a chair with a long name, longer than a small string";
    item.kind = Kind::Table;
    item.heavy = true;
    item.side = Side::Right;
    item.model = {0x0123'4567'89ab'cdefu, 42};
    item.pose.position = {1.0f, 2.0f, 3.0f};
    item.corners = {{{1.0f, 2.0f, 3.0f}, 0.5f}, {{-1.0f, 0.0f, 0.1f}, 0.25f}};
    item.samples = {0.1f, 1e30f, -7.0f};
    item.tags = {"wood", "", "old"};
    item.label = Corner{{0.5f, 0.0f, 1.0f}, 2.0f};
    item.owner = ""; // there, and empty
    item.parts.resize(2);
    item.parts[0].name = "leg";
    item.parts[0].parts.resize(1);
    item.parts[1].samples.resize(40, 0.3f);
    return room;
}

template <typename T>
[[nodiscard]] bool same(const T& a, const T& b)
{
    return equalValues(typeOf<T>(), &a, &b);
}

[[nodiscard]] Json parsed(std::string_view text)
{
    std::optional<Json> json = Json::parse(text, "the text of the test");
    REQUIRE(json.has_value());
    return std::move(*json);
}

// Collects the errors instead of showing them.
class ErrorCapture
{
public:
    ErrorCapture()
    {
        setStderrLogging(false);
        m_sink = addLogSink(
            [](const LogRecord& record, void* self)
            {
                if (record.level == LogLevel::Error)
                {
                    static_cast<ErrorCapture*>(self)->m_text += record.message;
                }
            },
            this);
    }
    ~ErrorCapture()
    {
        removeLogSink(m_sink);
        setStderrLogging(true);
    }
    ErrorCapture(const ErrorCapture&) = delete;
    ErrorCapture& operator=(const ErrorCapture&) = delete;

    [[nodiscard]] const std::string& text() const { return m_text; }

private:
    LogSinkId m_sink = 0;
    std::string m_text;
};

// What `text`, inside the object of a Room, says of why it cannot be read; "" when it can.
[[nodiscard]] std::string refusal(std::string_view text)
{
    const ErrorCapture errors;
    const std::optional<Room> room = io::fromJson<Room>(
        parsed(std::string(R"({"$type": "tests.Room", "$version": 1, )") + std::string(text) + "}"), "room");
    CHECK(room.has_value() == errors.text().empty());
    return errors.text();
}

TEST_CASE("io::toJson: an object with its type and its fields")
{
    Corner corner;
    corner.position = {0.1f, 2.0f, -0.5f};
    CHECK(
        (io::toJson(corner) ==
         parsed(R"({"$type": "tests.Corner", "$version": 1, "position": [0.1, 2.0, -0.5], "weight": 1.0})")));
    // A vector is on one line, and a text that looks like one is left alone.
    CHECK(io::toJson(corner).toText() == R"({
    "$type": "tests.Corner",
    "$version": 1,
    "position": [0.1, 2.0, -0.5],
    "weight": 1.0
}
)");
    Room room;
    room.name = "a \\\"[1,\n 2]";
    room.items.resize(1);
    const Json json = io::toJson(room);
    const Json& item = json.find("items")->elements()[0];
    CHECK(item.find("$type") == nullptr); // the field says it already
    CHECK(item.find("pose") == nullptr);  // as in a new object
    CHECK(item.find("parts") == nullptr);
    CHECK(item.find("owner") == nullptr);
    REQUIRE(item.find("label") != nullptr);
    CHECK(item.find("label")->isNull());
    CHECK(*item.find("kind")->string() == "chair");
    CHECK(item.find("model")->string()->empty());
    CHECK((parsed(*json.toText()) == json));
}

TEST_CASE("io::fromJson: every kind of field goes there and back through the text")
{
    const Room room = sampleRoom();
    const std::optional<std::string> text = io::toJson(room).toText();
    REQUIRE(text.has_value());
    const std::optional<Room> back = io::fromJson<Room>(parsed(*text), "room");
    REQUIRE(back.has_value());
    CHECK(same(room, *back));
    CHECK(io::toJson(*back).toText() == text);
}

TEST_CASE("io::fromJson: a field that is not there keeps its default and an unknown one is ignored")
{
    const ScopedLogLevel quiet(LogLevel::Error); // the unknown field is a warning
    const std::optional<Room> room = io::fromJson<Room>(
        parsed(R"({"$type": "tests.Room", "$version": 1, "smell": {"kind": 3}, "items": [{"heavy": true}]})"),
        "room");
    REQUIRE(room.has_value());
    CHECK(room->name.empty());
    CHECK(room->height == 3.0f);
    REQUIRE(room->items.size() == 1);
    CHECK(room->items[0].heavy);
    CHECK(room->items[0].port == 60000);

    // On an object that has already something: what the file does not say stays.
    Room old = sampleRoom();
    CHECK(io::fromJson(parsed(R"({"$type": "tests.Room", "$version": 1, "height": 5, "items": [{}]})"),
                       typeOf<Room>(), &old, "room"));
    CHECK(old.name == sampleRoom().name);
    CHECK(old.height == 5.0f); // an integer is a number
    REQUIRE(old.items.size() == 1);
    CHECK(same(old.items[0], Item())); // a list is replaced, with new elements
}

TEST_CASE("io::fromJson: a wrong value is refused and the message says where it is")
{
    CHECK(refusal(R"("height": 2)").empty());
    CHECK(refusal(R"("height": "2")") == "Cannot read room: height is a string, not a number");
    CHECK(refusal(R"("height": 0.5)") == "Cannot read room: height is 0.5: it must be at least 1");
    CHECK(refusal(R"("height": 1e300)") == "Cannot read room: height is inf: it must be at least 1");
    CHECK(refusal(R"("name": 3)") == "Cannot read room: name is an integer, not a string");
    CHECK(refusal(R"("items": {})") == "Cannot read room: items is an object, not an array");
    CHECK(refusal(R"("items": [1])") == "Cannot read room: items[0] is an integer, not an object");
    CHECK(refusal(R"("items": [{}, {"heavy": 1}])") ==
          "Cannot read room: items[1].heavy is an integer, not a bool");
    CHECK(refusal(R"("items": [{"small": 256}])") ==
          "Cannot read room: items[0].small is 256: it does not fit");
    CHECK(refusal(R"("items": [{"port": -1}])") == "Cannot read room: items[0].port is -1: it does not fit");
    CHECK(refusal(R"("items": [{"port": 1.5}])") ==
          "Cannot read room: items[0].port is a real, not an integer");
    CHECK(refusal(R"("items": [{"kind": "bed"}])") ==
          "Cannot read room: items[0].kind is \"bed\": it must be one of chair, table");
    CHECK(refusal(R"("items": [{"kind": 1}])") ==
          "Cannot read room: items[0].kind is an integer, not a string");
    CHECK(refusal(R"("items": [{"size": [1, 2, 3]}])") ==
          "Cannot read room: items[0].size is not an array of 2 numbers");
    CHECK(refusal(R"("items": [{"size": [1, "2"]}])") ==
          "Cannot read room: items[0].size is not an array of 2 numbers");
    CHECK(refusal(R"("items": [{"color": [0, 0, 2, 1]}])") ==
          "Cannot read room: items[0].color.z is 2: it must be from 0 to 1");
    CHECK(refusal(R"("items": [{"model": "12"}])") ==
          "Cannot read room: items[0].model is \"12\": it is not a GUID");
    CHECK(refusal(R"("items": [{"tags": ["a", null]}])") ==
          "Cannot read room: items[0].tags[1] is null, not a string");
    CHECK(refusal(R"("items": [{"parts": [{"parts": [{"weight": -1}]}]}])") ==
          "Cannot read room: items[0].parts[0].parts[0].weight is -1: it must be from 0 to 500");
    CHECK(refusal(R"("items": [{"label": null, "owner": "Ada"}])").empty());
    CHECK(refusal(R"("items": [{"label": []}])") ==
          "Cannot read room: items[0].label is an array, not an object");
    CHECK(refusal(R"("items": [{"label": {"weight": -1}}])") ==
          "Cannot read room: items[0].label.weight is -1: it must be at least 0");
}

TEST_CASE("io::fromJson: something else is refused")
{
    const ExpectedErrors errors;
    for (const std::string_view text :
         {"[]", "3", "null", "{}", R"({"$type": "tests.Room"})", R"({"$version": 1})",
          R"({"$type": "tests.Item", "$version": 1})", R"({"$type": 1, "$version": 1})",
          R"({"$type": "tests.Room", "$version": 0})", R"({"$type": "tests.Room", "$version": "1"})",
          R"({"$type": "tests.Room", "$version": 1.0})", R"({"$type": "tests.Room", "$version": 2})"})
    {
        CAPTURE(text);
        CHECK_FALSE(io::fromJson<Room>(parsed(text), "room").has_value());
    }
}

// A type that has changed twice. In the first version the light was in lumens and the names were two; in the
// second there was no list of the colors.
struct Lantern
{
    f32 candelas = 1.0f;
    std::string name;
    std::vector<math::Vec3> colors;
};
KAY_REFLECT(Lantern, "tests.Lantern", 3, KAY_FIELD(candelas, .min = 0.0), KAY_FIELD(name), KAY_FIELD(colors))

struct Street
{
    std::vector<Lantern> lanterns;
};
KAY_REFLECT(Street, "tests.Street", 1, KAY_FIELD(lanterns))

[[nodiscard]] Migrations lanternMigrations()
{
    Migrations migrations;
    migrations.add(typeOf<Lantern>(), 1,
                   [](Json& lantern)
                   {
                       const Json* const lumens = lantern.find("lumens");
                       if (lumens == nullptr || !lumens->toReal())
                       {
                           return false;
                       }
                       lantern.set("candelas", static_cast<f32>(*lumens->toReal() / 12.5));
                       lantern.remove("lumens");
                       return true;
                   });
    migrations.add(typeOf<Lantern>(), 2,
                   [](Json& lantern)
                   {
                       Json colors = Json::array();
                       if (const Json* const color = lantern.find("color"))
                       {
                           colors.append(*color);
                       }
                       lantern.remove("color");
                       lantern.set("colors", std::move(colors));
                       return true;
                   });
    return migrations;
}

TEST_CASE("io::Migrations: an older file is brought up to date a step at a time")
{
    const Migrations migrations = lanternMigrations();
    const JsonReadOptions options{.migrations = &migrations};
    const std::optional<Lantern> first = io::fromJson<Lantern>(
        parsed(
            R"({"$type": "tests.Lantern", "$version": 1, "lumens": 100, "name": "old", "color": [1, 0, 0]})"),
        "lantern", options);
    REQUIRE(first.has_value());
    CHECK(first->candelas == 8.0f);
    CHECK(first->name == "old");
    REQUIRE(first->colors.size() == 1);
    CHECK((first->colors[0] == math::Vec3(1.0f, 0.0f, 0.0f)));

    const std::optional<Lantern> second = io::fromJson<Lantern>(
        parsed(R"({"$type": "tests.Lantern", "$version": 2, "candelas": 3})"), "lantern", options);
    REQUIRE(second.has_value());
    CHECK(second->candelas == 3.0f);
    CHECK(second->colors.empty());

    // Inside another type: without a version it is the first, and each is of its own.
    const std::optional<Street> street =
        io::fromJson<Street>(parsed(R"({"$type": "tests.Street", "$version": 1, "lanterns": [
                {"lumens": 25}, {"$version": 3, "candelas": 4}, {"$version": 2, "candelas": 5}]})"),
                             "street", options);
    REQUIRE(street.has_value());
    REQUIRE(street->lanterns.size() == 3);
    CHECK(street->lanterns[0].candelas == 2.0f);
    CHECK(street->lanterns[1].candelas == 4.0f);
    CHECK(street->lanterns[2].candelas == 5.0f);
    const Json written = io::toJson(*street);
    CHECK(written.find("lanterns")->elements()[0].find("$version")->toInteger() == 3);
}

TEST_CASE("io::Migrations: a file that cannot be brought up to date is refused")
{
    const ExpectedErrors errors;
    const Migrations migrations = lanternMigrations();
    const JsonReadOptions options{.migrations = &migrations};
    const Json old = parsed(R"({"$type": "tests.Lantern", "$version": 1, "lumens": 100})");
    CHECK(io::fromJson<Lantern>(old, "lantern", options).has_value());
    CHECK_FALSE(io::fromJson<Lantern>(old, "lantern").has_value()); // without migrations
    CHECK_FALSE(io::fromJson<Lantern>(parsed(R"({"$type": "tests.Lantern", "$version": 1, "lumens": "x"})"),
                                      "lantern", options)
                    .has_value());
    CHECK_FALSE(io::fromJson<Lantern>(parsed(R"({"$type": "tests.Lantern", "$version": 4, "candelas": 1})"),
                                      "lantern", options)
                    .has_value());
    CHECK_FALSE(io::fromJson<Street>(
                    parsed(R"({"$type": "tests.Street", "$version": 1, "lanterns": [{"$version": 4}]})"),
                    "street", options)
                    .has_value());
}

TEST_CASE("io::toBinary: every kind of field goes there and back")
{
    const Room room = sampleRoom();
    const std::vector<std::byte> block = io::toBinary(room);
    const std::optional<Room> back = io::fromBinary<Room>(block, "room");
    REQUIRE(back.has_value());
    CHECK(same(room, *back));
    CHECK((io::toBinary(*back) == block)); // the same bytes, padding included

    const std::optional<Room> empty = io::fromBinary<Room>(io::toBinary(Room()), "room");
    REQUIRE(empty.has_value());
    CHECK(same(*empty, Room()));
}

TEST_CASE("io::BinaryValue: the values are read where they are")
{
    const Room room = sampleRoom();
    const std::vector<std::byte> block = io::toBinary(room);
    const auto inside = [&block](const void* address)
    {
        const std::byte* const byte = static_cast<const std::byte*>(address);
        return byte >= block.data() && byte < block.data() + block.size();
    };
    const std::optional<BinaryValue> value = BinaryValue::open(block, typeOf<Room>(), "room");
    REQUIRE(value.has_value());
    CHECK(value->field("name").text() == room.name);
    CHECK(inside(value->field("name").text().data()));
    CHECK(value->field("height").get<f32>() == 3.0f);

    const BinaryValue items = value->field("items");
    REQUIRE(items.size() == 3);
    CHECK((items.element(1).field("kind").get<Kind>() == Kind::Table));
    CHECK((items.element(1).field("model").get<Guid>() == room.items[1].model));
    CHECK(items.element(1).field("tags").element(2).text() == "old");
    CHECK(items.element(1).field("tags").element(1).text().empty());
    REQUIRE(items.element(1).field("label").size() == 1);
    CHECK(items.element(1).field("label").element(0).field("weight").get<f32>() == 2.0f);
    CHECK(items.element(0).field("label").size() == 0);

    const std::optional<std::span<const Corner>> corners =
        items.element(1).field("corners").elements<Corner>();
    REQUIRE(corners.has_value());
    REQUIRE(corners->size() == 2);
    CHECK(inside(corners->data()));
    CHECK((*corners)[1].weight == 0.25f);
    const std::optional<std::span<const f32>> samples = items.element(1).field("samples").elements<f32>();
    REQUIRE(samples.has_value());
    CHECK(inside(samples->data()));
    CHECK(std::ranges::equal(*samples, room.items[1].samples));
    // An empty one is there too.
    const std::optional<std::span<const f32>> none = items.element(0).field("samples").elements<f32>();
    REQUIRE(none.has_value());
    CHECK(none->empty());
}

// The bytes of a block in memory that starts at a multiple of kBinaryAlignment and ends with it, so that the
// address sanitizer sees whoever reads beyond.
[[nodiscard]] std::vector<std::byte> copyOf(std::span<const std::byte> bytes)
{
    return {bytes.begin(), bytes.end()};
}

TEST_CASE("io::BinaryValue: a block that is cut short is refused")
{
    const ExpectedErrors errors;
    const std::vector<std::byte> block = io::toBinary(sampleRoom());
    const std::span<const std::byte> bytes = block;
    for (usize size = 0; size < block.size(); size += size < 200 ? 1 : 7)
    {
        std::vector<std::byte> shorter = copyOf(bytes.first(size));
        CHECK_FALSE(BinaryValue::open(shorter, typeOf<Room>(), "room").has_value());
        if (size >= 32)
        {
            // Even if it says that this is its size.
            const u64 claimed = size;
            std::memcpy(shorter.data() + 24, &claimed, sizeof(claimed));
            CHECK_FALSE(BinaryValue::open(shorter, typeOf<Room>(), "room").has_value());
        }
    }
    std::vector<std::byte> longer = copyOf(bytes);
    longer.resize(longer.size() + 16);
    CHECK_FALSE(BinaryValue::open(longer, typeOf<Room>(), "room").has_value());
}

TEST_CASE("io::BinaryValue: a damaged block is refused or read without going outside of it")
{
    const ExpectedErrors errors;
    const std::vector<std::byte> block = io::toBinary(sampleRoom());
    std::minstd_rand random(1); // NOLINT(cert-msc51-cpp): the same damage every time
    u32 opened = 0;
    for (u32 round = 0; round < 4000; ++round)
    {
        std::vector<std::byte> damaged = copyOf(block);
        for (u32 i = 0; i < 1 + round % 4; ++i)
        {
            damaged[random() % damaged.size()] = static_cast<std::byte>(random());
        }
        if (const std::optional<Room> room = io::fromBinary<Room>(damaged, "room"))
        {
            ++opened; // a digit of a number, a letter of a name, the padding: nothing that can be told
            CHECK(findInvalid(typeOf<Room>(), &*room).empty());
        }
    }
    CHECK(opened > 0);
    CHECK(opened < 4000);
}

TEST_CASE("io::BinaryValue: a block of another type or description is refused")
{
    const ExpectedErrors errors;
    const std::vector<std::byte> block = io::toBinary(sampleRoom());
    CHECK_FALSE(io::fromBinary<Item>(block, "room").has_value());
    CHECK_FALSE(io::fromBinary<Lantern>(block, "room").has_value());
}

// The same type as Corner, but for the order of the fields, their names, a range, or the version.
struct Turned
{
    f32 weight = 1.0f;
    math::Vec3 position{0.0f};
};
struct Renamed
{
    math::Vec3 place{0.0f};
    f32 weight = 1.0f;
};
struct Newer : Corner
{
};
struct Ranged
{
    math::Vec3 position{0.0f};
    f32 weight = 1.0f;
};
KAY_REFLECT(Turned, "tests.Corner", 1, KAY_FIELD(weight), KAY_FIELD(position))
KAY_REFLECT(Renamed, "tests.Corner", 1, KAY_FIELD(place), KAY_FIELD(weight))
KAY_REFLECT(Newer, "tests.Corner", 2, KAY_FIELD(position), KAY_FIELD(weight))
KAY_REFLECT(Ranged, "tests.Corner", 1, KAY_FIELD(position, .unit = "m"), KAY_FIELD(weight, .max = 9.0))

TEST_CASE("io::descriptionHash: changes with what changes the bytes")
{
    const u64 hash = io::descriptionHash(typeOf<Corner>());
    CHECK(hash == io::descriptionHash(typeOf<Corner>()));
    CHECK(hash != io::descriptionHash(typeOf<Turned>()));
    CHECK(hash != io::descriptionHash(typeOf<Renamed>()));
    CHECK(hash != io::descriptionHash(typeOf<Newer>()));
    CHECK(hash == io::descriptionHash(typeOf<Ranged>())); // only what one says of the fields
    CHECK(io::descriptionHash(typeOf<Room>()) != io::descriptionHash(typeOf<Item>()));
}

TEST_CASE("io::Serialize: the settings of the renderer go through both")
{
    render::RenderSettings settings;
    settings.exposure.mode = render::ExposureMode::Manual;
    settings.exposure.ev100 = 4.3f;
    settings.msaa.samples = 8;
    const std::optional<std::string> text = io::toJson(settings).toText();
    REQUIRE(text.has_value());
    const auto fromText = io::fromJson<render::RenderSettings>(parsed(*text), "settings");
    REQUIRE(fromText.has_value());
    CHECK(same(settings, *fromText));
    const auto fromBlock = io::fromBinary<render::RenderSettings>(io::toBinary(settings), "settings");
    REQUIRE(fromBlock.has_value());
    CHECK(same(settings, *fromBlock));
}

} // namespace
} // namespace kay::tests

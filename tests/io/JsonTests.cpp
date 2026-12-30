// SPDX-License-Identifier: MIT
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/core/Log.h"
#include "kay/io/Json.h"

using kay::f32;
using kay::f64;
using kay::i64;
using kay::io::Json;
using kay::io::JsonMember;
using kay::io::JsonType;
using kay::tests::ExpectedErrors;

namespace
{

[[nodiscard]] std::string text(const Json& json)
{
    const std::optional<std::string> written = json.toText();
    REQUIRE(written.has_value());
    return *written;
}

[[nodiscard]] Json parsed(std::string_view json)
{
    const std::optional<Json> read = Json::parse(json, "test.json");
    REQUIRE(read.has_value());
    return *read;
}

} // namespace

TEST_CASE("io::Json: a text for people, with the members in their order")
{
    Json rooms = Json::array();
    rooms.append("hangar");
    rooms.append(Json::object());
    Json json = Json::object();
    json.set("version", 1);
    json.set("name", std::string("caffè \"☕\"\n"));
    json.set("rooms", rooms);
    json.set("alpha", true);
    json.set("nothing", Json());
    CHECK(text(json) == "{\n"
                        "    \"version\": 1,\n"
                        "    \"name\": \"caffè \\\"☕\\\"\\n\",\n"
                        "    \"rooms\": [\n"
                        "        \"hangar\",\n"
                        "        {}\n"
                        "    ],\n"
                        "    \"alpha\": true,\n"
                        "    \"nothing\": null\n"
                        "}\n");
    // set changes a member in its place, remove takes it out.
    json.set("version", 2);
    CHECK(json.members().front().name == "version");
    CHECK(json.members().front().value.toInteger() == 2);
    CHECK(json.remove("rooms"));
    CHECK_FALSE(json.remove("rooms"));
    CHECK(json.members().size() == 4u);
}

TEST_CASE("io::Json: what is written is read back the same")
{
    Json json = Json::object();
    json.set("smallest", std::numeric_limits<i64>::min());
    json.set("largest", std::numeric_limits<i64>::max());
    json.set("real", 0.1);
    json.set("tiny", std::numeric_limits<f64>::denorm_min());
    json.set("huge", std::numeric_limits<f64>::max());
    json.set("whole", 3.0);
    json.set("empty", "");
    json.set("control", std::string("\0\t\x1f", 3));
    json.set("no", false);
    Json nested = Json::array();
    nested.append(Json::array());
    nested.append(Json::object({JsonMember{"", Json("empty name")}}));
    json.set("nested", nested);
    CHECK(parsed(text(json)) == json);
    // A real without a fraction stays a real.
    CHECK((parsed(text(json)).find("whole")->type() == JsonType::Real));
}

TEST_CASE("io::Json: an f32 is written with its own digits and reads back as the same f32")
{
    CHECK(text(Json(0.7f)) == "0.7\n");
    for (const f32 value : {0.1f, 1.0f / 3.0f, 16777216.0f, 1e-38f, std::numeric_limits<f32>::max(),
                            std::numeric_limits<f32>::denorm_min(), -0.25f, 0.0f})
    {
        CAPTURE(value);
        const std::optional<f64> read = parsed(text(Json(value))).toReal();
        REQUIRE(read.has_value());
        CHECK(static_cast<f32>(*read) == value);
    }
}

TEST_CASE("io::Json: a value is read only as what it is")
{
    const Json json = parsed(R"({"integer": -3, "real": 2.5, "bool": true, "text": "x", "list": [1, 2],
                                 "beyond": 18446744073709551615})");
    CHECK(json.find("integer")->toInteger() == -3);
    CHECK(json.find("integer")->toReal() == -3.0); // an integer is good for a real
    CHECK_FALSE(json.find("integer")->toBool().has_value());
    CHECK(json.find("real")->toReal() == 2.5);
    CHECK_FALSE(json.find("real")->toInteger().has_value());
    CHECK(json.find("bool")->toBool() == true);
    CHECK_FALSE(json.find("bool")->toInteger().has_value());
    REQUIRE(json.find("text")->string() != nullptr);
    CHECK(*json.find("text")->string() == "x");
    CHECK(json.find("text")->elements().empty());
    CHECK(json.find("list")->elements().size() == 2u);
    CHECK(json.find("list")->string() == nullptr);
    CHECK(json.find("list")->find("x") == nullptr);
    // Too large for an i64: the nearest real.
    CHECK((json.find("beyond")->type() == JsonType::Real));
    CHECK(json.find("beyond")->toReal() == 18446744073709551616.0);
    CHECK(json.find("missing") == nullptr);
    CHECK(json.isObject());
    CHECK(Json().isNull());
}

TEST_CASE("io::Json::parse: an error names the file, the line and the column")
{
    // The only error of parsing `json`, as the log has it.
    const auto errorOf = [](std::string_view json)
    {
        std::vector<std::string> errors;
        kay::setStderrLogging(false);
        const kay::LogSinkId sink = kay::addLogSink(
            [](const kay::LogRecord& record, void* userData)
            { static_cast<std::vector<std::string>*>(userData)->emplace_back(record.message); }, &errors);
        const bool failed = !Json::parse(json, "user:/file.json").has_value();
        kay::removeLogSink(sink);
        kay::setStderrLogging(true); // the default
        CHECK(failed);
        REQUIRE(errors.size() == 1u);
        return errors.front();
    };
    CHECK(errorOf("{\n    \"a\": 1,\n    \"b\": x\n}").starts_with("user:/file.json:3:10: "));
    CHECK(errorOf("").starts_with("user:/file.json:1:1: "));
    CHECK(errorOf("{\"a\": 1").starts_with("user:/file.json:1:"));

    const ExpectedErrors quiet;
    for (const std::string_view wrong :
         {"[1,]", "{\"a\": 1} 2", "// comment\n1", "NaN", "'a'", "\"\xff\"", "{a: 1}", "[1", "01"})
    {
        CAPTURE(wrong);
        CHECK_FALSE(Json::parse(wrong, "test.json").has_value());
    }
}

TEST_CASE("io::Json::parse: nesting has a limit, so a damaged file cannot use up the stack")
{
    const auto nested = [](kay::u32 depth)
    {
        return std::string(depth, '[') + std::string(depth, ']');
    };
    CHECK(Json::parse(nested(Json::kMaxDepth), "test.json").has_value());
    const ExpectedErrors quiet;
    CHECK_FALSE(Json::parse(nested(Json::kMaxDepth + 1), "test.json").has_value());
    CHECK_FALSE(Json::parse(nested(1'000'000), "test.json").has_value());
}

TEST_CASE("io::Json::toText: what JSON has no way to write is a failure")
{
    const ExpectedErrors quiet;
    CHECK_FALSE(Json(std::numeric_limits<f64>::infinity()).toText().has_value());
    CHECK_FALSE(Json(std::numeric_limits<f32>::quiet_NaN()).toText().has_value());
    CHECK_FALSE(Json("\xff").toText().has_value());
}

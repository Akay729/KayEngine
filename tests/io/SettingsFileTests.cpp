// SPDX-License-Identifier: MIT
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/CVar.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"
#include "kay/io/SettingsFile.h"

using kay::CVarFlags;
using kay::CVarRegistry;
using kay::f32;
using kay::u32;
using kay::u64;
using kay::io::FileSystem;
using kay::io::Json;
using kay::io::MountAccess;
using kay::io::SavedVariable;
using kay::io::SettingsFile;
using kay::io::SettingsFileDesc;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

namespace
{

constexpr std::string_view kPath = "user:/settings.json";
constexpr std::string_view kBadPath = "user:/settings.json.bad";

enum class Curve : kay::u8
{
    Neutral,
    Aces,
};

[[nodiscard]] std::string_view toString(Curve curve)
{
    return curve == Curve::Neutral ? "PBR Neutral" : "ACES";
}

// A run of a program: its settings, at their defaults, and their variables.
struct Program
{
    explicit Program(const FileSystem& files, SettingsFileDesc desc = {std::string(kPath), 1, {}})
        : file((addVariables(), files), variables, std::move(desc))
    {
    }

    void addVariables()
    {
        variables.addBool({"r.vsync", "", CVarFlags::Saved}, vsync);
        variables.addInt({"r.samples", "", CVarFlags::Saved}, samples, 1, 8);
        variables.addReal({"r.scale", "", CVarFlags::Saved}, scale, 0.25f, 1.0f);
        variables.addEnum({"r.curve", "", CVarFlags::Saved}, curve, std::array{Curve::Neutral, Curve::Aces});
        variables.addEnum(
            {"r.msaa", "", CVarFlags::Saved}, {"2", "4", "8"}, [this] { return msaa; },
            [this](kay::usize index) { msaa = index; });
        variables.addString({"player.name", "", CVarFlags::Saved}, name);
        variables.addBool({"r.culling", "", CVarFlags::Development}, culling);
    }

    bool vsync = true;
    u32 samples = 4;
    f32 scale = 1.0f;
    Curve curve = Curve::Neutral;
    kay::usize msaa = 1; // 4 samples
    std::string name = "nobody";
    bool culling = true;
    CVarRegistry variables;
    SettingsFile file;
};

struct UserFolder
{
    UserFolder() { REQUIRE(files.mount("user", scratch.path(), MountAccess::ReadWrite)); }

    void write(std::string_view text) const { REQUIRE(files.writeTextAtomic(kPath, text)); }
    [[nodiscard]] std::string read(std::string_view path = kPath) const
    {
        const std::optional<std::string> text = files.readText(path);
        REQUIRE(text.has_value());
        return *text;
    }
    [[nodiscard]] bool exists(std::string_view path) const { return files.info(path).has_value(); }

    ScratchDirectory scratch;
    FileSystem files;
};

// The value of a variable in a file, "?" when it is not there.
[[nodiscard]] std::string savedValue(const Json& file, std::string_view name)
{
    for (const Json& variable : file.find("variables")->elements())
    {
        if (*variable.find("name")->string() == name)
        {
            return *variable.find("value")->string();
        }
    }
    return "?";
}

} // namespace

TEST_CASE("io::SettingsFile: what the user changes is there in the next run")
{
    const UserFolder user;
    {
        Program program(user.files);
        program.file.load(); // no file yet
        program.vsync = false;
        program.samples = 8;
        program.scale = 0.7f;
        program.curve = Curve::Aces;
        program.name = "caffè \"☕\"";
        program.culling = false; // not a saved one
        CHECK(program.file.save());
    }
    const std::optional<Json> file = Json::parse(user.read(), kPath);
    REQUIRE(file.has_value());
    CHECK(*file->find("$type")->string() == "io.SavedSettings");
    CHECK(file->find("program")->toInteger() == 1);
    CHECK(file->find("variables")->elements().size() == 5u);
    CHECK(savedValue(*file, "r.scale") == "0.7");
    CHECK(savedValue(*file, "r.vsync") == "off");
    CHECK(savedValue(*file, "player.name") == "caffè \"☕\"");

    Program program(user.files);
    program.file.load();
    CHECK_FALSE(program.vsync);
    CHECK(program.samples == 8u);
    CHECK(program.scale == 0.7f);
    CHECK((program.curve == Curve::Aces));
    CHECK(program.name == "caffè \"☕\"");
    CHECK(program.culling);

    // Nothing has changed: the file is not written again.
    const auto before = user.files.info(kPath)->modified;
    CHECK(program.file.save());
    CHECK(user.files.info(kPath)->modified == before);

    // Back to its default, a variable leaves the file.
    program.vsync = true;
    CHECK(program.file.save());
    CHECK(user.read().find("r.vsync") == std::string::npos);
    CHECK(user.read().find("r.samples") != std::string::npos);
}

TEST_CASE("io::SettingsFile: without a change there is no file")
{
    const UserFolder user;
    Program program(user.files);
    program.file.load();
    CHECK(program.file.save());
    CHECK_FALSE(user.exists(kPath));
}

TEST_CASE(
    "io::SettingsFile: what the command line sets is not remembered, and does not hide the choice before")
{
    const UserFolder user;
    user.write(R"({"version": 1, "variables": {"r.samples": 2}})");
    Program program(user.files);
    program.file.load();
    program.samples = 8; // the command line
    program.vsync = false;
    program.file.ignoreChanges();
    program.curve = Curve::Aces; // the user
    CHECK(program.file.save());

    Program next(user.files);
    next.file.load();
    CHECK(next.samples == 2u);
    CHECK(next.vsync);
    CHECK((next.curve == Curve::Aces));
}

TEST_CASE("io::SettingsFile::update: writes once, some time after the last change")
{
    const UserFolder user;
    Program program(user.files);
    program.file.load();
    program.file.ignoreChanges();
    constexpr u64 kStep = SettingsFile::kCheckIntervalNs;
    u64 now = 1'000 * kStep;
    // A slider dragged for two seconds.
    for (int i = 0; i < 8; ++i)
    {
        program.scale -= 0.05f;
        program.file.update(now);
        now += kStep;
        CHECK_FALSE(user.exists(kPath));
    }
    for (u64 waited = kStep; waited < SettingsFile::kSaveDelayNs; waited += kStep)
    {
        program.file.update(now);
        now += kStep;
        CHECK_FALSE(user.exists(kPath));
    }
    program.file.update(now);
    REQUIRE(user.exists(kPath));
    CHECK(user.read().find("r.scale") != std::string::npos);

    // Between two looks nothing happens, however many frames there are.
    const auto written = user.files.info(kPath)->modified;
    for (int i = 0; i < 100; ++i)
    {
        now += kStep;
        program.file.update(now);
    }
    CHECK(user.files.info(kPath)->modified == written);
}

TEST_CASE("io::SettingsFile: unknown variables and wrong values are ignored, the others are read")
{
    const UserFolder user;
    user.write(R"({"version": 1, "variables": {"r.gone": 3, "r.culling": false, "r.vsync": 1, "r.curve": "x",
                   "player.name": null, "r.samples": 100, "r.scale": 0.5, "r.msaa": 8}})");
    Program program(user.files);
    {
        const ExpectedErrors quiet;
        program.file.load();
    }
    CHECK(program.vsync);
    CHECK((program.curve == Curve::Neutral));
    CHECK(program.name == "nobody");
    CHECK(program.culling);       // not a saved one: a file cannot change it
    CHECK(program.samples == 8u); // the nearest end of its range
    CHECK(program.scale == 0.5f);
    CHECK(program.msaa == 2u); // an enum whose names are numbers takes a number too
    CHECK_FALSE(user.exists(kBadPath));

    program.name = "somebody";
    CHECK(program.file.save());
    CHECK(user.read().find("r.gone") == std::string::npos);
    CHECK(savedValue(*Json::parse(user.read(), kPath), "r.samples") == "8");
}

TEST_CASE("io::SettingsFile: a damaged file gives the defaults and is kept beside the new one")
{
    for (const std::string_view damaged :
         {"{\"version\": 1, \"variables\": {\"r.vsync\": fal", "", "[]", "{\"variables\": {}}",
          "{\"version\": \"1\", \"variables\": {}}", "{\"version\": 0, \"variables\": {}}",
          "{\"version\": 1, \"variables\": [1]}", "{\"version\": 1}",
          "{\"$type\": \"io.SavedSettings\", \"program\": 1, \"variables\": []}",
          "{\"$type\": \"io.SavedSettings\", \"$version\": 2, \"program\": 1, \"variables\": [{\"name\": "
          "1}]}",
          "{\"$type\": \"io.SavedSettings\", \"$version\": 3, \"program\": 1, \"variables\": []}"})
    {
        CAPTURE(damaged);
        const UserFolder user;
        user.write(damaged);
        Program program(user.files);
        {
            const ExpectedErrors quiet;
            program.file.load();
        }
        CHECK(program.vsync);
        CHECK(user.read(kBadPath) == damaged);
        // The new file is good even if nobody changes a variable: the next run has nothing to say.
        CHECK(program.file.save());
        const std::optional<Json> file = Json::parse(user.read(), kPath);
        REQUIRE(file.has_value());
        CHECK(file->find("variables")->isArray());
        CHECK(file->find("variables")->elements().empty());
    }
}

TEST_CASE("io::SettingsFile: from a version of the file to another")
{
    const UserFolder user;
    user.write(R"({"version": 1, "variables": {"r.waitForDisplay": false, "r.samples": 2}})");
    u32 from = 0;
    const SettingsFileDesc second{std::string(kPath), 2,
                                  [&from](std::vector<SavedVariable>& variables, u32 version)
                                  {
                                      from = version;
                                      for (SavedVariable& variable : variables)
                                      {
                                          if (variable.name == "r.waitForDisplay")
                                          {
                                              variable.name = "r.vsync";
                                          }
                                      }
                                  }};
    {
        Program program(user.files, second);
        program.file.load();
        CHECK(from == 1u);
        CHECK_FALSE(program.vsync);
        CHECK(program.samples == 2u);
        // The file changes version even if nobody changes a variable.
        CHECK(program.file.save());
    }
    from = 0;
    {
        Program program(user.files, second);
        program.file.load();
        CHECK(from == 0u); // it is of this version already
        CHECK_FALSE(program.vsync);
    }

    // The program of before does not know this version: it starts from the defaults, and changes nothing.
    const std::string newer = user.read();
    Program program(user.files);
    {
        const ExpectedErrors quiet;
        program.file.load();
    }
    CHECK(program.vsync);
    CHECK(program.file.save());
    CHECK(user.read() == newer);
    CHECK(user.read(kBadPath) == newer);
}

// The file that v0.2.0 wrote.
TEST_CASE("io::SettingsFile: a file of before v0.3 is read and written in the form of today")
{
    const UserFolder user;
    user.write(R"({
    "version": 1,
    "variables": {
        "r.vsync": false,
        "r.scale": 0.7,
        "r.samples": 2,
        "r.curve": "aces",
        "r.msaa": "8",
        "player.name": "caffè \"☕\""
    }
})");
    Program program(user.files);
    program.file.load();
    CHECK_FALSE(program.vsync);
    CHECK(program.scale == 0.7f);
    CHECK(program.samples == 2u);
    CHECK((program.curve == Curve::Aces));
    CHECK(program.msaa == 2u);
    CHECK(program.name == "caffè \"☕\"");
    program.samples = 3;
    CHECK(program.file.save());
    const std::optional<Json> file = Json::parse(user.read(), kPath);
    REQUIRE(file.has_value());
    CHECK(file->find("$version")->toInteger() == 2);
    CHECK(file->find("variables")->elements().size() == 6u);
    CHECK(savedValue(*file, "r.scale") == "0.7");

    Program next(user.files);
    next.file.load();
    CHECK_FALSE(next.vsync);
    CHECK(next.scale == 0.7f);
    CHECK(next.samples == 3u);
    CHECK(next.name == "caffè \"☕\"");
    // Whatever the number, it comes back as it was.
    next.scale = std::nextafter(1.0f / 3.0f, 1.0f);
    CHECK(next.file.save());
    Program last(user.files);
    last.file.load();
    CHECK(last.scale == next.scale);
}

TEST_CASE("io::SettingsFile: a disk that cannot be written is tried again at the end")
{
    const UserFolder user;
    Program program(user.files);
    program.file.load();
    program.vsync = false;
    REQUIRE(user.files.writeTextAtomic("user:/settings.json.tmp/inside", "x")); // in the way
    {
        const ExpectedErrors quiet;
        CHECK_FALSE(program.file.save());
    }
    std::error_code error;
    std::filesystem::remove_all(user.scratch.path() / "settings.json.tmp", error);
    CHECK(program.file.save());
    CHECK(user.read().find("r.vsync") != std::string::npos);
}

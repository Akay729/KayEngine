// SPDX-License-Identifier: MIT
// The files of the bindings: the one of the game, with its mistakes, and the one of the player; and the
// commands of the console that change them.
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/CVar.h"
#include "kay/game/ActionMap.h"
#include "kay/game/BindingsFile.h"
#include "kay/game/Character.h"
#include "kay/game/FlyCamera.h"
#include "kay/game/GameCVars.h"
#include "kay/io/FileSystem.h"

using kay::game::ActionContextDesc;
using kay::game::ActionId;
using kay::game::ActionMap;
using kay::game::ActionType;
using kay::game::BindingsFile;
using kay::tests::ExpectedErrors;

namespace
{

constexpr std::string_view kDefaults = R"({
    "version": 1,
    "contexts": {
        "game": { "Jump": ["Space", "Gamepad.South"], "Move": ["A,D,S,W"], "Wave": [] },
        "camera": { "Fast": ["LeftShift"] }
    }
})";

// A program, from its start to its end: the folder stays for the next one.
struct Program
{
    explicit Program(const kay::tests::ScratchDirectory& scratch, bool remembers = true)
        : file(files, actions, {"files:/default.json", remembers ? "files:/input.json" : ""})
    {
        REQUIRE(files.mount("files", scratch.path(), kay::io::MountAccess::ReadWrite));
        ActionContextDesc desc;
        desc.name = "game";
        const auto game = actions.addContext(desc);
        jump = actions.addAction(game, "Jump", ActionType::Button);
        move = actions.addAction(game, "Move", ActionType::Axis2D);
        wave = actions.addAction(game, "Wave", ActionType::Button);
        desc.name = "camera";
        fast = actions.addAction(actions.addContext(desc), "Fast", ActionType::Button);
        kay::game::registerCommands(console, actions, file);
    }

    void write(std::string_view name, std::string_view text) const
    {
        REQUIRE(files.writeTextAtomic(std::string("files:/") + std::string(name), text));
    }
    [[nodiscard]] std::string read(std::string_view name) const
    {
        const std::string path = std::string("files:/") + std::string(name);
        return files.info(path) ? files.readText(path).value_or("") : "";
    }
    // "Space Gamepad.South"
    [[nodiscard]] std::string bound(ActionId action) const
    {
        std::string text;
        for (const kay::game::InputBinding& binding : actions.bindings(action))
        {
            text += (text.empty() ? "" : " ") + toString(binding);
        }
        return text;
    }

    kay::io::FileSystem files;
    ActionMap actions;
    BindingsFile file;
    kay::CVarRegistry console;
    ActionId jump{};
    ActionId move{};
    ActionId wave{};
    ActionId fast{};
};

} // namespace

TEST_CASE("game::BindingsFile: the bindings that come with the game")
{
    const kay::tests::ScratchDirectory scratch("bindings-defaults");
    Program program(scratch);
    program.write("default.json", kDefaults);
    REQUIRE(program.file.load());
    CHECK(program.bound(program.jump) == "Space Gamepad.South");
    CHECK(program.bound(program.move) == "A,D,S,W");
    CHECK(program.bound(program.wave) == "");
    CHECK(program.bound(program.fast) == "LeftShift");
    CHECK_FALSE(program.file.isChanged(program.jump));
    CHECK(program.read("input.json").empty()); // nothing to remember
}

TEST_CASE("game::BindingsFile: a mistake in the bindings of the game is found when it starts")
{
    const kay::tests::ScratchDirectory scratch("bindings-mistakes");
    const ExpectedErrors expectedErrors;
    {
        Program program(scratch);
        CHECK_FALSE(program.file.load()); // no file
    }
    constexpr std::string_view kCamera = R"("camera": { "Fast": ["LeftShift"] })";
    const auto with = [&](std::string_view game)
    {
        return R"({ "version": 1, "contexts": { )" + std::string(kCamera) + ", " + std::string(game) + "} }";
    };
    for (const std::string& text : {
             std::string("{"),
             std::string("[]"),
             std::string(R"({ "contexts": {} })"),
             std::string(R"({ "version": 1 })"),
             std::string(R"({ "version": 1, "contexts": [] })"),
             std::string(R"({ "version": 2, "contexts": {} })"),
             with(R"("game": { "Jump": ["Space"], "Move": [] })"),                         // no Wave
             with(R"("game": { "Jump": ["Space"], "Move": [], "Wave": [], "Hop": [] })"),  // no such action
             with(R"("game": { "Jump": ["Space"], "Move": [], "Wave": [] }, "menu": {})"), // nor context
             with(R"("game": [])"),
             with(R"("game": { "Jump": "Space", "Move": [], "Wave": [] })"),          // not a list
             with(R"("game": { "Jump": [32], "Move": [], "Wave": [] })"),             // nor of texts
             with(R"("game": { "Jump": ["Spcae"], "Move": [], "Wave": [] })"),        // no such key
             with(R"("game": { "Jump": ["Space"], "Move": ["Space"], "Wave": [] })"), // of another type
         })
    {
        CAPTURE(text);
        Program program(scratch);
        program.write("default.json", text);
        CHECK_FALSE(program.file.load());
    }
    std::string many = R"("game": { "Move": [], "Wave": [], "Jump": ["Space")";
    for (kay::usize i = 0; i < ActionMap::kMaxBindings; ++i)
    {
        many += R"(, "J")";
    }
    Program program(scratch);
    program.write("default.json", with(many + "] }"));
    CHECK_FALSE(program.file.load());
    // What is good is there.
    CHECK(program.bound(program.fast) == "LeftShift");
}

TEST_CASE("game::BindingsFile: what the player changes is remembered, and the rest follows the game")
{
    const kay::tests::ScratchDirectory scratch("bindings-player");
    {
        Program program(scratch);
        program.write("default.json", kDefaults);
        REQUIRE(program.file.load());
        CHECK(program.console.execute("input.bind game.jump J LeftCtrl+K").succeeded);
        CHECK(program.console.execute("input.bind camera.Fast none").succeeded);
        CHECK(program.bound(program.jump) == "J LeftCtrl+K");
        CHECK(program.bound(program.fast) == "");
        CHECK(program.file.isChanged(program.jump));
        const std::string saved = program.read("input.json");
        CHECK(saved.find("LeftCtrl+K") != std::string::npos);
        CHECK(saved.find("Move") == std::string::npos);
    }
    {
        // The game has changed two defaults: the player's own stays.
        Program program(scratch);
        std::string changed(kDefaults);
        changed.replace(changed.find("Space"), 5, "Enter");
        changed.replace(changed.find("A,D,S,W"), 7, "F,H,G,T");
        program.write("default.json", changed);
        REQUIRE(program.file.load());
        CHECK(program.bound(program.jump) == "J LeftCtrl+K");
        CHECK(program.bound(program.fast) == "");
        CHECK(program.bound(program.move) == "F,H,G,T");
        CHECK(program.console.execute("input.reset game.Jump").succeeded);
        CHECK(program.bound(program.jump) == "Enter Gamepad.South");
        CHECK(program.bound(program.fast) == "");
    }
    {
        // A program that does not remember reads none of them, and writes nothing.
        Program program(scratch, false);
        const std::string before = program.read("input.json");
        REQUIRE(program.file.load());
        CHECK(program.bound(program.fast) == "LeftShift");
        CHECK(program.console.execute("input.bind game.Jump K").succeeded);
        CHECK(program.bound(program.jump) == "K");
        CHECK(program.read("input.json") == before);
    }
    Program program(scratch);
    REQUIRE(program.file.load());
    CHECK(program.bound(program.fast) == "");
    CHECK(program.console.execute("input.reset").succeeded);
    CHECK(program.bound(program.fast) == "LeftShift");
    CHECK(program.read("input.json").find("Fast") == std::string::npos);
}

TEST_CASE("game::BindingsFile: a file of the player with mistakes never stops the game")
{
    const kay::tests::ScratchDirectory scratch("bindings-damaged");
    const ExpectedErrors expectedErrors;
    {
        Program program(scratch);
        program.write("default.json", kDefaults);
        // An action that the game does not have any more, one that is wrong, one that is good.
        program.write("input.json", R"({ "version": 1, "contexts": { "game":
            { "Hop": ["H"], "Jump": ["Jmp"], "Wave": ["V"] }, "car": { "Brake": ["B"] } } })");
        CHECK(program.file.load());
        CHECK(program.bound(program.jump) == "Space Gamepad.South");
        CHECK(program.bound(program.wave) == "V");
        CHECK(program.read("input.json.bad").empty());
    }
    for (const std::string_view text : {"{ not JSON", R"({ "version": 9, "contexts": {} })"})
    {
        CAPTURE(text);
        Program program(scratch);
        program.write("input.json", text);
        CHECK(program.file.load());
        CHECK(program.bound(program.wave) == "");
        CHECK(program.read("input.json.bad") == text);
    }
}

TEST_CASE("game::registerCommands: the actions in the console")
{
    const kay::tests::ScratchDirectory scratch("bindings-console");
    Program program(scratch, false);
    program.write("default.json", kDefaults);
    REQUIRE(program.file.load());
    CHECK(program.console.execute("input.list").text == "game.Jump:  Space  Gamepad.South\n"
                                                        "game.Move:  A,D,S,W\n"
                                                        "game.Wave:  none\n"
                                                        "camera.Fast:  LeftShift");
    CHECK(program.console.execute("input.list camera").text == "camera.Fast:  LeftShift");
    CHECK_FALSE(program.console.execute("input.list menu").succeeded);
    CHECK_FALSE(program.console.execute("input.list game camera").succeeded);

    // What is wrong changes nothing.
    for (const std::string_view line :
         {"input.bind", "input.bind game.Jump", "input.bind game.Hop H", "input.bind game.Jump Spcae",
          "input.bind game.Jump J A,D", "input.reset game.Hop", "input.reset game.Jump game.Move",
          "input.bind game.Jump A B C D E F G H I J K L M N O P Q"})
    {
        CAPTURE(line);
        const kay::CVarReply reply = program.console.execute(line);
        CHECK_FALSE(reply.succeeded);
        CHECK_FALSE(reply.text.empty());
    }
    CHECK(program.bound(program.jump) == "Space Gamepad.South");

    // A key that already does something else in the same context.
    CHECK(program.console.execute("input.bind game.Wave W").text ==
          "game.Wave:  W  (changed)\nA,D,S,W moves game.Move too");
    CHECK(program.console.execute("input.bind game.Wave LeftCtrl+W").text ==
          "game.Wave:  LeftCtrl+W  (changed)");
    CHECK(program.console.execute("input.bind camera.Fast Space").text == "camera.Fast:  Space  (changed)");
}

TEST_CASE("game::registerCVars: the sensitivity of the player, remembered and within its range")
{
    kay::game::InputSettings settings;
    kay::CVarRegistry registry;
    kay::game::registerCVars(registry, settings);
    CHECK(registry.setFromText("input.mouseSensitivity", "2.5").succeeded);
    CHECK(settings.mouseSensitivity == 2.5f);
    static_cast<void>(registry.setFromText("input.stickDeadZone", "3"));
    CHECK(settings.stickDeadZone == kay::game::kMaxStickDeadZone);
    CHECK(registry.setFromText("input.invertStickY", "on").succeeded);
    CHECK(settings.invertStickY);
    CHECK_FALSE(settings.invertMouseY);
    CHECK(registry.variables().size() == 6);
    for (const kay::CVar& variable : registry.variables())
    {
        CHECK(kay::hasFlag(variable.flags(), kay::CVarFlags::Saved));
    }
}

TEST_CASE("game::addFlyCameraActions: the bindings of the content move the camera")
{
    // The very file that the sandbox reads.
    kay::io::FileSystem files;
    REQUIRE(files.mount("content", std::filesystem::path(KAY_TEST_DATA_DIR) / ".." / "content"));
    ActionMap actions;
    const kay::game::FlyCameraActions camera = kay::game::addFlyCameraActions(actions);
    // The other actions of that file, which every program that reads it declares.
    const kay::game::CharacterActions player = kay::game::addCharacterActions(actions);
    const auto addButtons = [&actions](const char* context, std::initializer_list<const char*> names)
    {
        kay::game::ActionContextDesc desc;
        desc.name = context;
        const kay::game::ActionContextId id = actions.addContext(desc);
        for (const char* const name : names)
        {
            actions.addAction(id, name, kay::game::ActionType::Button);
        }
    };
    addButtons("sandbox", {"Walk", "FreeMouse"});
    addButtons("playground", {"Throw", "Reset"});
    actions.setEnabled(player.context, false);
    BindingsFile file(files, actions, {"content:/input/default.json", ""});
    REQUIRE(file.load());

    using kay::platform::Key;
    kay::platform::Input input;
    const auto fly = [&]
    {
        actions.update(input, kay::game::InputSettings{}, 1.0f / 60.0f);
        return kay::game::flyCameraInput(actions, camera);
    };
    CHECK((fly().move == kay::math::Vec3(0.0f)));
    CHECK(fly().speed == kay::game::kFlySpeed);
    input.onKey(Key::W, true);
    CHECK((fly().move == kay::math::Vec3(0.0f, 0.0f, 1.0f)));
    input.onKey(Key::W, false);
    input.onKey(Key::A, true);
    input.onKey(Key::E, true);
    input.onKey(Key::RightShift, true);
    CHECK((fly().move == kay::math::Vec3(-1.0f, 1.0f, 0.0f)));
    CHECK(fly().speed == kay::game::kFastFlySpeed);

    // The mouse turns it with the right button only: to the right the yaw goes down, and down so does the
    // pitch.
    input.onMouseMove(10.0f, 10.0f, 10.0f, 10.0f);
    CHECK(fly().yawDelta == 0.0f);
    input.onMouseButton(kay::platform::MouseButton::Right, true);
    CHECK(fly().yawDelta == doctest::Approx(-0.025f));
    CHECK(fly().pitchDelta == doctest::Approx(-0.025f));
}

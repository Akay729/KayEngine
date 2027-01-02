// SPDX-License-Identifier: MIT
// Tests for the registry of the variables and the commands (kay::CVarRegistry). The settings of the engine
// are registered by render::registerCVars, tested in render/RenderCVarsTests.cpp.
#include <array>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/CVar.h"
#include "kay/core/Types.h"

namespace
{

using kay::CVar;
using kay::CVarCompletion;
using kay::CVarFlags;
using kay::CVarRegistry;
using kay::CVarReply;
using kay::CVarType;
using kay::CVarValue;
using kay::f32;
using kay::i64;
using kay::u32;
using kay::u8;
using kay::usize;

enum class Curve : u8
{
    Neutral,
    Film,
    None,
};
constexpr std::array kCurves = {Curve::Neutral, Curve::Film, Curve::None};

[[nodiscard]] std::string_view toString(Curve curve)
{
    switch (curve)
    {
        case Curve::Neutral:
            return "PBR Neutral";
        case Curve::Film:
            return "Film";
        case Curve::None:
            return "None";
    }
    return "?";
}

// The settings of a small program, one of each type, and their registry.
struct Settings
{
    bool vsync = true;
    u32 frameRate = 60;
    f32 scale = 1.0f;
    std::string title = "Kay";
    Curve curve = Curve::Neutral;
    std::string gpu = "llvmpipe";
};

struct Program
{
    explicit Program(bool development = true) : registry(development)
    {
        registry.addBool({"r.vsync", "Waits for the display", CVarFlags::Saved}, settings.vsync);
        registry.addInt({"r.frameRate", "Frames per second", CVarFlags::Saved}, settings.frameRate, 10, 1000);
        registry.addReal({"r.scale", "Size of the image", CVarFlags::None}, settings.scale, 0.25f, 1.0f);
        registry.addString({"game.title", "Text of the title bar", CVarFlags::None}, settings.title);
        registry.addEnum({"r.curve", "The curve of the colors", CVarFlags::Development}, settings.curve,
                         kCurves);
        registry.addString({"r.gpu", "The GPU in use", CVarFlags::ReadOnly}, settings.gpu);
    }

    Settings settings;
    CVarRegistry registry;
};

[[nodiscard]] std::vector<std::string> variableNames(const CVarRegistry& registry)
{
    std::vector<std::string> names;
    for (const CVar& variable : registry.variables())
    {
        names.push_back(variable.name());
    }
    return names;
}

// The text of the reply to a line that must succeed, or must fail.
[[nodiscard]] std::string run(CVarRegistry& registry, std::string_view line)
{
    CAPTURE(line);
    const CVarReply reply = registry.execute(line);
    CHECK(reply.succeeded);
    return reply.text;
}
[[nodiscard]] std::string runBadly(CVarRegistry& registry, std::string_view line)
{
    CAPTURE(line);
    const CVarReply reply = registry.execute(line);
    CHECK_FALSE(reply.succeeded);
    return reply.text;
}

} // namespace

TEST_CASE("CVarRegistry: a variable knows its type, its default, its range and its flags")
{
    const Program program;
    const CVarRegistry& registry = program.registry;
    CHECK(variableNames(registry) ==
          std::vector<std::string>{"game.title", "r.curve", "r.frameRate", "r.gpu", "r.scale", "r.vsync"});

    const CVar* const vsync = registry.find("r.vsync");
    REQUIRE(vsync != nullptr);
    CHECK((vsync->type() == CVarType::Bool));
    CHECK(vsync->description() == "Waits for the display");
    CHECK((vsync->defaultValue() == CVarValue(true)));
    CHECK(hasFlag(vsync->flags(), CVarFlags::Saved));
    CHECK_FALSE(hasFlag(vsync->flags(), CVarFlags::ReadOnly));

    const CVar* const frameRate = registry.find("r.frameRate");
    REQUIRE(frameRate != nullptr);
    CHECK((frameRate->type() == CVarType::Int));
    CHECK((frameRate->value() == CVarValue(i64{60})));
    CHECK((frameRate->minimum() == CVarValue(i64{10})));
    CHECK((frameRate->maximum() == CVarValue(i64{1000})));

    const CVar* const scale = registry.find("r.scale");
    REQUIRE(scale != nullptr);
    CHECK((scale->type() == CVarType::Real));
    CHECK((scale->minimum() == CVarValue(0.25f)));
    CHECK(scale->accepted() == "a number from 0.25 to 1");

    const CVar* const curve = registry.find("r.curve");
    REQUIRE(curve != nullptr);
    CHECK((curve->type() == CVarType::Enum));
    REQUIRE(curve->enumNames().size() == 3u);
    CHECK(curve->enumNames()[0] == "pbr-neutral");
    CHECK((curve->value() == CVarValue(std::string("pbr-neutral"))));

    const CVar* const title = registry.find("game.title");
    REQUIRE(title != nullptr);
    CHECK((title->type() == CVarType::String));
    CHECK(title->textOf(title->value()) == "\"Kay\"");

    // Upper and lower case are the same letter; part of a name is not the name.
    CHECK(registry.find("R.VSYNC") == vsync);
    CHECK(registry.find("r.vsyn") == nullptr);
    CHECK(registry.find("") == nullptr);
    CHECK(kay::toString(CVarType::Enum) == std::string_view("enum"));
}

TEST_CASE("CVarRegistry: a variable and the value of the program are the same thing")
{
    Program program;
    Settings& settings = program.settings;
    CVarRegistry& registry = program.registry;

    CHECK(registry.setValue("r.vsync", false).succeeded);
    CHECK_FALSE(settings.vsync);
    CHECK(registry.setValue("r.frameRate", i64{144}).succeeded);
    CHECK(settings.frameRate == 144u);
    CHECK(registry.setValue("r.scale", 0.5f).succeeded);
    CHECK(settings.scale == 0.5f);
    CHECK(registry.setValue("r.scale", i64{1}).succeeded);
    CHECK(settings.scale == 1.0f);
    CHECK(registry.setValue("game.title", std::string("Stanza")).succeeded);
    CHECK(settings.title == "Stanza");
    CHECK(registry.setValue("r.curve", std::string("film")).succeeded);
    CHECK((settings.curve == Curve::Film));

    // What the program changes shows at once, and the defaults stay those of the registration.
    settings.scale = 0.75f;
    settings.curve = Curve::None;
    CHECK((registry.find("r.scale")->value() == CVarValue(0.75f)));
    CHECK((registry.find("r.curve")->value() == CVarValue(std::string("none"))));
    CHECK((registry.find("r.curve")->defaultValue() == CVarValue(std::string("pbr-neutral"))));

    // A value of another type changes nothing.
    CHECK_FALSE(registry.setValue("r.vsync", i64{1}).succeeded);
    CHECK_FALSE(registry.setValue("r.frameRate", 72.0f).succeeded);
    CHECK_FALSE(registry.setValue("r.curve", true).succeeded);
    CHECK_FALSE(registry.setValue("game.title", 1.0f).succeeded);
    CHECK_FALSE(settings.vsync);
    CHECK(settings.frameRate == 144u);
    CHECK((settings.curve == Curve::None));
    CHECK(settings.title == "Stanza");
}

TEST_CASE("CVarRegistry: a boolean can go through functions of the program")
{
    std::vector<bool> written;
    bool value = false;
    CVarRegistry registry;
    registry.addBool(
        {"r.pass.Shadow", "Draws the shadow", CVarFlags::None}, [&value] { return value; },
        [&](bool wanted)
        {
            value = wanted;
            written.push_back(wanted);
        });
    CHECK(run(registry, "r.pass.shadow on") == "r.pass.Shadow = on");
    CHECK(run(registry, "r.pass.shadow off") == "r.pass.Shadow = off");
    CHECK(written == std::vector<bool>{true, false});
}

TEST_CASE("CVarRegistry: a value out of its range becomes the nearest end of it")
{
    Program program;
    Settings& settings = program.settings;
    CVarRegistry& registry = program.registry;

    CHECK(run(registry, "r.scale 2") == "r.scale = 1 (2 is out of its range, from 0.25 to 1)");
    CHECK(settings.scale == 1.0f);
    CHECK(run(registry, "r.scale -3.5") == "r.scale = 0.25 (-3.5 is out of its range, from 0.25 to 1)");
    CHECK(settings.scale == 0.25f);
    CHECK(run(registry, "r.frameRate 5") == "r.frameRate = 10 (5 is out of its range, from 10 to 1000)");
    CHECK(settings.frameRate == 10u);
    CHECK(run(registry, "r.frameRate 5000000000") ==
          "r.frameRate = 1000 (5000000000 is out of its range, from 10 to 1000)");
    CHECK(settings.frameRate == 1000u);
    CHECK(run(registry, "r.frameRate -1") == "r.frameRate = 10 (-1 is out of its range, from 10 to 1000)");
    CHECK(run(registry, "r.frameRate 1000") == "r.frameRate = 1000");

    // Not a number, and beyond every number: refused.
    settings.scale = 0.5f;
    CHECK_FALSE(registry.setValue("r.scale", std::numeric_limits<f32>::quiet_NaN()).succeeded);
    CHECK_FALSE(registry.setValue("r.scale", std::numeric_limits<f32>::infinity()).succeeded);
    CHECK_FALSE(registry.execute("r.scale nan").succeeded);
    CHECK_FALSE(registry.execute("r.frameRate 99999999999999999999").succeeded);
    CHECK(settings.scale == 0.5f);
    CHECK(settings.frameRate == 1000u);
}

TEST_CASE("CVarRegistry: the values are read as one types them")
{
    Program program;
    Settings& settings = program.settings;
    CVarRegistry& registry = program.registry;

    for (const std::string_view text : {"off", "OFF", "false", "0"})
    {
        CAPTURE(text);
        settings.vsync = true;
        CHECK(registry.setFromText("r.vsync", text).succeeded);
        CHECK_FALSE(settings.vsync);
    }
    for (const std::string_view text : {"on", "On", "true", "1"})
    {
        CAPTURE(text);
        settings.vsync = false;
        CHECK(registry.setFromText("r.vsync", text).succeeded);
        CHECK(settings.vsync);
    }
    for (const std::string_view text : {"", "2", "yes please", "o"})
    {
        CAPTURE(text);
        CHECK_FALSE(registry.setFromText("r.vsync", text).succeeded);
        CHECK(settings.vsync);
    }
    CHECK(registry.setFromText("r.vsync", "maybe").text == "r.vsync takes on or off, not maybe");

    CHECK(registry.setFromText("r.curve", "PBR-Neutral").succeeded);
    CHECK((settings.curve == Curve::Neutral));
    CHECK(registry.setFromText("r.curve", "none").succeeded);
    CHECK((settings.curve == Curve::None));
    CHECK(registry.setFromText("r.curve", "fil").text ==
          "r.curve takes one of pbr-neutral, film, none, not fil");
    CHECK((settings.curve == Curve::None));

    CHECK_FALSE(registry.setFromText("r.frameRate", "60.5").succeeded);
    CHECK_FALSE(registry.setFromText("r.frameRate", "60 fps").succeeded);
    CHECK_FALSE(registry.setFromText("r.scale", "0,5").succeeded);
    CHECK(settings.frameRate == 60u);
    CHECK(settings.scale == 1.0f);

    // The text of a string is taken as it is.
    CHECK(registry.setFromText("game.title", "La \"mia\" stanza = 1").succeeded);
    CHECK(settings.title == "La \"mia\" stanza = 1");
    CHECK(registry.setFromText("game.title", "").succeeded);
    CHECK(settings.title.empty());
}

TEST_CASE("CVarRegistry: numbers are written as one would type them")
{
    f32 value = 0.0f;
    CVarRegistry registry;
    registry.addReal({"value", "A number", CVarFlags::None}, value, -1000000.0f, 1000000.0f);
    const CVar& variable = *registry.find("value");
    CHECK(variable.textOf(CVarValue(0.0f)) == "0");
    CHECK(variable.textOf(CVarValue(0.1f)) == "0.1");
    CHECK(variable.textOf(CVarValue(-8.0f)) == "-8");
    CHECK(variable.textOf(CVarValue(100000.0f)) == "100000");
    CHECK(variable.textOf(CVarValue(0.00025f)) == "0.00025");
    CHECK(variable.textOf(CVarValue(1.0f / 3.0f)) == "0.33333334");
}

TEST_CASE("CVarRegistry: a line shows or changes a variable")
{
    Program program;
    Settings& settings = program.settings;
    CVarRegistry& registry = program.registry;

    CHECK(run(registry, "r.vsync") == "r.vsync = on (default on)");
    CHECK(run(registry, "  R.Vsync   off ") == "r.vsync = off");
    CHECK_FALSE(settings.vsync);
    CHECK(run(registry, "r.vsync") == "r.vsync = off (default on)");
    CHECK(run(registry, "r.vsync=on") == "r.vsync = on");
    CHECK(settings.vsync);
    CHECK(run(registry, "r.scale\t=\t0.5") == "r.scale = 0.5");
    CHECK(settings.scale == 0.5f);
    CHECK(run(registry, "game.title \"La mia stanza\"") == "game.title = \"La mia stanza\"");
    CHECK(settings.title == "La mia stanza");
    CHECK(run(registry, "game.title a=b") == "game.title = \"a=b\"");
    CHECK(run(registry, "game.title = \"\"") == "game.title = \"\"");
    CHECK(settings.title.empty());
    CHECK(run(registry, "").empty());
    CHECK(run(registry, "  \t ").empty());

    CHECK(runBadly(registry, "r.vsync off on") == "r.vsync takes one value: on or off");
    CHECK(runBadly(registry, "r.vsync =") == "r.vsync takes one value: on or off");
    CHECK(runBadly(registry, "game.title La mia stanza") ==
          "game.title takes one value: put a text with blanks in double quotes");
    CHECK(runBadly(registry, "game.title \"La mia") == "A double quote is never closed");
    CHECK(settings.vsync);
    CHECK(settings.title.empty());
}

TEST_CASE("CVarRegistry: an unknown name changes nothing, and similar names are suggested")
{
    Program program;
    CVarRegistry& registry = program.registry;
    CHECK(runBadly(registry, "vsync off") == "There is no variable or command named 'vsync': is it r.vsync?");
    CHECK(runBadly(registry, "r.fxaa") ==
          "There is no variable or command named 'r.fxaa': list shows them all");
    CHECK(runBadly(registry, "=1") == "There is no variable or command named '': list shows them all");
    CHECK_FALSE(registry.setValue("r.fxaa", true).succeeded);
    CHECK_FALSE(registry.setFromText("r.fxaa", "on").succeeded);
    CHECK(program.settings.vsync);
}

TEST_CASE("CVarRegistry: a read-only variable is shown but not changed")
{
    Program program;
    CVarRegistry& registry = program.registry;
    CHECK(run(registry, "r.gpu") == "r.gpu = \"llvmpipe\" (default \"llvmpipe\")");
    CHECK(runBadly(registry, "r.gpu other") == "r.gpu is read-only");
    CHECK(runBadly(registry, "reset r.gpu") == "r.gpu is read-only");
    CHECK_FALSE(registry.setValue("r.gpu", std::string("other")).succeeded);
    CHECK(program.settings.gpu == "llvmpipe");
    // The program still can.
    program.settings.gpu = "Radeon";
    CHECK(run(registry, "r.gpu") == "r.gpu = \"Radeon\" (default \"llvmpipe\")");
}

TEST_CASE("CVarRegistry: without development what is only for it does not exist")
{
    Program program(false);
    CVarRegistry& registry = program.registry;
    registry.addCommand({"crash", "Stops the program", CVarFlags::Development}, "",
                        [](std::span<const std::string>) { return CVarReply{true, "Boom"}; });
    CHECK(registry.find("r.curve") == nullptr);
    CHECK(registry.find("r.vsync") != nullptr);
    CHECK_FALSE(registry.execute("r.curve none").succeeded);
    CHECK_FALSE(registry.execute("crash").succeeded);
    CHECK((program.settings.curve == Curve::Neutral));
    CHECK(registry.complete("r.c").candidates.empty());
}

TEST_CASE("CVarRegistry: a command receives its arguments")
{
    CVarRegistry registry;
    std::vector<std::string> received;
    registry.addCommand({"light.move", "Moves a light", CVarFlags::None}, "NAME X Y Z",
                        [&received](std::span<const std::string> arguments)
                        {
                            received.assign(arguments.begin(), arguments.end());
                            return arguments.size() == 4 ? CVarReply{true, "Moved"}
                                                         : CVarReply{false, "light.move takes 4 arguments"};
                        });
    CHECK(run(registry, "light.move \"Ceiling spot\" 1 -2.5  a=b") == "Moved");
    CHECK(received == std::vector<std::string>{"Ceiling spot", "1", "-2.5", "a=b"});
    CHECK(runBadly(registry, "LIGHT.MOVE") == "light.move takes 4 arguments");
    CHECK(received.empty());
    CHECK(runBadly(registry, "light.move = 3") == "light.move is a command: it has no value");
    CHECK(registry.setFromText("light.move", "3").text == "light.move is a command: it has no value");
    CHECK(runBadly(registry, "reset light.move") == "light.move is a command: it has no value");

    // A command can remove itself.
    registry.addCommand({"once", "Runs once", CVarFlags::None}, "",
                        [&registry](std::span<const std::string>)
                        {
                            registry.remove("once");
                            return CVarReply{true, "Done"};
                        });
    CHECK(run(registry, "once") == "Done");
    CHECK_FALSE(registry.execute("once").succeeded);
}

TEST_CASE("CVarRegistry: what is removed can be registered again")
{
    Program program;
    CVarRegistry& registry = program.registry;
    registry.remove("R.vsync");
    registry.remove("r.unknown");
    CHECK(registry.find("r.vsync") == nullptr);
    CHECK_FALSE(registry.execute("r.vsync off").succeeded);
    CHECK(program.settings.vsync);
    bool other = false;
    registry.addBool({"r.vsync", "Another one", CVarFlags::None}, other);
    CHECK(run(registry, "r.vsync on") == "r.vsync = on");
    CHECK(other);
}

TEST_CASE("CVarRegistry: help, list and reset")
{
    Program program;
    CVarRegistry& registry = program.registry;

    CHECK(run(registry, "help").find("list [TEXT]") != std::string::npos);
    CHECK(run(registry, "help r.scale") == "r.scale = 1\n  Size of the image\n"
                                           "  Takes a number from 0.25 to 1; default 1");
    CHECK(run(registry, "help r.gpu").ends_with("default \"llvmpipe\" (read-only)"));
    CHECK(run(registry, "help reset") == "reset NAME\n  Gives a variable its default value again");
    CHECK_FALSE(registry.execute("help r.nothing").succeeded);
    CHECK_FALSE(registry.execute("help r.scale r.vsync").succeeded);

    CHECK(run(registry, "list SCALE") == "r.scale = 1  Size of the image\n1 variable, 0 commands");
    const std::string all = run(registry, "list");
    CHECK(all.ends_with("\n6 variables, 3 commands"));
    CHECK(all.starts_with("game.title = \"Kay\"     Text of the title bar\n"));
    CHECK(all.find("\nlist [TEXT] ") != std::string::npos);
    CHECK_FALSE(registry.execute("list nothing").succeeded);

    program.settings.scale = 0.3f;
    CHECK(run(registry, "reset r.scale") == "r.scale = 1");
    CHECK(program.settings.scale == 1.0f);
    CHECK_FALSE(registry.execute("reset").succeeded);
    CHECK_FALSE(registry.execute("reset r.nothing").succeeded);
}

TEST_CASE("CVarRegistry: a new default is followed by the variables at their default only")
{
    Program program;
    CVarRegistry& registry = program.registry;

    CHECK(registry.setDefault("r.scale", "0.5").text == "r.scale is 0.5 by default");
    CHECK(program.settings.scale == 0.5f);
    program.settings.scale = 0.75f; // somebody changes it
    CHECK(registry.setDefault("r.scale", "0.25").succeeded);
    CHECK(program.settings.scale == 0.75f);
    CHECK(run(registry, "reset r.scale") == "r.scale = 0.25");

    CHECK_FALSE(registry.setDefault("r.nothing", "1").succeeded);
    CHECK_FALSE(registry.setDefault("r.gpu", "other").succeeded); // read-only
    CHECK_FALSE(registry.setDefault("r.scale", "much").succeeded);
    CHECK(program.settings.scale == 0.25f);
    CHECK(run(registry, "reset r.scale") == "r.scale = 0.25");
}

TEST_CASE("CVarRegistry: a line is completed as far as the names agree")
{
    const Program program;
    const CVarRegistry& registry = program.registry;

    // One name: complete, and ready for the value.
    CVarCompletion completion = registry.complete("r.V");
    CHECK(completion.line == "r.vsync ");
    CHECK(completion.candidates == std::vector<std::string>{"r.vsync"});
    // Several: up to where they differ.
    completion = registry.complete("G");
    CHECK(completion.line == "game.title ");
    completion = registry.complete("r");
    CHECK(completion.line == "r");
    CHECK(completion.candidates ==
          std::vector<std::string>{"r.curve", "r.frameRate", "r.gpu", "r.scale", "r.vsync", "reset"});
    completion = registry.complete("");
    CHECK(completion.line.empty());
    CHECK(completion.candidates.size() == 9u);
    // None: the line stays.
    completion = registry.complete("r.x");
    CHECK(completion.line == "r.x");
    CHECK(completion.candidates.empty());

    // The values.
    CHECK(registry.complete("r.vsync o").candidates == std::vector<std::string>{"off", "on"});
    CHECK(registry.complete("r.vsync of").line == "r.vsync off");
    CHECK(registry.complete("r.curve=P").line == "r.curve=pbr-neutral");
    CHECK(registry.complete("r.curve ").candidates ==
          std::vector<std::string>{"film", "none", "pbr-neutral"});
    CHECK(registry.complete("r.scale ").candidates.empty());
    CHECK(registry.complete("r.vsync on o").candidates.empty());
    // The names again, after a command that takes one.
    CHECK(registry.complete("help r.sc").line == "help r.scale");
    CHECK(registry.complete("reset = r.sc").candidates.empty());
}

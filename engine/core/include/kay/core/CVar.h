// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <array>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "kay/core/Types.h"

namespace kay
{
/// What a variable holds.
enum class CVarType : u8
{
    Bool,
    Int,
    Real,
    String,
    Enum, // one of a list of names
};

/// "bool", "int", "real", "string", "enum".
[[nodiscard]] std::string_view toString(CVarType type);

/// What the program does with a variable besides showing it. Combine them with |.
enum class CVarFlags : u8
{
    None = 0,
    Saved = 1 << 0,       // remembered from a run to the next, in a file (io::SettingsFile)
    ReadOnly = 1 << 1,    // shown, but never changed by its name: only the program changes it
    Development = 1 << 2, // for who makes the game: a registry made without development leaves it out
};

[[nodiscard]] constexpr CVarFlags operator|(CVarFlags a, CVarFlags b)
{
    return static_cast<CVarFlags>(static_cast<u8>(a) | static_cast<u8>(b));
}

/// True when `flags` includes every flag in `wanted`.
[[nodiscard]] constexpr bool hasFlag(CVarFlags flags, CVarFlags wanted)
{
    return (static_cast<u8>(flags) & static_cast<u8>(wanted)) == static_cast<u8>(wanted);
}

/// The value of a variable: bool for Bool, i64 for Int, f32 for Real, a string for String and for Enum, whose
/// value is one of its names.
using CVarValue = std::variant<bool, i64, f32, std::string>;

/// What a variable or a command is called. The registry copies the texts.
struct CVarDesc
{
    /// Letters, digits, '.' and '_': the module, then the setting ("r.resolutionScale"). No two variables or
    /// commands may have the same name; upper and lower case count as the same letter.
    std::string_view name;
    /// One sentence for `help` and `list`, without the period.
    std::string_view description;
    CVarFlags flags = CVarFlags::None;
};

/// The answer to whoever changed a variable or ran a command: whether it worked, and what to show them, one
/// or more lines without the final newline. A command may have nothing to say.
struct CVarReply
{
    bool succeeded = false;
    std::string text;
};

/// A variable of a CVarRegistry.
class CVar
{
public:
    [[nodiscard]] const std::string& name() const { return m_name; }
    [[nodiscard]] const std::string& description() const { return m_description; }
    [[nodiscard]] CVarType type() const { return m_type; }
    [[nodiscard]] CVarFlags flags() const { return m_flags; }
    /// The value now, read from the program's own variable.
    [[nodiscard]] CVarValue value() const { return m_read(); }
    /// The value it had when it was registered, or the one of CVarRegistry::setDefault.
    [[nodiscard]] const CVarValue& defaultValue() const { return m_default; }
    /// The range of an Int or a Real, ends included, as values of the same type.
    [[nodiscard]] const CVarValue& minimum() const { return m_minimum; }
    [[nodiscard]] const CVarValue& maximum() const { return m_maximum; }
    /// The names an Enum can have; empty for the other types.
    [[nodiscard]] std::span<const std::string> enumNames() const { return m_enumNames; }
    /// `value`, one of this variable's, as one types it: "on", "8", "0.5", "taa"; a String in double quotes.
    [[nodiscard]] std::string textOf(const CVarValue& value) const;
    /// What it accepts: "on or off", "a number from 0.25 to 1", "one of none, taa, msaa".
    [[nodiscard]] std::string accepted() const;

private:
    friend class CVarRegistry;

    std::string m_name;
    std::string m_description;
    CVarType m_type = CVarType::Bool;
    CVarFlags m_flags = CVarFlags::None;
    CVarValue m_default;
    CVarValue m_minimum;
    CVarValue m_maximum;
    std::vector<std::string> m_enumNames;
    std::function<CVarValue()> m_read;
    std::function<void(const CVarValue&)> m_write; // takes a value already within the range
};

/// How CVarRegistry::complete goes on with a line.
struct CVarCompletion
{
    /// The line with its last word completed as far as the candidates agree; as it was when there are none.
    std::string line;
    /// What the last word can become, in alphabetical order.
    std::vector<std::string> candidates;
};

/// `name` as one types it: in lower case, with a hyphen in place of a space ("PBR Neutral": "pbr-neutral").
[[nodiscard]] std::string cvarValueName(std::string_view name);

/// The settings of the program as variables with a name, and commands, for a console, the command line and
/// the file that remembers them (io::SettingsFile). The program owns the registry: there are no global
/// variables. The registry does not own the values either: it reads and writes those of the program, given by
/// reference, so whoever changes one side (a panel, the console) finds it changed on the other. They must
/// outlive the registry, or their registration (remove).
///
///     RenderSettings settings;
///     CVarRegistry registry;
///     registry.addBool({"r.vsync", "Waits for the display", CVarFlags::Saved}, settings.vsync);
///     registry.execute("r.vsync off"); // settings.vsync is false
///
/// Not thread-safe: for one thread, the one that uses the values.
class CVarRegistry
{
public:
    /// What a command does with the words after its name.
    using CommandFunction = std::function<CVarReply(std::span<const std::string> arguments)>;

    /// With `development` false, what is registered with CVarFlags::Development is left out, as if it did not
    /// exist: for the game as its players have it. The registry has three commands of its own: `help`,
    /// `list` and `reset`.
    explicit CVarRegistry(bool development = true);
    ~CVarRegistry() = default;
    // Its commands keep its address.
    CVarRegistry(const CVarRegistry&) = delete;
    CVarRegistry& operator=(const CVarRegistry&) = delete;
    CVarRegistry(CVarRegistry&&) = delete;
    CVarRegistry& operator=(CVarRegistry&&) = delete;

    // The variables, one function for each type. The value at this moment is the default: register before
    // applying what the user has chosen. A name that is taken, or with characters it cannot have, is a
    // programming error (assert).

    void addBool(const CVarDesc& desc, bool& value);
    /// For a value that has no address of its own, or that must be changed by a function.
    void addBool(const CVarDesc& desc, std::function<bool()> read, std::function<void(bool)> write);
    /// What is set beyond the range, here and for the reals, becomes the nearest end of it.
    void addInt(const CVarDesc& desc, u32& value, u32 minimum, u32 maximum);
    void addReal(const CVarDesc& desc, f32& value, f32 minimum, f32 maximum);
    void addString(const CVarDesc& desc, std::string& value);
    /// `read` gives the position in `names` of the value, `write` takes it.
    void addEnum(const CVarDesc& desc, std::vector<std::string> names, std::function<usize()> read,
                 std::function<void(usize)> write);
    /// An enum of the program: `values` are the ones it can have, and their names those of its toString, as
    /// cvarValueName writes them.
    template <typename Enum, usize Count>
        requires std::is_enum_v<Enum>
    void addEnum(const CVarDesc& desc, Enum& value, const std::array<Enum, Count>& values)
    {
        std::vector<std::string> names;
        names.reserve(Count);
        for (const Enum candidate : values)
        {
            names.push_back(cvarValueName(toString(candidate)));
        }
        addEnum(
            desc, std::move(names), [&value, values]
            { return static_cast<usize>(std::find(values.begin(), values.end(), value) - values.begin()); },
            [&value, values](usize index) { value = values[index]; });
    }

    /// `usage` names the arguments, for `help`: "NAME [TEXT]"; empty without any.
    void addCommand(const CVarDesc& desc, std::string_view usage, CommandFunction function);

    /// Forgets a variable or a command; unknown names are ignored.
    void remove(std::string_view name);

    /// The variable with this name, or nullptr. Valid until something is registered or removed.
    [[nodiscard]] const CVar* find(std::string_view name) const;
    /// Every variable, in alphabetical order. Valid until something is registered or removed.
    [[nodiscard]] std::span<const CVar> variables() const { return m_variables; }

    /// Changes a variable. It fails, and changes nothing, for an unknown name, a read-only variable, or a
    /// value of another type; an Int is good for a Real too.
    CVarReply setValue(std::string_view name, const CVarValue& value);
    /// The same with the value written as one types it: on, off, true, false, 1 or 0 for a Bool, one of the
    /// names, in upper or lower case, for an Enum, the text as it is for a String.
    CVarReply setFromText(std::string_view name, std::string_view text);

    /// Changes the default of a variable, as the quality presets do: what `reset` goes back to, and what the
    /// settings file leaves out. A variable that is at its default follows it, one that has been changed
    /// stays as it is. It fails as setFromText does.
    CVarReply setDefault(std::string_view name, std::string_view text);

    /// Runs a line as typed in a console:
    /// - `NAME` shows a variable; `NAME VALUE` and `NAME = VALUE` change it;
    /// - `COMMAND ARGUMENTS...` runs a command.
    /// Blanks separate the words, except between double quotes. An empty line does nothing.
    CVarReply execute(std::string_view line);
    /// Completes the last word of a line, the first with the names of the variables and of the commands, the
    /// others with the values of the variable, or with the names again after `help`, `list` and `reset`.
    [[nodiscard]] CVarCompletion complete(std::string_view line) const;

private:
    struct Command
    {
        std::string name;
        std::string description;
        std::string usage;
        CommandFunction function;
        bool takesNames = false; // its argument is the name of a variable or a command (complete)
    };

    // The new variable, in its place in the order, still without its value; nullptr when it is left out.
    [[nodiscard]] CVar* add(const CVarDesc& desc, CVarType type);
    // True when a new variable or command can have this name; otherwise it asserts.
    [[nodiscard]] bool checkName(std::string_view name) const;
    [[nodiscard]] CVar* findVariable(std::string_view name);
    [[nodiscard]] const Command* findCommand(std::string_view name) const;
    [[nodiscard]] std::vector<std::string> names() const;
    [[nodiscard]] CVarReply unknownName(std::string_view name) const;
    static CVarReply assign(CVar& variable, const CVarValue& value);

    [[nodiscard]] CVarReply help(std::span<const std::string> arguments) const;
    [[nodiscard]] CVarReply list(std::span<const std::string> arguments) const;
    CVarReply reset(std::span<const std::string> arguments);

    bool m_development = true;
    std::vector<CVar> m_variables;   // by name
    std::vector<Command> m_commands; // by name
};
} // namespace kay

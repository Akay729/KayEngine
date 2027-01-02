// SPDX-License-Identifier: MIT
#include "kay/core/CVar.h"

#include <charconv>
#include <cmath>
#include <format>
#include <iterator>
#include <optional>
#include <system_error>

#include "kay/core/Assert.h"

namespace kay
{
namespace
{
constexpr std::string_view kBlanks = " \t";
// The most names suggested for an unknown one.
constexpr usize kMaxSuggestions = 4;

// Names are plain ASCII: no locale takes part.
[[nodiscard]] constexpr char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] bool sameLetter(char a, char b)
{
    return lower(a) == lower(b);
}

[[nodiscard]] bool sameName(std::string_view a, std::string_view b)
{
    return std::ranges::equal(a, b, sameLetter);
}

[[nodiscard]] bool nameBefore(std::string_view a, std::string_view b)
{
    return std::ranges::lexicographical_compare(a, b, [](char x, char y) { return lower(x) < lower(y); });
}

[[nodiscard]] bool startsWith(std::string_view text, std::string_view start)
{
    return text.size() >= start.size() && sameName(text.substr(0, start.size()), start);
}

[[nodiscard]] bool contains(std::string_view text, std::string_view part)
{
    return !std::ranges::search(text, part, sameLetter).empty() || part.empty();
}

// The whole text as a number; nullopt when it is something else or does not fit.
template <typename Number>
[[nodiscard]] std::optional<Number> parseNumber(std::string_view text)
{
    Number value{};
    const char* const end = text.data() + text.size();
    const auto [parsedEnd, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || parsedEnd != end)
    {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::optional<bool> parseBool(std::string_view text)
{
    if (sameName(text, "on") || sameName(text, "true") || text == "1")
    {
        return true;
    }
    if (sameName(text, "off") || sameName(text, "false") || text == "0")
    {
        return false;
    }
    return std::nullopt;
}

// The shortest text that gives the same number back, without an exponent for the sizes a setting has:
// "100000", not "1e+05".
[[nodiscard]] std::string realText(f32 value)
{
    const f32 size = std::abs(value);
    if (value != 0.0f && !(size >= 1e-4f && size < 1e9f))
    {
        return std::format("{}", value);
    }
    std::array<char, 32> text{};
    const auto [end, error] =
        std::to_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed);
    return error == std::errc{} ? std::string(text.data(), end) : std::format("{}", value);
}

// A line split into words, as execute reads it.
struct Words
{
    std::vector<std::string> words;
    bool assignment = false; // an '=' follows the first word
    bool openQuote = false;  // a double quote is never closed
};

[[nodiscard]] Words splitWords(std::string_view line)
{
    Words result;
    usize at = 0;
    while ((at = line.find_first_not_of(kBlanks, at)) != std::string_view::npos)
    {
        if (line[at] == '=' && result.words.size() == 1 && !result.assignment)
        {
            result.assignment = true;
            ++at;
        }
        else if (line[at] == '"')
        {
            const usize close = line.find('"', at + 1);
            result.words.emplace_back(line.substr(at + 1, close - at - 1));
            if (close == std::string_view::npos)
            {
                result.openQuote = true;
                break;
            }
            at = close + 1;
        }
        else
        {
            // Only the first word ends at an '=': a value can have one inside.
            const usize end =
                std::min(line.find_first_of(result.words.empty() ? " \t=" : kBlanks, at), line.size());
            result.words.emplace_back(line.substr(at, end - at));
            at = end;
        }
    }
    return result;
}

[[nodiscard]] std::string joined(std::span<const std::string> texts, std::string_view separator)
{
    std::string result;
    for (const std::string& text : texts)
    {
        if (!result.empty())
        {
            result += separator;
        }
        result += text;
    }
    return result;
}

// "1 variable", "2 variables".
[[nodiscard]] std::string counted(usize count, std::string_view noun)
{
    return std::format("{} {}{}", count, noun, count == 1 ? "" : "s");
}

// " (saved, read-only)", or nothing.
[[nodiscard]] std::string flagsText(CVarFlags flags)
{
    std::vector<std::string> names;
    if (hasFlag(flags, CVarFlags::Saved))
    {
        names.emplace_back("saved");
    }
    if (hasFlag(flags, CVarFlags::ReadOnly))
    {
        names.emplace_back("read-only");
    }
    if (hasFlag(flags, CVarFlags::Development))
    {
        names.emplace_back("development");
    }
    return names.empty() ? std::string() : std::format(" ({})", joined(names, ", "));
}

[[nodiscard]] CVarReply failure(std::string text)
{
    return {false, std::move(text)};
}

[[nodiscard]] CVarReply success(std::string text)
{
    return {true, std::move(text)};
}

[[nodiscard]] CVarReply readOnly(const CVar& variable)
{
    return failure(std::format("{} is read-only", variable.name()));
}
} // namespace

std::string_view toString(CVarType type)
{
    switch (type)
    {
        case CVarType::Bool:
            return "bool";
        case CVarType::Int:
            return "int";
        case CVarType::Real:
            return "real";
        case CVarType::String:
            return "string";
        case CVarType::Enum:
            return "enum";
    }
    return "unknown";
}

std::string cvarValueName(std::string_view name)
{
    std::string result(name);
    for (char& c : result)
    {
        c = c == ' ' ? '-' : lower(c);
    }
    return result;
}

std::string CVar::textOf(const CVarValue& value) const
{
    if (const bool* const boolean = std::get_if<bool>(&value))
    {
        return *boolean ? "on" : "off";
    }
    if (const i64* const integer = std::get_if<i64>(&value))
    {
        return std::format("{}", *integer);
    }
    if (const f32* const real = std::get_if<f32>(&value))
    {
        return realText(*real);
    }
    const std::string* const text = std::get_if<std::string>(&value);
    return m_type == CVarType::Enum ? *text : std::format("\"{}\"", *text);
}

std::string CVar::accepted() const
{
    switch (m_type)
    {
        case CVarType::Bool:
            return "on or off";
        case CVarType::Int:
            return std::format("a whole number from {} to {}", textOf(m_minimum), textOf(m_maximum));
        case CVarType::Real:
            return std::format("a number from {} to {}", textOf(m_minimum), textOf(m_maximum));
        case CVarType::String:
            return "a text";
        case CVarType::Enum:
            return std::format("one of {}", joined(m_enumNames, ", "));
    }
    KAY_UNREACHABLE();
    return {};
}

CVarRegistry::CVarRegistry(bool development) : m_development(development)
{
    using Arguments = std::span<const std::string>;
    addCommand({"help", "Explains a variable or a command"}, "[NAME]",
               [this](Arguments arguments) { return help(arguments); });
    addCommand({"list", "Shows the variables and the commands whose name contains a text, or all of them"},
               "[TEXT]", [this](Arguments arguments) { return list(arguments); });
    addCommand({"reset", "Gives a variable its default value again"}, "NAME",
               [this](Arguments arguments) { return reset(arguments); });
    for (Command& command : m_commands)
    {
        command.takesNames = true;
    }
}

bool CVarRegistry::checkName(std::string_view name) const
{
    const auto allowed = [](char c)
    {
        return (lower(c) >= 'a' && lower(c) <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_';
    };
    const bool valid = !name.empty() && std::ranges::all_of(name, allowed);
    KAY_ASSERT_MSG(valid, "CVarRegistry: '{}' cannot be a name", name);
    const bool unused = find(name) == nullptr && findCommand(name) == nullptr;
    KAY_ASSERT_MSG(unused, "CVarRegistry: the name '{}' is taken", name);
    return valid && unused;
}

CVar* CVarRegistry::add(const CVarDesc& desc, CVarType type)
{
    if (!checkName(desc.name) || (!m_development && hasFlag(desc.flags, CVarFlags::Development)))
    {
        return nullptr;
    }
    CVar variable;
    variable.m_name = desc.name;
    variable.m_description = desc.description;
    variable.m_type = type;
    variable.m_flags = desc.flags;
    const auto place = std::ranges::upper_bound(m_variables, variable.m_name, nameBefore, &CVar::name);
    return &*m_variables.insert(place, std::move(variable));
}

void CVarRegistry::addBool(const CVarDesc& desc, bool& value)
{
    addBool(desc, [&value] { return value; }, [&value](bool wanted) { value = wanted; });
}

void CVarRegistry::addBool(const CVarDesc& desc, std::function<bool()> read, std::function<void(bool)> write)
{
    CVar* const variable = add(desc, CVarType::Bool);
    if (variable == nullptr)
    {
        return;
    }
    variable->m_read = [read = std::move(read)]
    {
        return CVarValue(read());
    };
    variable->m_write = [write = std::move(write)](const CVarValue& value)
    {
        write(*std::get_if<bool>(&value));
    };
    variable->m_default = variable->value();
}

void CVarRegistry::addInt(const CVarDesc& desc, u32& value, u32 minimum, u32 maximum)
{
    KAY_ASSERT_MSG(minimum <= maximum, "CVarRegistry: the range of '{}' is empty", desc.name);
    CVar* const variable = add(desc, CVarType::Int);
    if (variable == nullptr)
    {
        return;
    }
    variable->m_minimum = i64{minimum};
    variable->m_maximum = i64{maximum};
    variable->m_read = [&value]
    {
        return CVarValue(i64{value});
    };
    variable->m_write = [&value](const CVarValue& wanted)
    {
        value = static_cast<u32>(*std::get_if<i64>(&wanted));
    };
    variable->m_default = variable->value();
}

void CVarRegistry::addReal(const CVarDesc& desc, f32& value, f32 minimum, f32 maximum)
{
    KAY_ASSERT_MSG(minimum <= maximum, "CVarRegistry: the range of '{}' is empty", desc.name);
    CVar* const variable = add(desc, CVarType::Real);
    if (variable == nullptr)
    {
        return;
    }
    variable->m_minimum = minimum;
    variable->m_maximum = maximum;
    variable->m_read = [&value]
    {
        return CVarValue(value);
    };
    variable->m_write = [&value](const CVarValue& wanted)
    {
        value = *std::get_if<f32>(&wanted);
    };
    variable->m_default = variable->value();
}

void CVarRegistry::addString(const CVarDesc& desc, std::string& value)
{
    CVar* const variable = add(desc, CVarType::String);
    if (variable == nullptr)
    {
        return;
    }
    variable->m_read = [&value]
    {
        return CVarValue(value);
    };
    variable->m_write = [&value](const CVarValue& wanted)
    {
        value = *std::get_if<std::string>(&wanted);
    };
    variable->m_default = variable->value();
}

void CVarRegistry::addEnum(const CVarDesc& desc, std::vector<std::string> names, std::function<usize()> read,
                           std::function<void(usize)> write)
{
    CVar* const variable = add(desc, CVarType::Enum);
    if (variable == nullptr)
    {
        return;
    }
    variable->m_enumNames = names;
    variable->m_read = [names, read = std::move(read)]
    {
        const usize index = read();
        KAY_ASSERT_MSG(index < names.size(), "CVarRegistry: value {} of an enum with {} names", index,
                       names.size());
        return CVarValue(index < names.size() ? names[index] : std::string());
    };
    variable->m_write = [names = std::move(names), write = std::move(write)](const CVarValue& value)
    {
        const auto found = std::ranges::find(names, *std::get_if<std::string>(&value));
        write(static_cast<usize>(found - names.begin()));
    };
    variable->m_default = variable->value();
}

void CVarRegistry::addCommand(const CVarDesc& desc, std::string_view usage, CommandFunction function)
{
    if (!checkName(desc.name) || (!m_development && hasFlag(desc.flags, CVarFlags::Development)))
    {
        return;
    }
    Command command;
    command.name = desc.name;
    command.description = desc.description;
    command.usage = usage;
    command.function = std::move(function);
    const auto place = std::ranges::upper_bound(m_commands, command.name, nameBefore, &Command::name);
    m_commands.insert(place, std::move(command));
}

void CVarRegistry::remove(std::string_view name)
{
    std::erase_if(m_variables, [name](const CVar& variable) { return sameName(variable.name(), name); });
    std::erase_if(m_commands, [name](const Command& command) { return sameName(command.name, name); });
}

const CVar* CVarRegistry::find(std::string_view name) const
{
    const auto found = std::ranges::find_if(m_variables, [name](const CVar& variable)
                                            { return sameName(variable.name(), name); });
    return found == m_variables.end() ? nullptr : &*found;
}

CVar* CVarRegistry::findVariable(std::string_view name)
{
    const CVar* const found = find(name);
    return found == nullptr ? nullptr : &m_variables[static_cast<usize>(found - m_variables.data())];
}

const CVarRegistry::Command* CVarRegistry::findCommand(std::string_view name) const
{
    const auto found = std::ranges::find_if(m_commands, [name](const Command& command)
                                            { return sameName(command.name, name); });
    return found == m_commands.end() ? nullptr : &*found;
}

std::vector<std::string> CVarRegistry::names() const
{
    std::vector<std::string> result;
    result.reserve(m_variables.size() + m_commands.size());
    for (const CVar& variable : m_variables)
    {
        result.push_back(variable.name());
    }
    for (const Command& command : m_commands)
    {
        result.push_back(command.name);
    }
    std::ranges::sort(result, nameBefore);
    return result;
}

CVarReply CVarRegistry::unknownName(std::string_view name) const
{
    std::string text = std::format("There is no variable or command named '{}'", name);
    std::vector<std::string> similar;
    if (!name.empty())
    {
        similar = names();
        std::erase_if(similar, [name](const std::string& candidate) { return !contains(candidate, name); });
    }
    if (similar.empty() || similar.size() > kMaxSuggestions)
    {
        text += ": list shows them all";
    }
    else
    {
        std::format_to(std::back_inserter(text), ": is it {}?", joined(similar, " or "));
    }
    return failure(std::move(text));
}

CVarReply CVarRegistry::assign(CVar& variable, const CVarValue& value)
{
    if (hasFlag(variable.flags(), CVarFlags::ReadOnly))
    {
        return readOnly(variable);
    }
    // The value the variable gets, or nothing when it is of another type.
    std::optional<CVarValue> wanted;
    bool limited = false;
    switch (variable.type())
    {
        case CVarType::Bool:
            if (std::holds_alternative<bool>(value))
            {
                wanted = value;
            }
            break;
        case CVarType::Int:
            if (const i64* const integer = std::get_if<i64>(&value))
            {
                const i64 inRange = std::clamp(*integer, *std::get_if<i64>(&variable.m_minimum),
                                               *std::get_if<i64>(&variable.m_maximum));
                limited = inRange != *integer;
                wanted = inRange;
            }
            break;
        case CVarType::Real:
        {
            const i64* const integer = std::get_if<i64>(&value);
            const f32* const real = std::get_if<f32>(&value);
            const f32 number = integer != nullptr ? static_cast<f32>(*integer)
                               : real != nullptr  ? *real
                                                  : NAN;
            if (std::isfinite(number))
            {
                const f32 inRange = std::clamp(number, *std::get_if<f32>(&variable.m_minimum),
                                               *std::get_if<f32>(&variable.m_maximum));
                limited = inRange != number;
                wanted = inRange;
            }
            break;
        }
        case CVarType::String:
            if (std::holds_alternative<std::string>(value))
            {
                wanted = value;
            }
            break;
        case CVarType::Enum:
            if (const std::string* const name = std::get_if<std::string>(&value))
            {
                const auto found =
                    std::ranges::find_if(variable.m_enumNames, [name](const std::string& candidate)
                                         { return sameName(candidate, *name); });
                if (found != variable.m_enumNames.end())
                {
                    wanted = *found;
                }
            }
            break;
    }
    if (!wanted)
    {
        return failure(
            std::format("{} takes {}, not {}", variable.name(), variable.accepted(), variable.textOf(value)));
    }
    variable.m_write(*wanted);
    std::string text = std::format("{} = {}", variable.name(), variable.textOf(variable.value()));
    if (limited)
    {
        std::format_to(std::back_inserter(text), " ({} is out of its range, from {} to {})",
                       variable.textOf(value), variable.textOf(variable.m_minimum),
                       variable.textOf(variable.m_maximum));
    }
    return success(std::move(text));
}

CVarReply CVarRegistry::setValue(std::string_view name, const CVarValue& value)
{
    CVar* const variable = findVariable(name);
    return variable == nullptr ? unknownName(name) : assign(*variable, value);
}

CVarReply CVarRegistry::setFromText(std::string_view name, std::string_view text)
{
    CVar* const variable = findVariable(name);
    if (variable == nullptr)
    {
        return findCommand(name) == nullptr ? unknownName(name)
                                            : failure(std::format("{} is a command: it has no value", name));
    }
    if (hasFlag(variable->flags(), CVarFlags::ReadOnly))
    {
        return readOnly(*variable);
    }
    std::optional<CVarValue> value;
    switch (variable->type())
    {
        case CVarType::Bool:
            value = parseBool(text);
            break;
        case CVarType::Int:
            value = parseNumber<i64>(text);
            break;
        case CVarType::Real:
            value = parseNumber<f32>(text);
            break;
        case CVarType::String:
        case CVarType::Enum:
            value = std::string(text);
            break;
    }
    if (!value)
    {
        return failure(std::format("{} takes {}, not {}", variable->name(), variable->accepted(), text));
    }
    return assign(*variable, *value);
}

CVarReply CVarRegistry::execute(std::string_view line)
{
    const Words parsed = splitWords(line);
    if (parsed.words.empty())
    {
        return success({});
    }
    if (parsed.openQuote)
    {
        return failure("A double quote is never closed");
    }
    const std::string& name = parsed.words.front();
    const std::span<const std::string> arguments = std::span(parsed.words).subspan(1);
    if (const Command* const command = findCommand(name))
    {
        if (parsed.assignment)
        {
            return failure(std::format("{} is a command: it has no value", command->name));
        }
        // A copy: the command may register or remove others.
        const CommandFunction function = command->function;
        return function(arguments);
    }
    const CVar* const variable = find(name);
    if (variable == nullptr)
    {
        return unknownName(name);
    }
    if (arguments.empty() && !parsed.assignment)
    {
        return success(std::format("{} = {} (default {})", variable->name(),
                                   variable->textOf(variable->value()),
                                   variable->textOf(variable->defaultValue())));
    }
    if (arguments.size() != 1)
    {
        return failure(std::format("{} takes one value{}", variable->name(),
                                   variable->type() == CVarType::String && !arguments.empty()
                                       ? ": put a text with blanks in double quotes"
                                       : std::format(": {}", variable->accepted())));
    }
    return setFromText(name, arguments.front());
}

CVarCompletion CVarRegistry::complete(std::string_view line) const
{
    // npos + 1 is 0: without a separator the word is the whole line.
    const usize start = line.find_last_of(" \t=") + 1;
    const std::string_view word = line.substr(start);
    const Words before = splitWords(line.substr(0, start));

    CVarCompletion completion;
    completion.line = line;
    std::vector<std::string>& candidates = completion.candidates;
    const bool firstWord = before.words.empty();
    if (firstWord)
    {
        candidates = names();
    }
    else if (before.words.size() == 1)
    {
        const Command* const command = findCommand(before.words.front());
        const CVar* const variable = find(before.words.front());
        if (command != nullptr && command->takesNames && !before.assignment)
        {
            candidates = names();
        }
        else if (variable != nullptr && variable->type() == CVarType::Bool)
        {
            candidates = {"off", "on"};
        }
        else if (variable != nullptr)
        {
            candidates.assign(variable->enumNames().begin(), variable->enumNames().end());
            std::ranges::sort(candidates, nameBefore);
        }
    }
    std::erase_if(candidates, [word](const std::string& candidate) { return !startsWith(candidate, word); });
    if (candidates.empty())
    {
        return completion;
    }

    // As far as they all agree: at least the word itself, now with the letters of the names.
    std::string_view shared = candidates.front();
    for (const std::string& candidate : candidates)
    {
        const auto [end, other] = std::ranges::mismatch(shared, candidate, sameLetter);
        shared = shared.substr(0, static_cast<usize>(end - shared.begin()));
    }
    completion.line =
        std::format("{}{}{}", line.substr(0, start), shared, firstWord && candidates.size() == 1 ? " " : "");
    return completion;
}

CVarReply CVarRegistry::help(std::span<const std::string> arguments) const
{
    if (arguments.empty())
    {
        return success(
            "NAME shows a variable, NAME VALUE changes it. list [TEXT] shows the variables and the "
            "commands,\nhelp NAME explains one, reset NAME gives a variable its default value again.");
    }
    if (arguments.size() > 1)
    {
        return failure("help takes one name");
    }
    const std::string& name = arguments.front();
    if (const Command* const command = findCommand(name))
    {
        return success(std::format("{}{}{}\n  {}", command->name, command->usage.empty() ? "" : " ",
                                   command->usage, command->description));
    }
    const CVar* const variable = find(name);
    if (variable == nullptr)
    {
        return unknownName(name);
    }
    return success(std::format("{} = {}\n  {}\n  Takes {}; default {}{}", variable->name(),
                               variable->textOf(variable->value()), variable->description(),
                               variable->accepted(), variable->textOf(variable->defaultValue()),
                               flagsText(variable->flags())));
}

CVarReply CVarRegistry::list(std::span<const std::string> arguments) const
{
    if (arguments.size() > 1)
    {
        return failure("list takes one text");
    }
    const std::string_view filter = arguments.empty() ? std::string_view() : arguments.front();
    // One line each, "name = value" or "command USAGE", with the descriptions in a column.
    struct Entry
    {
        std::string text;
        std::string_view description;
    };
    std::vector<Entry> entries;
    for (const CVar& variable : m_variables)
    {
        if (contains(variable.name(), filter))
        {
            entries.push_back({std::format("{} = {}", variable.name(), variable.textOf(variable.value())),
                               variable.description()});
        }
    }
    const usize variableCount = entries.size();
    for (const Command& command : m_commands)
    {
        if (contains(command.name, filter))
        {
            entries.push_back(
                {std::format("{}{}{}", command.name, command.usage.empty() ? "" : " ", command.usage),
                 command.description});
        }
    }
    if (entries.empty())
    {
        return failure(std::format("No variable or command has '{}' in its name", filter));
    }
    const usize width =
        std::ranges::max(entries, {}, [](const Entry& entry) { return entry.text.size(); }).text.size();
    std::string text;
    for (const Entry& entry : entries)
    {
        std::format_to(std::back_inserter(text), "{:<{}}  {}\n", entry.text, width, entry.description);
    }
    text += std::format("{}, {}", counted(variableCount, "variable"),
                        counted(entries.size() - variableCount, "command"));
    return success(std::move(text));
}

CVarReply CVarRegistry::setDefault(std::string_view name, std::string_view text)
{
    const CVar* const found = find(name);
    if (found == nullptr)
    {
        return unknownName(name);
    }
    // Written and read back: the variable itself says what it makes of the text, its range included.
    const CVarValue before = found->value();
    const bool follows = before == found->defaultValue();
    CVarReply reply = setFromText(name, text);
    if (!reply.succeeded)
    {
        return reply;
    }
    CVar* const variable = findVariable(name);
    variable->m_default = variable->value();
    if (!follows)
    {
        variable->m_write(before);
    }
    return success(
        std::format("{} is {} by default", variable->name(), variable->textOf(variable->defaultValue())));
}

CVarReply CVarRegistry::reset(std::span<const std::string> arguments)
{
    if (arguments.size() != 1)
    {
        return failure("reset takes the name of a variable");
    }
    CVar* const variable = findVariable(arguments.front());
    if (variable == nullptr)
    {
        return findCommand(arguments.front()) == nullptr
                   ? unknownName(arguments.front())
                   : failure(std::format("{} is a command: it has no value", arguments.front()));
    }
    return assign(*variable, variable->defaultValue());
}
} // namespace kay

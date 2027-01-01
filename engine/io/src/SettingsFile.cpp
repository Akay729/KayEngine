// SPDX-License-Identifier: MIT
#include "kay/io/SettingsFile.h"

#include <format>
#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "kay/core/Log.h"
#include "kay/core/Reflection.h"
#include "kay/io/Json.h"
#include "kay/io/Serialize.h"

namespace kay::io
{
namespace
{

// The whole file.
struct SavedSettings
{
    u32 program = 1; // SettingsFileDesc::version
    std::vector<SavedVariable> variables;
};

} // namespace

KAY_DESCRIBED(SavedVariable);
KAY_REFLECT(SavedVariable, "io.SavedVariable", 1, KAY_FIELD(name), KAY_FIELD(value))

namespace
{

KAY_REFLECT(SavedSettings, "io.SavedSettings", 2, KAY_FIELD(program, .min = 1.0), KAY_FIELD(variables))

// The value of a variable in a file of the first version, as one types it; nullopt for what no variable can
// be.
[[nodiscard]] std::optional<std::string> typedValue(const Json& json)
{
    switch (json.type())
    {
        case JsonType::Bool:
            return *json.toBool() ? "on" : "off";
        case JsonType::Integer:
            return std::to_string(*json.toInteger());
        case JsonType::Real:
            return std::format("{}", static_cast<f32>(*json.toReal()));
        case JsonType::String:
            return *json.string();
        case JsonType::Null:
        case JsonType::Array:
        case JsonType::Object:
            break;
    }
    return std::nullopt;
}

// The first version, before the files said what they are: { "version": 1, "variables": { "r.vsync": false }
// }, "version" being that of the program.
[[nodiscard]] bool fromFirstVersion(Json& file)
{
    const Json* const program = file.find("version");
    const Json* const variables = file.find("variables");
    if (program == nullptr || variables == nullptr || !variables->isObject())
    {
        return false;
    }
    Json list = Json::array();
    for (const JsonMember& member : variables->members())
    {
        const std::optional<std::string> value = typedValue(member.value);
        if (!value)
        {
            logWarn("Settings: '{}' is ignored: it cannot be {}", member.name, toString(member.value.type()));
            continue;
        }
        Json variable = Json::object();
        variable.set("name", member.name);
        variable.set("value", *value);
        list.append(std::move(variable));
    }
    file.set("program", *program);
    file.remove("version");
    file.set("variables", std::move(list));
    return true;
}

// The value of a variable as SavedVariable has it.
[[nodiscard]] std::string savedText(const CVar& variable)
{
    const CVarValue value = variable.value();
    const std::string* const text = std::get_if<std::string>(&value);
    return text != nullptr ? *text : variable.textOf(value);
}

[[nodiscard]] std::optional<SavedSettings> readSettings(const std::string& text, std::string_view path)
{
    std::optional<Json> file = Json::parse(text, path);
    if (!file)
    {
        return std::nullopt; // logged
    }
    if (file->isObject() && file->find("$type") == nullptr)
    {
        file->set("$type", typeOf<SavedSettings>().name);
        file->set("$version", 1);
    }
    Migrations migrations;
    migrations.add(typeOf<SavedSettings>(), 1, fromFirstVersion);
    return fromJson<SavedSettings>(*file, path, {.migrations = &migrations, .failures = LogLevel::Warn});
}

} // namespace

SettingsFile::SettingsFile(const FileSystem& files, CVarRegistry& variables, SettingsFileDesc desc)
    : m_files(files), m_variables(variables), m_desc(std::move(desc))
{
    ignoreChanges();
}

void SettingsFile::load()
{
    if (!m_files.info(m_desc.path))
    {
        logInfo("Settings: the defaults, {} is not there yet", m_desc.path);
        ignoreChanges();
        return;
    }
    const std::optional<std::string> text = m_files.readText(m_desc.path);
    if (!text)
    {
        ignoreChanges(); // readText has logged why
        return;
    }
    std::optional<SavedSettings> file = readSettings(*text, m_desc.path);
    if (!file)
    {
        logWarn("Settings: {} is damaged, the defaults take its place", m_desc.path);
        ignoreChanges();
        m_unsaved = keepAsBad(*text); // save writes a good one, unless this is the only copy
        return;
    }
    if (file->program > m_desc.version)
    {
        logWarn("Settings: {} comes from a newer version of the program ({}, this one reads up to {}), the "
                "defaults take its place",
                m_desc.path, file->program, m_desc.version);
        keepAsBad(*text);
        ignoreChanges();
        return;
    }
    const bool older = file->program < m_desc.version;
    if (older && m_desc.upgrade)
    {
        m_desc.upgrade(file->variables, file->program);
    }

    m_saved.clear();
    for (const SavedVariable& saved : file->variables)
    {
        const CVar* const variable = m_variables.find(saved.name);
        if (variable == nullptr || !hasFlag(variable->flags(), CVarFlags::Saved))
        {
            logWarn("Settings: '{}' in {} is not a variable to remember, ignored", saved.name, m_desc.path);
            continue;
        }
        const CVarReply reply = m_variables.setFromText(saved.name, saved.value);
        if (!reply.succeeded)
        {
            logWarn("Settings: '{}' in {} is ignored: {}", saved.name, m_desc.path, reply.text);
            continue;
        }
        // As the variable has it: a number out of its range has changed.
        m_saved.insert_or_assign(variable->name(), savedText(*variable));
    }
    logInfo("Settings: {} from {}", m_saved.size(), m_desc.path);
    ignoreChanges();
    m_unsaved = older;
}

void SettingsFile::ignoreChanges()
{
    m_seen.clear();
    for (const CVar& variable : m_variables.variables())
    {
        if (hasFlag(variable.flags(), CVarFlags::Saved))
        {
            m_seen.emplace(variable.name(), variable.value());
        }
    }
}

bool SettingsFile::collectChanges()
{
    bool changed = false;
    for (const CVar& variable : m_variables.variables())
    {
        if (!hasFlag(variable.flags(), CVarFlags::Saved))
        {
            continue;
        }
        CVarValue value = variable.value();
        // A variable registered after the last look has not been changed by anyone.
        const auto [seen, added] = m_seen.try_emplace(variable.name(), value);
        if (added || seen->second == value)
        {
            continue;
        }
        if (value == variable.defaultValue())
        {
            m_saved.erase(variable.name());
        }
        else
        {
            m_saved.insert_or_assign(variable.name(), savedText(variable));
        }
        seen->second = std::move(value);
        changed = true;
    }
    m_unsaved = m_unsaved || changed;
    return changed;
}

void SettingsFile::update(u64 nowNanoseconds)
{
    if (nowNanoseconds - m_checkedAt < kCheckIntervalNs)
    {
        return;
    }
    m_checkedAt = nowNanoseconds;
    if (collectChanges())
    {
        m_waiting = true;
        m_changedAt = nowNanoseconds;
    }
    if (m_waiting && nowNanoseconds - m_changedAt >= kSaveDelayNs)
    {
        // Once for each change: a disk that is full now is tried again at the next one, or by save.
        m_waiting = false;
        write();
    }
}

bool SettingsFile::save()
{
    collectChanges();
    m_waiting = false;
    return !m_unsaved || write();
}

bool SettingsFile::write()
{
    SavedSettings file;
    file.program = m_desc.version;
    for (const auto& [name, value] : m_saved)
    {
        file.variables.push_back({name, value});
    }
    const std::optional<std::string> text = toJson(file).toText();
    if (!text || !m_files.writeTextAtomic(m_desc.path, *text))
    {
        return false; // logged
    }
    m_unsaved = false;
    logDebug("Settings: {} written to {}", m_saved.size(), m_desc.path);
    return true;
}

bool SettingsFile::keepAsBad(const std::string& text) const
{
    const std::string copy = m_desc.path + ".bad";
    if (!m_files.writeTextAtomic(copy, text))
    {
        return false; // logged
    }
    logWarn("Settings: the file as it was is kept in {}", copy);
    return true;
}

} // namespace kay::io

// SPDX-License-Identifier: MIT
#include "kay/io/SettingsFile.h"

#include <format>
#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "kay/core/Log.h"

namespace kay::io
{
namespace
{

// The value of a variable of type `type` that `json` stands for; nullopt for what no variable can hold.
[[nodiscard]] std::optional<CVarValue> toCVarValue(const Json& json, CVarType type)
{
    // The names of an Enum can be numbers ("2", "4", "8"): whoever writes the file by hand may leave out the
    // quotes.
    if (type == CVarType::Enum && json.type() == JsonType::Integer)
    {
        return CVarValue(std::to_string(*json.toInteger()));
    }
    switch (json.type())
    {
        case JsonType::Bool:
            return CVarValue(*json.toBool());
        case JsonType::Integer:
            return CVarValue(*json.toInteger());
        case JsonType::Real:
            return CVarValue(static_cast<f32>(*json.toReal()));
        case JsonType::String:
            return CVarValue(*json.string());
        case JsonType::Null:
        case JsonType::Array:
        case JsonType::Object:
            break;
    }
    return std::nullopt;
}

[[nodiscard]] Json toJson(const CVarValue& value)
{
    return std::visit([](const auto& held) { return Json(held); }, value);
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
    std::optional<Json> file = Json::parse(*text, m_desc.path);
    const Json* const version = file ? file->find("version") : nullptr;
    Json* const variables = file ? file->find("variables") : nullptr;
    const i64 number = version != nullptr ? version->toInteger().value_or(0) : 0;
    if (number < 1 || variables == nullptr || !variables->isObject())
    {
        logWarn("Settings: {} is damaged, the defaults take its place", m_desc.path);
        ignoreChanges();
        m_unsaved = keepAsBad(*text); // save writes a good one, unless this is the only copy
        return;
    }
    if (number > static_cast<i64>(m_desc.version))
    {
        logWarn("Settings: {} comes from a newer version of the program ({}, this one reads up to {}), the "
                "defaults take its place",
                m_desc.path, number, m_desc.version);
        keepAsBad(*text);
        ignoreChanges();
        return;
    }
    const bool older = number < static_cast<i64>(m_desc.version);
    if (older && m_desc.upgrade)
    {
        m_desc.upgrade(*variables, static_cast<u32>(number));
    }

    m_saved = Json::object();
    for (const JsonMember& member : variables->members())
    {
        const CVar* const variable = m_variables.find(member.name);
        if (variable == nullptr || !hasFlag(variable->flags(), CVarFlags::Saved))
        {
            logWarn("Settings: '{}' in {} is not a variable to remember, ignored", member.name, m_desc.path);
            continue;
        }
        const std::optional<CVarValue> value = toCVarValue(member.value, variable->type());
        const CVarReply reply =
            value ? m_variables.setValue(member.name, *value)
                  : CVarReply{false, std::format("it cannot be {}", toString(member.value.type()))};
        if (!reply.succeeded)
        {
            logWarn("Settings: '{}' in {} is ignored: {}", member.name, m_desc.path, reply.text);
            continue;
        }
        // As the variable has it: a number out of its range has changed.
        m_saved.set(variable->name(), toJson(variable->value()));
    }
    logInfo("Settings: {} from {}", m_saved.members().size(), m_desc.path);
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
            m_saved.remove(variable.name());
        }
        else
        {
            m_saved.set(variable.name(), toJson(value));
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
    Json file = Json::object();
    file.set("version", m_desc.version);
    file.set("variables", m_saved);
    const std::optional<std::string> text = file.toText();
    if (!text || !m_files.writeTextAtomic(m_desc.path, *text))
    {
        return false; // logged
    }
    m_unsaved = false;
    logDebug("Settings: {} written to {}", m_saved.members().size(), m_desc.path);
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

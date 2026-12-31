// SPDX-License-Identifier: MIT
#include "kay/game/BindingsFile.h"

#include <algorithm>
#include <format>
#include <span>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/io/Json.h"

namespace kay::game
{
namespace
{

using io::Json;
using io::JsonMember;

// The bindings in `list`, the value of an action of `type`; nullopt when one is wrong, and `error` says why.
[[nodiscard]] std::optional<std::vector<InputBinding>> parseBindings(const Json& list, ActionType type,
                                                                     std::string& error)
{
    if (!list.isArray())
    {
        error = std::format("it is {}, not a list of bindings", toString(list.type()));
        return std::nullopt;
    }
    if (list.elements().size() > ActionMap::kMaxBindings)
    {
        error =
            std::format("it has {} bindings, more than {}", list.elements().size(), ActionMap::kMaxBindings);
        return std::nullopt;
    }
    std::vector<InputBinding> bindings;
    for (const Json& element : list.elements())
    {
        const std::string* const text = element.string();
        if (text == nullptr)
        {
            error = std::format("a binding is {}, not a string", toString(element.type()));
            return std::nullopt;
        }
        const std::optional<InputBinding> binding = parseInputBinding(*text, type, error);
        if (!binding)
        {
            return std::nullopt;
        }
        bindings.push_back(*binding);
    }
    return bindings;
}

} // namespace

BindingsFile::BindingsFile(const io::FileSystem& files, ActionMap& actions, BindingsFileDesc desc)
    : m_files(files), m_actions(actions), m_desc(std::move(desc))
{
}

bool BindingsFile::load()
{
    const std::optional<std::string> text = m_files.readText(m_desc.defaults);
    Bindings bindings;
    if (!text)
    {
        return false; // readText has logged why
    }
    bool complete = read(*text, m_desc.defaults, false, bindings) == Reading::Complete;
    if (bindings.empty())
    {
        return false;
    }
    m_defaults.clear();
    for (u32 i = 0; i < m_actions.actionCount(); ++i)
    {
        const ActionId action{i};
        if (!bindings[i])
        {
            logError("Input: {} has no bindings for '{}'", m_desc.defaults, m_actions.name(action));
            complete = false;
        }
        m_defaults.push_back(std::move(bindings[i]).value_or(std::vector<InputBinding>{}));
        m_actions.setBindings(action, m_defaults.back());
    }
    if (complete && !m_desc.user.empty())
    {
        loadUser();
    }
    return complete;
}

void BindingsFile::setBindings(ActionId action, std::vector<InputBinding> bindings)
{
    m_actions.setBindings(action, std::move(bindings));
    save();
}

void BindingsFile::reset(ActionId action)
{
    KAY_ASSERT_MSG(static_cast<usize>(action) < m_defaults.size(), "the bindings are not loaded");
    setBindings(action, m_defaults[static_cast<usize>(action)]);
}

void BindingsFile::resetAll()
{
    for (u32 i = 0; i < m_defaults.size(); ++i)
    {
        m_actions.setBindings(ActionId{i}, m_defaults[i]);
    }
    save();
}

bool BindingsFile::isChanged(ActionId action) const
{
    return static_cast<usize>(action) < m_defaults.size() &&
           !std::ranges::equal(m_actions.bindings(action), m_defaults[static_cast<usize>(action)]);
}

BindingsFile::Reading BindingsFile::read(const std::string& text, const std::string& path, bool isUser,
                                         Bindings& bindings) const
{
    const auto report = [isUser](const std::string& message)
    {
        logMessage(isUser ? LogLevel::Warn : LogLevel::Error, "Input: " + message);
    };
    const std::optional<Json> file = Json::parse(text, path);
    if (!file)
    {
        return Reading::Failed; // parse has logged why
    }
    const Json* const version = file->find("version");
    const i64 number = version != nullptr ? version->toInteger().value_or(0) : 0;
    const Json* const contexts = file->find("contexts");
    if (number < 1 || contexts == nullptr || !contexts->isObject())
    {
        report(std::format("{} has no \"version\" or no \"contexts\"", path));
        return Reading::Failed;
    }
    if (number > static_cast<i64>(kVersion))
    {
        report(std::format("{} is of version {}, and this program reads up to {}", path, number, kVersion));
        return Reading::Failed;
    }

    Reading reading = Reading::Complete;
    bindings.resize(m_actions.actionCount());
    for (const JsonMember& context : contexts->members())
    {
        if (!m_actions.findContext(context.name) || !context.value.isObject())
        {
            report(std::format("in {}, '{}' is not a context with its actions", path, context.name));
            reading = Reading::WithFaults;
            continue;
        }
        for (const JsonMember& member : context.value.members())
        {
            const std::string name = std::format("{}.{}", context.name, member.name);
            const std::optional<ActionId> action = m_actions.findAction(name);
            if (!action)
            {
                report(std::format("in {}, there is no action '{}'", path, name));
                reading = Reading::WithFaults;
                continue;
            }
            std::string error;
            std::optional<std::vector<InputBinding>> parsed =
                parseBindings(member.value, m_actions.type(*action), error);
            if (!parsed)
            {
                report(std::format("in {}, '{}' is not good: {}", path, name, error));
                reading = Reading::WithFaults;
                continue;
            }
            bindings[static_cast<usize>(*action)] = std::move(parsed);
        }
    }
    return reading;
}

void BindingsFile::loadUser()
{
    if (!m_files.info(m_desc.user))
    {
        return; // nothing has been changed yet
    }
    const std::optional<std::string> text = m_files.readText(m_desc.user);
    if (!text)
    {
        return; // readText has logged why
    }
    Bindings bindings;
    if (read(*text, m_desc.user, true, bindings) == Reading::Failed)
    {
        const std::string copy = m_desc.user + ".bad";
        if (m_files.writeTextAtomic(copy, *text))
        {
            logWarn("Input: the default bindings take the place of {}, which is kept in {}", m_desc.user,
                    copy);
        }
        return;
    }
    u32 changed = 0;
    for (u32 i = 0; i < bindings.size(); ++i)
    {
        if (bindings[i])
        {
            m_actions.setBindings(ActionId{i}, std::move(*bindings[i]));
            ++changed;
        }
    }
    logInfo("Input: the bindings of {} actions from {}", changed, m_desc.user);
}

void BindingsFile::save() const
{
    if (m_desc.user.empty())
    {
        return;
    }
    Json contexts = Json::object();
    for (u32 i = 0; i < m_actions.actionCount(); ++i)
    {
        const ActionId action{i};
        if (!isChanged(action))
        {
            continue;
        }
        Json list = Json::array();
        for (const InputBinding& binding : m_actions.bindings(action))
        {
            list.append(toString(binding));
        }
        const std::string& context = m_actions.name(m_actions.context(action));
        if (contexts.find(context) == nullptr)
        {
            contexts.set(context, Json::object());
        }
        contexts.find(context)->set(std::string_view(m_actions.name(action)).substr(context.size() + 1),
                                    std::move(list));
    }
    Json file = Json::object();
    file.set("version", kVersion);
    file.set("contexts", std::move(contexts));
    const std::optional<std::string> text = file.toText();
    if (text && m_files.writeTextAtomic(m_desc.user, *text))
    {
        logDebug("Input: {} written", m_desc.user);
    }
}

} // namespace kay::game

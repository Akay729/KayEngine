// SPDX-License-Identifier: MIT
#include "Multiplayer.h"

#include <algorithm>
#include <format>
#include <utility>

#include <imgui.h>

#include "SharedGame.h"
#include "kay/core/Log.h"

namespace kay::sandbox
{

void Multiplayer::start(Desc desc)
{
    m_desc = std::move(desc);
    m_library = m_desc.library;
    playAlone();
}

void Multiplayer::registerCVars(CVarRegistry& registry)
{
    registry.addString(
        {"net.playerName", "The name that the others see, from the next session on", CVarFlags::Saved},
        m_playerName);
    const auto add = [&registry](const char* name, const char* description, f32& value, f32 maximum)
    {
        registry.addReal({name, description, CVarFlags::Development}, value, 0.0f, maximum);
    };
    add("net.simulated.delay", "Milliseconds that every packet waits, going and coming",
        m_conditions.delayMilliseconds, 1000.0f);
    add("net.simulated.jitter", "Milliseconds that some packets wait more, or less",
        m_conditions.jitterMilliseconds, 500.0f);
    add("net.simulated.loss", "The part of the packets that is lost, from 0 to 1", m_conditions.loss, 1.0f);
    add("net.simulated.reordered", "The part of the packets that arrives after later ones, from 0 to 1",
        m_conditions.reordered, 1.0f);
}

std::unique_ptr<net::Session> Multiplayer::makeSession(bool onNetwork)
{
    if (onNetwork && m_library == nullptr)
    {
        m_ownLibrary = net::NetworkLibrary::create();
        m_library = m_ownLibrary.get();
        if (m_library == nullptr)
        {
            return nullptr; // already logged why
        }
    }
    net::SessionDesc desc;
    desc.version = m_desc.version;
    desc.contentHash = m_desc.contentHash;
    desc.players = {m_playerName};
    return std::make_unique<net::Session>(
        onNetwork ? m_library->createTransport() : m_alone.createTransport(), std::move(desc));
}

void Multiplayer::playAlone()
{
    m_joinFirst = false;
    m_announcer.reset();
    std::unique_ptr<net::Session> session = makeSession(false);
    session->host();
    replaceSession(std::move(session));
}

void Multiplayer::replaceSession(std::unique_ptr<net::Session> session)
{
    if (m_desc.game != nullptr)
    {
        m_desc.game->end();
    }
    m_session = std::move(session);
    if (m_desc.game != nullptr && m_session->isHost())
    {
        m_desc.game->begin(*m_session);
    }
}

bool Multiplayer::host(u16 port)
{
    m_message.clear();
    playAlone();
    std::unique_ptr<net::Session> session = makeSession(true);
    if (session == nullptr)
    {
        return false;
    }
    session->host();
    if (!session->open(net::Address::everyNetwork(port)))
    {
        m_message = std::format("Port {} is taken by another program", port);
        return false; // already logged
    }
    replaceSession(std::move(session));
    // Without it who knows the address enters all the same.
    m_announcer = net::LocalGameAnnouncer::start(m_desc.localGamesPort);
    logInfo("The session is open at port {}", m_session->address().port());
    return true;
}

bool Multiplayer::join(std::string_view address)
{
    m_message.clear();
    if (address == kAnyLocalGame)
    {
        playAlone();
        m_joinFirst = startSearch();
        if (m_joinFirst)
        {
            logInfo("Looking for a game on the local network");
        }
        return m_joinFirst;
    }
    const std::optional<net::Address> parsed = net::Address::parse(address);
    if (!parsed)
    {
        m_message = std::format("'{}' is not an address", address);
        logError("{}: an address is like 192.168.1.7 or 192.168.1.7:{}", m_message, net::kDefaultPort);
        return false;
    }
    return enter(*parsed);
}

bool Multiplayer::enter(const net::Address& address)
{
    m_message.clear();
    playAlone();
    std::unique_ptr<net::Session> session = makeSession(true);
    if (session == nullptr || !session->join(address))
    {
        m_message = "This computer has no network";
        return false;
    }
    logInfo("Entering the session at {}", address.text());
    replaceSession(std::move(session));
    return true;
}

bool Multiplayer::startSearch()
{
    if (!m_search)
    {
        m_search = net::LocalGameSearch::start(m_desc.localGamesPort);
    }
    return m_search.has_value();
}

bool Multiplayer::canEnter(const net::GameInfo& info) const
{
    return info.version == m_desc.version && info.contentHash == m_desc.contentHash &&
           info.players < info.maxPlayers;
}

void Multiplayer::applyConditions()
{
    if (m_library != nullptr && m_applied != m_conditions)
    {
        m_library->setConditions(m_conditions);
        m_applied = m_conditions;
    }
}

void Multiplayer::update(f64 seconds)
{
    applyConditions();
    m_session->update(seconds);
    bool anyChange = false;
    while (const net::SessionEvent* const event = m_session->next())
    {
        if (event->kind == net::SessionEvent::Kind::Ended)
        {
            m_message = std::string(net::toString(event->reason));
            if (!event->text.empty())
            {
                m_message += std::format(": {}", event->text);
            }
            playAlone();
            break; // the event was of the session that is no more
        }
        if (m_desc.game != nullptr)
        {
            if (event->kind == net::SessionEvent::Kind::Joined)
            {
                m_desc.game->begin(*m_session);
            }
            m_desc.game->take(*event);
        }
        anyChange |= event->kind == net::SessionEvent::Kind::PlayerEntered ||
                     event->kind == net::SessionEvent::Kind::PlayerLeft;
    }
    if (anyChange && (m_session->isOpen() || !m_session->isHost()))
    {
        std::string names;
        for (const net::Player& player : m_session->players())
        {
            names += std::format("{}{} {}", names.empty() ? "" : ", ", player.slot + 1, player.name);
        }
        logInfo("Players: {}", names);
    }

    if (m_announcer && m_session->isOpen())
    {
        net::GameInfo info;
        info.session = m_session->id();
        info.port = m_session->address().port();
        info.name = m_session->players().front().name;
        info.details = m_desc.place;
        info.version = m_desc.version;
        info.contentHash = m_desc.contentHash;
        info.players = static_cast<u32>(m_session->players().size());
        info.maxPlayers = m_session->maxPlayers();
        m_announcer->update(info);
    }
    if (!m_joinFirst && !std::exchange(m_sectionShown, false))
    {
        m_search.reset(); // nobody looks at the list
    }
    if (m_search)
    {
        m_search->update();
        const auto games = m_search->games();
        const auto first =
            std::ranges::find_if(games, [this](const auto& game) { return canEnter(game.info); });
        if (m_joinFirst && first != games.end())
        {
            enter(first->address);
        }
    }
}

void Multiplayer::send(f64 seconds)
{
    if (m_desc.game != nullptr)
    {
        m_desc.game->update(seconds);
    }
    m_session->flush();
}

void Multiplayer::drawPanelSection()
{
    if (!ImGui::CollapsingHeader("Network"))
    {
        return;
    }
    if (!m_message.empty())
    {
        ImGui::TextWrapped("%s", m_message.c_str());
    }
    if (isJoining())
    {
        ImGui::TextUnformatted(m_joinFirst ? "Looking for a game on the local network..."
                                           : "Waiting for the answer of the host...");
        if (ImGui::Button("Give up"))
        {
            playAlone();
        }
    }
    else if (m_session->isOpen())
    {
        ImGui::Text("Others can enter at port %u", static_cast<u32>(m_session->address().port()));
        ImGui::SetItemTooltip(
            "From the local network they find it by themselves. From the internet they need "
            "the address of this house, and the router must send here this port, UDP.");
        if (ImGui::Button("Close the session"))
        {
            playAlone();
        }
    }
    else if (!m_session->isHost())
    {
        ImGui::Text("Guest: %.0f ms from the host",
                    static_cast<f64>(m_session->pingMilliseconds(m_session->localPeer())));
        if (ImGui::Button("Leave"))
        {
            playAlone();
        }
    }
    else
    {
        drawWaysIn();
    }
    if (m_session->isOpen() || !m_session->isHost())
    {
        drawPlayers();
        if (m_desc.game != nullptr)
        {
            m_desc.game->drawPanelLines();
        }
    }
    drawConditions();
}

void Multiplayer::drawWaysIn()
{
    m_sectionShown = true;
    startSearch();

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
    if (!ImGui::IsAnyItemActive())
    {
        m_nameText.fill('\0');
        m_playerName.copy(m_nameText.data(), m_nameText.size() - 1);
    }
    if (ImGui::InputText("Your name", m_nameText.data(), m_nameText.size()))
    {
        m_playerName = m_nameText.data();
    }
    if (ImGui::Button("Host a session"))
    {
        host(m_desc.port);
        return;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
    ImGui::InputTextWithHint("##address", "192.168.1.7", m_addressText.data(), m_addressText.size());
    ImGui::SameLine();
    if (ImGui::Button("Enter"))
    {
        join(m_addressText.data());
        return;
    }

    if (!m_search || m_search->games().empty())
    {
        ImGui::TextDisabled("No games on the local network");
        return;
    }
    std::optional<net::Address> chosen;
    for (const net::LocalGameSearch::Game& game : m_search->games())
    {
        const net::GameInfo& info = game.info;
        ImGui::PushID(static_cast<int>(info.session.low));
        ImGui::BeginDisabled(!canEnter(info));
        if (ImGui::SmallButton("Enter"))
        {
            chosen = game.address;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Text("%s: %s, %u of %u, %.0f ms", info.name.c_str(), info.details.c_str(), info.players,
                    info.maxPlayers, static_cast<f64>(game.pingMilliseconds));
        if (info.version != m_desc.version)
        {
            ImGui::SetItemTooltip("It is another version: %s", info.version.c_str());
        }
        else if (info.contentHash != m_desc.contentHash)
        {
            ImGui::SetItemTooltip("It has another scene, or other files");
        }
        else
        {
            ImGui::SetItemTooltip("%s", game.address.text().c_str());
        }
        ImGui::PopID();
    }
    if (chosen)
    {
        enter(*chosen);
    }
}

void Multiplayer::drawPlayers()
{
    if (!ImGui::BeginTable("Players", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
        return;
    }
    for (const char* const title : {"Player", "Ping", "Lost", "KiB/s", ""})
    {
        ImGui::TableSetupColumn(title);
    }
    ImGui::TableHeadersRow();
    net::PeerId toRemove = net::PeerId::None;
    for (const net::Player& player : m_session->players())
    {
        ImGui::PushID(static_cast<int>(player.id));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const bool isHere = player.peer == m_session->localPeer();
        ImGui::Text("%u %s%s", player.slot + 1u, player.name.c_str(),
                    isHere                             ? " (you)"
                    : player.peer == net::PeerId::Host ? " (host)"
                                                       : "");
        ImGui::TableNextColumn();
        if (player.peer != net::PeerId::Host)
        {
            ImGui::Text("%.0f ms", static_cast<f64>(m_session->pingMilliseconds(player.peer)));
        }
        // Of the connections of this computer: those of the others are between them and the host.
        const std::optional<net::ConnectionStatistics> measured = m_session->statistics(player.peer);
        ImGui::TableNextColumn();
        if (measured)
        {
            ImGui::Text("%.0f%%", static_cast<f64>(measured->loss * 100.0f));
        }
        ImGui::TableNextColumn();
        if (measured)
        {
            ImGui::Text("%.1f",
                        static_cast<f64>((measured->sentBytesPerSecond + measured->receivedBytesPerSecond) /
                                         1024.0f));
            ImGui::SetItemTooltip("Out %.1f, in %.1f",
                                  static_cast<f64>(measured->sentBytesPerSecond / 1024.0f),
                                  static_cast<f64>(measured->receivedBytesPerSecond / 1024.0f));
        }
        ImGui::TableNextColumn();
        if (m_session->isHost() && !isHere && ImGui::SmallButton("Put out"))
        {
            toRemove = player.peer;
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
    if (toRemove != net::PeerId::None)
    {
        m_session->remove(toRemove);
    }
}

void Multiplayer::drawConditions()
{
    if (!ImGui::TreeNode("Simulate a bad network"))
    {
        return;
    }
    ImGui::SliderFloat("Delay", &m_conditions.delayMilliseconds, 0.0f, 300.0f, "%.0f ms");
    ImGui::SliderFloat("Jitter", &m_conditions.jitterMilliseconds, 0.0f, 100.0f, "%.0f ms");
    f32 loss = m_conditions.loss * 100.0f;
    if (ImGui::SliderFloat("Lost", &loss, 0.0f, 50.0f, "%.0f%%"))
    {
        m_conditions.loss = loss / 100.0f;
    }
    f32 reordered = m_conditions.reordered * 100.0f;
    if (ImGui::SliderFloat("Out of order", &reordered, 0.0f, 50.0f, "%.0f%%"))
    {
        m_conditions.reordered = reordered / 100.0f;
    }
    if (ImGui::Button("As it is"))
    {
        m_conditions = {};
    }
    ImGui::TreePop();
}

} // namespace kay::sandbox

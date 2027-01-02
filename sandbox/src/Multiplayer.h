// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "kay/core/CVar.h"
#include "kay/core/Types.h"
#include "kay/net/LocalGames.h"
#include "kay/net/MemoryNetwork.h"
#include "kay/net/NetworkLibrary.h"
#include "kay/net/Session.h"

namespace kay::sandbox
{

class SharedGame;

// The session of the sandbox, and the ways to share it: who starts it plays alone, until the section
// "Network" of the panel, --host or --join say otherwise.
class Multiplayer
{
public:
    struct Desc
    {
        std::string version; // who has the same can enter, with the same `contentHash`
        u64 contentHash = 0;
        std::string place; // what is played: "room"
        // Those that the panel uses, and others for the tests.
        u16 port = net::kDefaultPort;
        u16 localGamesPort = net::kLocalGamesPort;
        // What is played, told of each session; nobody without it. It must outlive the last update.
        SharedGame* game = nullptr;
        // The one of the program, when it has it: otherwise one is made the first time that others matter.
        net::NetworkLibrary* library = nullptr;
    };

    // net.playerName, which is remembered, and net.simulated.delay, net.simulated.jitter, net.simulated.loss
    // and net.simulated.reordered, which make the network worse than it is. This must outlive the registry.
    void registerCVars(CVarRegistry& registry);

    // First of all, once the scene is known: the player is alone.
    void start(Desc desc);

    // Starts a session that others can enter, from the local network too. false, logged, when it cannot: then
    // the player is alone. Port 0 is one that the system chooses.
    bool host(u16 port = net::kDefaultPort);
    // Enters the session at `address`, as Address::parse reads it, or the first one found on the local
    // network for kAnyLocalGame. false, logged, when it is not an address.
    bool join(std::string_view address);
    static constexpr std::string_view kAnyLocalGame = "lan";
    // Alone again, in a session of its own.
    void playAlone();

    // Once a frame, before the steps of the game: takes in what has arrived. `seconds` is the time since the
    // last one.
    void update(f64 seconds);
    // Once a frame, after the steps of the game: what the others must know leaves.
    void send(f64 seconds);

    // The section "Network" of the panel, in the current ImGui window.
    void drawPanelSection();

    [[nodiscard]] const net::Session& session() const { return *m_session; }
    // True while it looks for a game to enter, or waits for the answer of its host.
    [[nodiscard]] bool isJoining() const
    {
        return m_joinFirst || m_session->state() == net::Session::State::Joining;
    }
    // Why the player is alone again, for the panel: empty when it is a choice.
    [[nodiscard]] const std::string& message() const { return m_message; }

private:
    // A session of this computer, not started yet, on the network or for who plays alone. nullptr, logged,
    // without a network.
    [[nodiscard]] std::unique_ptr<net::Session> makeSession(bool onNetwork);
    bool enter(const net::Address& address);
    // `session` takes the place of the one there is, and the game begins in it, unless it has still to enter.
    void replaceSession(std::unique_ptr<net::Session> session);
    bool startSearch();
    [[nodiscard]] bool canEnter(const net::GameInfo& info) const;
    void applyConditions();
    void drawWaysIn();
    void drawPlayers();
    void drawConditions();

    Desc m_desc;
    std::string m_playerName = "Player";
    net::NetworkConditions m_conditions;
    net::NetworkConditions m_applied;
    net::MemoryNetwork m_alone; // of who plays alone: nobody else is on it
    std::unique_ptr<net::NetworkLibrary> m_ownLibrary;
    net::NetworkLibrary* m_library = nullptr; // until others matter
    std::unique_ptr<net::Session> m_session;  // never nullptr after start
    std::optional<net::LocalGameAnnouncer> m_announcer;
    std::optional<net::LocalGameSearch> m_search; // while the list is shown, or for m_joinFirst
    bool m_joinFirst = false;
    bool m_sectionShown = false;
    std::string m_message;
    std::array<char, 64> m_addressText{};
    std::array<char, 64> m_nameText{};
};

} // namespace kay::sandbox

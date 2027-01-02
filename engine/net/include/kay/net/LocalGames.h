// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/net/Address.h"

namespace kay::net
{

// Where the games of a local network are looked for.
inline constexpr u16 kLocalGamesPort = 27183;

// What who looks for a game sees before it enters.
struct GameInfo
{
    Guid session = {};        // Session::id
    u16 port = 0;             // of Session::address
    std::string name = {};    // of the session, or of who hosts it
    std::string details = {}; // for the player: the level, the difficulty
    // As in the SessionDesc: who has others cannot enter.
    std::string version = {};
    u64 contentHash = 0;
    u32 players = 0;
    u32 maxPlayers = 0;

    friend bool operator==(const GameInfo&, const GameInfo&) = default;
};

// Answers who looks for games on the local networks of this computer. A host keeps one while others can
// enter.
//
//     std::optional<LocalGameAnnouncer> announcer = LocalGameAnnouncer::start();
//     // at each frame:
//     announcer->update(info);
class LocalGameAnnouncer
{
public:
    // nullopt, logged, when the port is of a program that does not share it. The hosts on one computer do.
    [[nodiscard]] static std::optional<LocalGameAnnouncer> start(u16 port = kLocalGamesPort);
    ~LocalGameAnnouncer();
    LocalGameAnnouncer(LocalGameAnnouncer&&) noexcept;
    LocalGameAnnouncer& operator=(LocalGameAnnouncer&&) noexcept;

    // Answers the questions that have arrived. The texts of `info` are cut at 80 bytes.
    void update(const GameInfo& info);

private:
    struct Impl;
    explicit LocalGameAnnouncer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

// The games that can be found on the local networks of this computer, and on the computer itself. It asks
// everybody once a second.
//
//     std::optional<LocalGameSearch> search = LocalGameSearch::start();
//     // at each frame, while the player looks at the list:
//     search->update();
//     for (const LocalGameSearch::Game& game : search->games()) { ... }
//     session.join(game.address);
//
// A router does not let a question like this through: who is further away is entered with an address.
class LocalGameSearch
{
public:
    struct Game
    {
        Address address; // for Session::join
        GameInfo info;
        f32 pingMilliseconds = 0.0f;
    };

    [[nodiscard]] static std::optional<LocalGameSearch> start(u16 port = kLocalGamesPort);
    ~LocalGameSearch();
    LocalGameSearch(LocalGameSearch&&) noexcept;
    LocalGameSearch& operator=(LocalGameSearch&&) noexcept;

    void update();
    // In the order they have been found. One that has not answered for 4 seconds is no longer there.
    [[nodiscard]] std::span<const Game> games() const;

private:
    struct Impl;
    explicit LocalGameSearch(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::net

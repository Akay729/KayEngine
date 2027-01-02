// SPDX-License-Identifier: MIT
#include "kay/net/LocalGames.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>
#include <vector>

#include "Text.h"
#include "UdpSocket.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/net/BitStream.h"

namespace kay::net
{

namespace
{

// The first word of the two messages, then the version of both.
constexpr u32 kQuestion = 0x3f59414b; // "KAY?"
constexpr u32 kAnswer = 0x2159414b;   // "KAY!"
constexpr u32 kProtocol = 1;

// A question is as long as the longest answer, so that nobody can use the hosts to send a third computer more
// than they have sent themselves.
constexpr usize kQuestionBytes = 400;
constexpr usize kMaxInfoText = 80;
// How many messages are read in a frame: the others wait for the next, or are lost.
constexpr int kMaxReads = 64;

// Of a search: nobody has as many around, unless a program makes them up.
constexpr usize kMaxGames = 64;

constexpr f64 kAskSeconds = 1.0;
constexpr f64 kForgetSeconds = 4.0;

void writeText(BitWriter& writer, std::string_view text)
{
    usize size = std::min(text.size(), kMaxInfoText);
    while (size > 0 && size < text.size() && (static_cast<u8>(text[size]) & 0xc0u) == 0x80u)
    {
        --size; // in the middle of a letter
    }
    writer.text(text.substr(0, size));
}

} // namespace

struct LocalGameAnnouncer::Impl
{
    UdpSocket socket;
    std::vector<std::byte> bytes = {};
};

LocalGameAnnouncer::LocalGameAnnouncer(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
LocalGameAnnouncer::~LocalGameAnnouncer() = default;
LocalGameAnnouncer::LocalGameAnnouncer(LocalGameAnnouncer&&) noexcept = default;
LocalGameAnnouncer& LocalGameAnnouncer::operator=(LocalGameAnnouncer&&) noexcept = default;

std::optional<LocalGameAnnouncer> LocalGameAnnouncer::start(u16 port)
{
    std::optional<UdpSocket> socket = UdpSocket::open(port, true);
    if (!socket)
    {
        logError("The local network cannot find this game: another program uses port {}", port);
        return std::nullopt;
    }
    return LocalGameAnnouncer(std::make_unique<Impl>(Impl{.socket = std::move(*socket)}));
}

void LocalGameAnnouncer::update(const GameInfo& info)
{
    std::array<std::byte, kQuestionBytes + 1> question;
    for (int i = 0; i < kMaxReads; ++i)
    {
        const std::optional<UdpSocket::Received> received = m_impl->socket.receive(question);
        if (!received)
        {
            return;
        }
        if (received->size != kQuestionBytes)
        {
            continue;
        }
        BitReader reader(question);
        if (reader.bits(32) != kQuestion || reader.bits(16) != kProtocol)
        {
            continue;
        }
        const u64 who = reader.bits(64);
        const u64 number = reader.bits(32);

        BitWriter writer(m_impl->bytes);
        writer.bits(kAnswer, 32);
        writer.bits(kProtocol, 16);
        writer.bits(who, 64);
        writer.bits(number, 32);
        writer.bits(info.session.high, 64);
        writer.bits(info.session.low, 64);
        writer.bits(info.port, 16);
        writeText(writer, info.name);
        writeText(writer, info.details);
        writeText(writer, info.version);
        writer.bits(info.contentHash, 64);
        writer.bits(std::min(info.players, 255u), 8);
        writer.bits(std::min(info.maxPlayers, 255u), 8);
        const std::span<const std::byte> answer = writer.finish();
        KAY_ASSERT_MSG(answer.size() <= kQuestionBytes, "An answer of {} bytes", answer.size());
        m_impl->socket.send(received->from, answer);
    }
}

struct LocalGameSearch::Impl
{
    UdpSocket socket;
    u16 port = 0;
    u64 who = 0; // that the answers are to this search
    Stopwatch clock = {};
    u32 number = 0; // of the last question
    f64 asked = 0.0;
    std::vector<Game> games = {};
    std::vector<f64> heard = {}; // of each game
    std::vector<std::byte> bytes = {};

    void ask();
    void take(const Address& from, std::span<const std::byte> answer);
};

LocalGameSearch::LocalGameSearch(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
LocalGameSearch::~LocalGameSearch() = default;
LocalGameSearch::LocalGameSearch(LocalGameSearch&&) noexcept = default;
LocalGameSearch& LocalGameSearch::operator=(LocalGameSearch&&) noexcept = default;

std::optional<LocalGameSearch> LocalGameSearch::start(u16 port)
{
    std::optional<UdpSocket> socket = UdpSocket::open(0, false);
    if (!socket)
    {
        logError("The games of the local network cannot be looked for: the system gives no socket");
        return std::nullopt;
    }
    return LocalGameSearch(
        std::make_unique<Impl>(Impl{.socket = std::move(*socket), .port = port, .who = createGuid().low}));
}

std::span<const LocalGameSearch::Game> LocalGameSearch::games() const
{
    return m_impl->games;
}

void LocalGameSearch::update()
{
    std::array<std::byte, kQuestionBytes> answer;
    for (int i = 0; i < kMaxReads; ++i)
    {
        const std::optional<UdpSocket::Received> received = m_impl->socket.receive(answer);
        if (!received)
        {
            break;
        }
        m_impl->take(received->from, std::span(answer).first(std::min(received->size, answer.size())));
    }
    const f64 now = m_impl->clock.elapsedSeconds();
    for (usize i = m_impl->games.size(); i-- > 0;)
    {
        if (now - m_impl->heard[i] > kForgetSeconds)
        {
            m_impl->games.erase(m_impl->games.begin() + static_cast<std::ptrdiff_t>(i));
            m_impl->heard.erase(m_impl->heard.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    if (m_impl->number == 0 || now - m_impl->asked >= kAskSeconds)
    {
        m_impl->ask();
    }
}

void LocalGameSearch::Impl::ask()
{
    number += 1;
    asked = clock.elapsedSeconds();
    BitWriter writer(bytes);
    writer.bits(kQuestion, 32);
    writer.bits(kProtocol, 16);
    writer.bits(who, 64);
    writer.bits(number, 32);
    static_cast<void>(writer.finish());
    bytes.resize(kQuestionBytes);
    // The networks can change while the player looks.
    for (const Address& everybody : broadcastAddresses(port))
    {
        socket.send(everybody, bytes);
    }
}

void LocalGameSearch::Impl::take(const Address& from, std::span<const std::byte> answer)
{
    BitReader reader(answer);
    if (reader.bits(32) != kAnswer || reader.bits(16) != kProtocol || reader.bits(64) != who)
    {
        return;
    }
    const bool isToLast = reader.bits(32) == number;
    Game game;
    game.info.session.high = reader.bits(64);
    game.info.session.low = reader.bits(64);
    game.info.port = static_cast<u16>(reader.bits(16));
    game.info.name = cleanText(reader.text(), kMaxInfoText);
    game.info.details = cleanText(reader.text(), kMaxInfoText);
    game.info.version = reader.text();
    game.info.contentHash = reader.bits(64);
    game.info.players = static_cast<u32>(reader.bits(8));
    game.info.maxPlayers = static_cast<u32>(reader.bits(8));
    if (!reader.isDone() || game.info.port == 0)
    {
        return;
    }
    const std::array<u8, 16>& ip = from.bytes();
    game.address = Address::ipv4(ip[12], ip[13], ip[14], ip[15], game.info.port);
    const f64 now = clock.elapsedSeconds();

    const auto found = std::ranges::find_if(games, [&game](const Game& other)
                                            { return other.info.session == game.info.session; });
    if (found == games.end())
    {
        if (games.size() >= kMaxGames)
        {
            return;
        }
        game.pingMilliseconds = isToLast ? static_cast<f32>((now - asked) * 1000.0) : 0.0f;
        games.push_back(std::move(game));
        heard.push_back(now);
        return;
    }
    // A host on two networks of this computer answers from both: the first one stays, until it is silent.
    f64& last = heard[static_cast<usize>(found - games.begin())];
    if (found->address == game.address || now - last > 2.0 * kAskSeconds)
    {
        game.pingMilliseconds = isToLast ? static_cast<f32>((now - asked) * 1000.0) : found->pingMilliseconds;
        *found = std::move(game);
        last = now;
    }
}

} // namespace kay::net

// SPDX-License-Identifier: MIT
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "Multiplayer.h"
#include "ScopedLogLevel.h"
#include "kay/core/CVar.h"
#include "kay/core/Guid.h"
#include "kay/core/Time.h"

using namespace kay;
using kay::sandbox::Multiplayer;

namespace
{

// Two sandboxes in one program, which can have only one network library.
class TwoSandboxes
{
public:
    TwoSandboxes() : m_library(net::NetworkLibrary::create())
    {
        REQUIRE((m_library != nullptr));
        m_desc.version = "Test 1.0";
        m_desc.contentHash = 5;
        m_desc.place = "room";
        m_desc.localGamesPort = static_cast<u16>(20000 + createGuid().low % 10000);
        m_desc.port = 0;
        m_desc.library = m_library.get();
        anna = make("Anna");
        bruno = make("Bruno");
    }

    std::unique_ptr<Multiplayer> make(const std::string& name, u64 contentHash = 5)
    {
        Multiplayer::Desc desc = m_desc;
        desc.contentHash = contentHash;
        auto sandbox = std::make_unique<Multiplayer>();
        CVarRegistry registry;
        sandbox->registerCVars(registry);
        CHECK(registry.setFromText("net.playerName", name).succeeded);
        sandbox->start(std::move(desc));
        return sandbox;
    }

    template <typename Condition>
    bool until(Condition&& condition, f64 seconds = 15.0)
    {
        const Stopwatch clock;
        while (!condition() && clock.elapsedSeconds() < seconds)
        {
            for (Multiplayer* const sandbox : {anna.get(), bruno.get()})
            {
                sandbox->update(0.002);
                sandbox->send(0.002);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return condition();
    }

private:
    std::unique_ptr<net::NetworkLibrary> m_library;
    Multiplayer::Desc m_desc;

public:
    std::unique_ptr<Multiplayer> anna;
    std::unique_ptr<Multiplayer> bruno;
};

std::vector<std::string> namesOf(const Multiplayer& sandbox)
{
    std::vector<std::string> names;
    for (const net::Player& player : sandbox.session().players())
    {
        names.push_back(player.name);
    }
    return names;
}

} // namespace

TEST_CASE("sandbox::Multiplayer: two sandboxes find each other and have the same players")
{
    TwoSandboxes two;
    CHECK(two.anna->session().isHost());
    CHECK_FALSE(two.anna->session().isOpen());

    // Who looks first finds the game that starts later.
    REQUIRE(two.bruno->join(Multiplayer::kAnyLocalGame));
    CHECK(two.bruno->isJoining());
    REQUIRE(two.anna->host(0));
    REQUIRE(two.until([&] { return two.anna->session().players().size() == 2; }));
    REQUIRE(two.until([&] { return two.bruno->session().players().size() == 2; }));
    CHECK((namesOf(*two.anna) == std::vector<std::string>{"Anna", "Bruno"}));
    CHECK((namesOf(*two.bruno) == namesOf(*two.anna)));
    CHECK_FALSE(two.bruno->session().isHost());
    CHECK_FALSE(two.bruno->isJoining());

    two.anna->playAlone();
    REQUIRE(two.until([&] { return two.bruno->session().isHost(); }));
    CHECK((two.bruno->message() == "the host has left"));
    CHECK(two.bruno->session().players().size() == 1);

    // Again, by its address.
    REQUIRE(two.anna->host(0));
    REQUIRE(two.bruno->join(net::Address::thisComputer(two.anna->session().address().port()).text()));
    CHECK(two.until([&] { return two.bruno->session().players().size() == 2; }));
    CHECK(two.bruno->message().empty());
}

TEST_CASE("sandbox::Multiplayer: what cannot be entered is said")
{
    TwoSandboxes two;
    REQUIRE(two.anna->host(0));
    two.bruno = two.make("Bruno", 6); // another scene
    REQUIRE(two.bruno->join(net::Address::thisComputer(two.anna->session().address().port()).text()));
    CHECK(two.bruno->isJoining());
    REQUIRE(two.until([&] { return !two.bruno->isJoining(); }));
    CHECK((two.bruno->message() == "the host has other files of the game"));
    CHECK(two.bruno->session().isHost());

    // It does not take it from the list either, and can give up.
    REQUIRE(two.bruno->join(Multiplayer::kAnyLocalGame));
    CHECK_FALSE(two.until([&] { return !two.bruno->isJoining(); }, 1.5));
    two.bruno->playAlone();
    CHECK_FALSE(two.bruno->isJoining());

    const tests::ExpectedErrors expected;
    CHECK_FALSE(two.bruno->join("the kitchen"));
    CHECK((two.bruno->message() == "'the kitchen' is not an address"));
    CHECK_FALSE(two.bruno->host(two.anna->session().address().port()));
    CHECK_FALSE(two.bruno->message().empty());
    CHECK(two.bruno->session().isHost());
    CHECK_FALSE(two.bruno->session().isOpen());
}

TEST_CASE("sandbox::Multiplayer: the network can be made worse by its variables")
{
    TwoSandboxes two;
    CVarRegistry registry;
    two.anna->registerCVars(registry);
    CHECK(registry.setFromText("net.simulated.delay", "40").succeeded);
    REQUIRE(two.anna->host(0));
    REQUIRE(two.bruno->join(net::Address::thisComputer(two.anna->session().address().port()).text()));
    REQUIRE(two.until([&] { return two.bruno->session().players().size() == 2; }));
    const net::PeerId bruno = two.bruno->session().localPeer();
    CHECK(two.until([&] { return two.anna->session().pingMilliseconds(bruno) >= 75.0f; }, 30.0));
}

TEST_CASE("sandbox::Multiplayer: the section of the panel opens a session, enters it and leaves it")
{
    TwoSandboxes two;
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
    const auto frame = [&]
    {
        ImGui::NewFrame();
        for (const auto& [name, sandbox] : {std::pair("Anna", two.anna.get()), {"Bruno", two.bruno.get()}})
        {
            if (ImGui::Begin(name))
            {
                ImGui::SetNextItemOpen(true);
                sandbox->drawPanelSection();
            }
            ImGui::End();
        }
        ImGui::EndFrame();
        two.anna->update(0.002);
        two.bruno->update(0.002);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    };
    // `row` is the identifier of the row of the list that the button is in.
    const auto press = [&](const char* window, const char* button, std::optional<ImGuiID> row = {})
    {
        const ImGuiID parent = row.value_or(ImGui::FindWindowByName(window)->IDStack.back());
        ImGui::ActivateItemByID(ImHashStr(button, 0, parent));
        frame();
        frame();
    };
    const auto drawUntil = [&](auto&& condition)
    {
        const Stopwatch clock;
        while (!condition() && clock.elapsedSeconds() < 15.0)
        {
            frame();
        }
        return condition();
    };
    frame();
    frame();
    press("Anna", "Host a session");
    REQUIRE(two.anna->session().isOpen());

    // Who looks at the section sees the games there are, with no need to ask.
    const auto game = static_cast<int>(two.anna->session().id().low);
    const ImGuiID inList = ImGui::FindWindowByName("Bruno")->GetID(game);
    const Stopwatch clock;
    while (two.bruno->session().isHost() && clock.elapsedSeconds() < 15.0)
    {
        press("Bruno", "Enter", inList);
    }
    REQUIRE(drawUntil([&] { return two.anna->session().players().size() == 2; }));
    REQUIRE(drawUntil([&] { return two.bruno->session().players().size() == 2; }));
    frame();

    const auto bruno = static_cast<int>(two.anna->session().players()[1].id);
    const ImGuiID table = ImGui::FindWindowByName("Anna")->GetID("Players");
    press("Anna", "Put out", ImHashData(&bruno, sizeof(bruno), table));
    REQUIRE(drawUntil([&] { return two.bruno->session().isHost(); }));
    CHECK((two.bruno->message() == "removed by the host"));
    CHECK(two.anna->session().players().size() == 1);
    press("Anna", "Close the session");
    CHECK_FALSE(two.anna->session().isOpen());
    ImGui::DestroyContext();
}

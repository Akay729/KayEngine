// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <string_view>

#include "kay/core/Types.h"

namespace kay::audio
{

// Where the sounds of a kind are mixed together, with a volume of their own. All of them end up in Main,
// which is what one hears.
enum class Bus : u8
{
    Main,
    Effects, // of the world: footsteps, hits
    Music,
    Voices, // of who speaks
    Interface,
    Ambience, // what a place sounds like: wind, machines
};
inline constexpr std::array kBuses{Bus::Main,   Bus::Effects,   Bus::Music,
                                   Bus::Voices, Bus::Interface, Bus::Ambience};
inline constexpr u32 kBusCount = static_cast<u32>(kBuses.size());

// "Main", "Effects"...
[[nodiscard]] std::string_view toString(Bus bus);

} // namespace kay::audio

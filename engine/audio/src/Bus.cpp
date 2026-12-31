// SPDX-License-Identifier: MIT
#include "kay/audio/Bus.h"

namespace kay::audio
{

std::string_view toString(Bus bus)
{
    switch (bus)
    {
        case Bus::Main:
            return "Main";
        case Bus::Effects:
            return "Effects";
        case Bus::Music:
            return "Music";
        case Bus::Voices:
            return "Voices";
        case Bus::Interface:
            return "Interface";
        case Bus::Ambience:
            return "Ambience";
    }
    return "?";
}

} // namespace kay::audio

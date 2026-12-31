# SPDX-License-Identifier: MIT
add_library(kay-audio STATIC)
add_library(kay::audio ALIAS kay-audio)

target_sources(kay-audio
    PRIVATE
        src/AudioSettings.cpp
        src/Bus.cpp
        src/Miniaudio.h
        src/Mixer.cpp
        src/Output.cpp
        src/SoundData.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/audio/AudioSettings.h
            include/kay/audio/Bus.h
            include/kay/audio/Mixer.h
            include/kay/audio/Output.h
            include/kay/audio/SoundData.h)

# audio does not know the scene: game tells it where the sounds are. Its public headers do not include miniaudio's.
target_link_libraries(kay-audio
    PUBLIC kay::core kay::io
    PRIVATE kay-miniaudio kay-engine-options)

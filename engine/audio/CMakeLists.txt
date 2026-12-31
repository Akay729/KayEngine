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
        src/SoundBank.cpp
        src/SoundData.cpp
        src/SoundDecoder.cpp
        src/SoundDecoder.h
        src/SoundPlayer.cpp
        src/SoundStream.cpp
        src/SoundStream.h
        src/Spatializer.cpp
        src/Spatializer.h
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/audio/AudioSettings.h
            include/kay/audio/Bus.h
            include/kay/audio/Mixer.h
            include/kay/audio/Output.h
            include/kay/audio/SoundBank.h
            include/kay/audio/SoundData.h
            include/kay/audio/SoundPlayer.h)

# audio does not know the scene: game tells it where the sounds are. Its public headers do not include miniaudio's.
target_link_libraries(kay-audio
    PUBLIC kay::core kay::math kay::io
    PRIVATE kay-miniaudio kay-engine-options)

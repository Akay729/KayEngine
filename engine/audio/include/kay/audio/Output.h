// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <string>

#include "kay/core/Types.h"

namespace kay::audio
{

class Mixer;

struct OutputDesc
{
    // Plays to nothing, at the pace of a device: for the tests, and for who wants no sound.
    bool silent = false;
};

// Plays what a Mixer makes on the output device of the system, through what the system mixes its programs
// with: WASAPI on Windows, PulseAudio (which PipeWire is too) or ALSA on Linux.
//
//     Output output(mixer);
//     // at each frame:
//     output.update();
//
// It follows the device that the user chooses: when it changes, or headphones are plugged in, the system
// moves the sound there. When there is no device, or it goes away for good, it says so in the log, plays to
// nothing, so that the sounds end when they should, and tries again from time to time.
//
// Main thread only: the thread of the audio is its own, and calls Mixer::render.
class Output
{
public:
    // `mixer` must outlive it, and not be moved meanwhile.
    explicit Output(Mixer& mixer, const OutputDesc& desc = {});
    ~Output();
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;

    // Once a frame.
    void update();

    // True while it plays to nothing.
    [[nodiscard]] bool isSilent() const;
    // The name of the device, as the system shows it: "Headphones". Empty while it plays to nothing.
    [[nodiscard]] const std::string& deviceName() const;
    // What it goes through: "PulseAudio", "ALSA", "WASAPI", or "Null" for nothing.
    [[nodiscard]] const std::string& backendName() const;
    // How long a sound waits, from the Mixer to the device: what the system adds is not in it.
    [[nodiscard]] f32 latencySeconds() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::audio

# SPDX-License-Identifier: MIT
# Regenerates the test sounds of tests/audio/SoundStreamTests.cpp. The files are committed, so this only runs when
# they need to change:  python3 tests/audio/data/make_test_sounds.py
# It needs oggenc (Fedora: vorbis-tools). The WAV files of the tests are made by the tests themselves
# (tests/audio/AudioFixture.h).
import array
import io
import math
import pathlib
import subprocess
import sys
import wave

HERE = pathlib.Path(__file__).resolve().parent


def write_ogg(path, rate, channels):
    """`channels` has the samples of each, from -1 to 1. The serial number is fixed: the same sound gives the same
    file."""
    frames = array.array("h")
    for frame in zip(*channels):
        frames.extend(round(sample * 32767.0) for sample in frame)
    if sys.byteorder == "big":
        frames.byteswap()
    wav = io.BytesIO()
    with wave.open(wav, "wb") as file:
        file.setnchannels(len(channels))
        file.setsampwidth(2)
        file.setframerate(rate)
        file.writeframes(frames.tobytes())
    subprocess.run(["oggenc", "--quiet", "--quality", "5", "--serial", "1", "--output", str(path), "-"],
                   input=wav.getvalue(), check=True)


def sine(rate, seconds, frequency, amplitude=0.5):
    return [amplitude * math.sin(2.0 * math.pi * frequency * i / rate) for i in range(round(rate * seconds))]


# Two seconds, 1000 Hz on the left and 500 on the right: whole cycles, so that its end meets its start.
write_ogg(HERE / "two_sines.ogg", 48000, [sine(48000, 2.0, 1000.0), sine(48000, 2.0, 500.0)])

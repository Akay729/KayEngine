# SPDX-License-Identifier: MIT
"""Writes the sounds in this folder. Standard library only: python3 make_sounds.py

bell.wav: a small bell, 1.5 s, mono, 48 kHz, 16 bits. It is the test sound of the sandbox: a clear pitch, an
attack that tells when it starts, and an end that fades into silence.
"""

import array
import math
import pathlib
import sys
import wave

RATE = 48000
SECONDS = 1.5
PEAK = 0.6
# Short enough to sound sudden, long enough not to click.
ATTACK_SECONDS = 0.002
RELEASE_SECONDS = 0.1

# Of a bell, whose overtones are not multiples of its pitch, and die the sooner the higher they are: how high
# (times the pitch), how loud, and in how many seconds it gets 1/e as loud.
PITCH = 880.0
PARTIALS = ((0.5, 0.35, 0.60), (1.0, 1.00, 0.45), (1.19, 0.45, 0.35), (1.56, 0.30, 0.25), (2.0, 0.45, 0.22),
            (2.74, 0.25, 0.14), (3.76, 0.15, 0.09), (5.4, 0.10, 0.05))


def bell() -> list[float]:
    count = round(RATE * SECONDS)
    samples = []
    for i in range(count):
        time = i / RATE
        value = sum(loudness * math.exp(-time / decay) * math.sin(2.0 * math.pi * PITCH * ratio * time)
                    for ratio, loudness, decay in PARTIALS)
        attack = min(1.0, time / ATTACK_SECONDS)
        release = min(1.0, (count - 1 - i) / RATE / RELEASE_SECONDS)
        samples.append(value * attack * release)
    loudest = max(abs(sample) for sample in samples)
    return [sample * PEAK / loudest for sample in samples]


def write_wav(path: pathlib.Path, samples: list[float]) -> None:
    data = array.array("h", (round(sample * 32767) for sample in samples))
    if sys.byteorder == "big":
        data.byteswap()
    with wave.open(str(path), "wb") as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(RATE)
        file.writeframes(data.tobytes())


if __name__ == "__main__":
    write_wav(pathlib.Path(__file__).parent / "bell.wav", bell())

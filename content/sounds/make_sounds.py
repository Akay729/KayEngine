# SPDX-License-Identifier: MIT
"""Writes the sounds in this folder. Standard library only: python3 make_sounds.py

All of them mono, 48 kHz, 16 bits, for the events of sandbox.sounds.json:

- bell.wav: a small bell, 1.5 s. A clear pitch, an attack that tells when it starts, and an end that fades into
  silence.
- knock_1.wav, knock_2.wav, knock_3.wav: a knuckle on a wooden door, 0.25 s, three times, not quite the same.
- hum.wav: a machine, 2 s. Its end meets its start: it loops without a click.
"""

import array
import math
import pathlib
import random
import sys
import wave

RATE = 48000
# Short enough to sound sudden, long enough not to click.
ATTACK_SECONDS = 0.002

# Of a bell, whose overtones are not multiples of its pitch, and die the sooner the higher they are: how high
# (times the pitch), how loud, and in how many seconds it gets 1/e as loud.
BELL_SECONDS = 1.5
BELL_PITCH = 880.0
BELL_PARTIALS = ((0.5, 0.35, 0.60), (1.0, 1.00, 0.45), (1.19, 0.45, 0.35), (1.56, 0.30, 0.25),
                 (2.0, 0.45, 0.22), (2.74, 0.25, 0.14), (3.76, 0.15, 0.09), (5.4, 0.10, 0.05))

# Of a door: in Hz, how loud, and in how many seconds it gets 1/e as loud.
KNOCK_SECONDS = 0.25
KNOCK_MODES = ((165.0, 1.00, 0.040), (290.0, 0.70, 0.028), (470.0, 0.45, 0.018), (810.0, 0.25, 0.010),
               (1350.0, 0.12, 0.006))

# Of the machine: multiples of 1 / HUM_SECONDS, so that each has whole cycles in it. In Hz, and how loud.
HUM_SECONDS = 2.0
HUM_TONES = ((100.0, 1.0), (200.0, 0.8), (300.5, 0.45), (400.0, 0.35), (599.5, 0.2), (801.0, 0.1))


def scaled(samples: list[float], peak: float) -> list[float]:
    loudest = max(abs(sample) for sample in samples)
    return [sample * peak / loudest for sample in samples]


def ends(index: int, count: int, release_seconds: float) -> float:
    """From 0 to 1 at the start of a sound, and back at its end."""
    attack = min(1.0, index / RATE / ATTACK_SECONDS)
    release = min(1.0, (count - 1 - index) / RATE / release_seconds)
    return attack * release


def bell() -> list[float]:
    count = round(RATE * BELL_SECONDS)
    samples = []
    for i in range(count):
        time = i / RATE
        value = sum(loudness * math.exp(-time / decay) * math.sin(2.0 * math.pi * BELL_PITCH * ratio * time)
                    for ratio, loudness, decay in BELL_PARTIALS)
        samples.append(value * ends(i, count, 0.1))
    return scaled(samples, 0.6)


def knock(seed: int) -> list[float]:
    generator = random.Random(seed)
    modes = [(frequency * generator.uniform(0.96, 1.04), loudness * generator.uniform(0.7, 1.3), decay)
             for frequency, loudness, decay in KNOCK_MODES]
    count = round(RATE * KNOCK_SECONDS)
    samples = []
    for i in range(count):
        time = i / RATE
        value = sum(loudness * math.exp(-time / decay) * math.sin(2.0 * math.pi * frequency * time)
                    for frequency, loudness, decay in modes)
        # The knuckle itself.
        value += 0.5 * generator.uniform(-1.0, 1.0) * math.exp(-time / 0.002)
        samples.append(value * ends(i, count, 0.05))
    return scaled(samples, 0.7)


def hum() -> list[float]:
    count = round(RATE * HUM_SECONDS)
    samples = []
    for i in range(count):
        time = i / RATE
        value = sum(loudness * math.sin(2.0 * math.pi * frequency * time) for frequency, loudness in HUM_TONES)
        # It turns: a little louder and quieter, four times a second.
        samples.append(value * (1.0 + 0.15 * math.sin(2.0 * math.pi * 4.0 * time)))
    return scaled(samples, 0.5)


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
    folder = pathlib.Path(__file__).parent
    write_wav(folder / "bell.wav", bell())
    for number in (1, 2, 3):
        write_wav(folder / f"knock_{number}.wav", knock(number))
    write_wav(folder / "hum.wav", hum())

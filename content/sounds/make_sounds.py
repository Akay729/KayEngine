# SPDX-License-Identifier: MIT
"""Writes the sounds in this folder: python3 make_sounds.py [--vorbis]

Standard library only, but for the music, which oggenc (vorbis-tools) encodes: it takes half a minute, and is made only
with --vorbis. All of them at 48 kHz, for the events of sandbox.sounds.json. In WAV, mono, 16 bits:

- bell.wav: a small bell, 1.5 s. A clear pitch, an attack that tells when it starts, and an end that fades into
  silence.
- knock_1.wav, knock_2.wav, knock_3.wav: a knuckle on a wooden door, 0.25 s, three times, not quite the same.
- hum.wav: a machine, 2 s. Its end meets its start: it loops without a click.

In Ogg Vorbis, stereo:

- music.ogg: four slow chords with a few notes over them, 32 s. It loops as well: what still sounds at the end goes on
  at the start.
"""

import array
import math
import pathlib
import random
import shutil
import subprocess
import sys
import tempfile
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

# The music: four chords, one after the other, as the numbers of their keys (69 is the A at 440 Hz). Their notes start
# before the ones of the last chord have ended.
CHORD_SECONDS = 8.0
CHORDS = ((38, 53, 57, 60, 64), (34, 53, 58, 62, 65), (41, 52, 57, 60, 67), (36, 52, 55, 62, 67))
CHORD_ATTACK_SECONDS = 2.0
CHORD_RELEASE_SECONDS = 3.0
# Over them, a note every half second or so, from those of all the chords.
MELODY_KEYS = (69, 72, 74, 76, 79, 81)
MELODY_STEP_SECONDS = 0.5
MELODY_DECAY_SECONDS = 0.7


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


def add_note(channels: list[list[float]], start: float, key: int, side: float, envelope: list[float],
             partials: tuple[float, ...]) -> None:
    """Adds a note to the two channels, around their end. `side` goes from -1, all left, to 1, all right."""
    left, right = channels
    angle = (side + 1.0) * 0.25 * math.pi
    left_gain, right_gain = math.cos(angle), math.sin(angle)
    step = 2.0 * math.pi * 440.0 * 2.0 ** ((key - 69) / 12.0) / RATE
    index = round(start * RATE)
    for i, loudness in enumerate(envelope):
        phase = step * i
        value = loudness * sum(partial * math.sin(phase * (n + 1)) for n, partial in enumerate(partials))
        at = (index + i) % len(left)
        left[at] += value * left_gain
        right[at] += value * right_gain


def music() -> list[float]:
    """The samples of the two channels, one after the other."""
    generator = random.Random(7)
    seconds = CHORD_SECONDS * len(CHORDS)
    channels = [[0.0] * round(seconds * RATE) for _ in range(2)]
    length = CHORD_SECONDS + CHORD_RELEASE_SECONDS
    chord_envelope = []
    for i in range(round(length * RATE)):
        time = i / RATE
        rise = min(1.0, time / CHORD_ATTACK_SECONDS)
        fall = min(1.0, (length - time) / CHORD_RELEASE_SECONDS)
        chord_envelope.append(0.5 - 0.5 * math.cos(math.pi * rise * fall))
    for number, keys in enumerate(CHORDS):
        for note, key in enumerate(keys):
            side = 0.0 if note == 0 else (-0.6, 0.6, -0.3, 0.3)[note - 1]
            partials = (1.0, 0.5, 0.2) if note == 0 else (0.5, 0.16, 0.05)
            add_note(channels, number * CHORD_SECONDS, key, side, chord_envelope, partials)
    note_envelope = [min(1.0, i / RATE / 0.005) * math.exp(-i / RATE / MELODY_DECAY_SECONDS) * (1.0 - i / RATE / 3.0)
                     for i in range(3 * RATE)]
    position = 2
    for step in range(round(seconds / MELODY_STEP_SECONDS)):
        # The strong ones always, the others now and then.
        if step % 4 != 0 and generator.random() < 0.45:
            continue
        position = min(max(position + generator.choice((-2, -1, 1, 2)), 0), len(MELODY_KEYS) - 1)
        add_note(channels, step * MELODY_STEP_SECONDS, MELODY_KEYS[position], generator.uniform(-0.7, 0.7),
                 note_envelope, (0.6, 0.12, 0.05))
    return scaled([sample for frame in zip(*channels) for sample in frame], 0.6)


def write_music(path: pathlib.Path) -> bool:
    """False when there is no oggenc: the file stays as it is."""
    encoder = shutil.which("oggenc")
    if encoder is None:
        print("make_sounds.py: oggenc, of vorbis-tools, is not installed: music.ogg stays as it is", file=sys.stderr)
        return False
    with tempfile.TemporaryDirectory() as folder:
        samples = pathlib.Path(folder) / "music.wav"
        write_wav(samples, music(), 2)
        # Always the same number for the stream, so that the same music gives the same file.
        subprocess.run([encoder, "--quiet", "--quality", "3", "--serial", "1", "--output", str(path), str(samples)],
                       check=True)
    return True


def write_wav(path: pathlib.Path, samples: list[float], channels: int = 1) -> None:
    data = array.array("h", (round(sample * 32767) for sample in samples))
    if sys.byteorder == "big":
        data.byteswap()
    with wave.open(str(path), "wb") as file:
        file.setnchannels(channels)
        file.setsampwidth(2)
        file.setframerate(RATE)
        file.writeframes(data.tobytes())


if __name__ == "__main__":
    folder = pathlib.Path(__file__).parent
    write_wav(folder / "bell.wav", bell())
    for number in (1, 2, 3):
        write_wav(folder / f"knock_{number}.wav", knock(number))
    write_wav(folder / "hum.wav", hum())
    if "--vorbis" in sys.argv[1:] and not write_music(folder / "music.ogg"):
        sys.exit(1)

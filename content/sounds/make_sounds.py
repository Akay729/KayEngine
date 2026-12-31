# SPDX-License-Identifier: MIT
"""Writes the sounds in this folder: python3 make_sounds.py [--vorbis]

Standard library only, but for those in Ogg Vorbis, which oggenc (vorbis-tools) encodes: they take half a minute, and
are made only with --vorbis. All of them at 48 kHz, for the events of sandbox.sounds.json. In WAV, mono, 16 bits:

- bell.wav: a small bell, 1.5 s. A clear pitch, an attack that tells when it starts, and an end that fades into
  silence.
- knock_1.wav, knock_2.wav, knock_3.wav: a knuckle on a wooden door, 0.25 s, three times, not quite the same.
- hum.wav: a machine, 2 s. Its end meets its start: it loops without a click.
- footsteps/: a shoe, first the heel and then the toe, on wood, stone, carpet and metal, three times each.
- hits/: something that falls, of wood, metal, stone, ceramic, glass, plastic, or soft, three times each.

In Ogg Vorbis, both of which loop: what still sounds at the end goes on at the start:

- music.ogg: four slow chords with a few notes over them, 32 s, stereo.
- vent.ogg: air that blows through a vent, 6 s, mono.
"""

import array
import dataclasses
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


@dataclasses.dataclass(frozen=True)
class Strike:
    """What something sounds like when it is hit: the tones that it rings with, and the noise of the hit itself."""

    seconds: float
    # In Hz, how loud, and in how many seconds it gets 1/e as loud.
    modes: tuple[tuple[float, float, float], ...]
    noise: float  # how loud
    noise_decay: float  # in how many seconds it gets 1/e as loud
    noise_cutoff: float  # in Hz: above it there is less and less


VARIANTS = 3
# The toe comes after the heel, and is lighter.
TOE_SECONDS = 0.075
TOE_LOUDNESS = 0.45
FOOTSTEPS = {
    "wood": Strike(0.30, ((92.0, 1.00, 0.050), (178.0, 0.70, 0.034), (312.0, 0.35, 0.020), (620.0, 0.15, 0.010)),
                   0.50, 0.010, 2200.0),
    "stone": Strike(0.24, ((138.0, 0.45, 0.020), (905.0, 0.20, 0.006), (2120.0, 0.12, 0.004)), 1.00, 0.012, 4500.0),
    "carpet": Strike(0.26, ((68.0, 1.00, 0.042), (121.0, 0.50, 0.028)), 1.20, 0.030, 420.0),
    "metal": Strike(0.45, ((209.0, 0.80, 0.110), (433.0, 0.60, 0.095), (791.0, 0.50, 0.075), (1290.0, 0.35, 0.055),
                           (2170.0, 0.20, 0.035), (3350.0, 0.10, 0.022)), 0.60, 0.006, 6000.0),
}
HITS = {
    "wood": Strike(0.35, ((118.0, 1.00, 0.060), (204.0, 0.80, 0.048), (342.0, 0.50, 0.034), (561.0, 0.30, 0.020),
                          (1053.0, 0.15, 0.010)), 0.60, 0.004, 5000.0),
    "metal": Strike(0.80, ((181.0, 0.90, 0.260), (412.0, 0.70, 0.230), (733.0, 0.60, 0.190), (1181.0, 0.50, 0.150),
                           (1912.0, 0.35, 0.110), (2893.0, 0.20, 0.075), (4207.0, 0.12, 0.045)), 0.50, 0.004, 7000.0),
    "stone": Strike(0.22, ((159.0, 0.60, 0.030), (421.0, 0.35, 0.020), (1352.0, 0.25, 0.009), (2604.0, 0.20, 0.006)),
                    1.20, 0.007, 6000.0),
    "ceramic": Strike(0.35, ((722.0, 0.70, 0.085), (1571.0, 0.60, 0.068), (2683.0, 0.45, 0.050), (4153.0, 0.30, 0.034),
                             (5907.0, 0.15, 0.020)), 0.50, 0.003, 9000.0),
    "glass": Strike(0.50, ((1452.0, 0.70, 0.140), (2891.0, 0.50, 0.110), (4733.0, 0.40, 0.075), (6911.0, 0.25, 0.045)),
                    0.40, 0.002, 10000.0),
    "plastic": Strike(0.20, ((262.0, 0.80, 0.034), (541.0, 0.60, 0.025), (1183.0, 0.35, 0.015), (2310.0, 0.15, 0.008)),
                      0.60, 0.003, 6000.0),
    "soft": Strike(0.25, ((64.0, 1.00, 0.048), (112.0, 0.50, 0.034)), 1.40, 0.032, 400.0),
}

# Of the vent: a rumble, and a whisper over it, each noise below a frequency in Hz, and how loud; and the blades of the
# fan behind it, with whole cycles in VENT_SECONDS.
VENT_SECONDS = 6.0
VENT_NOISES = ((180.0, 1.0), (1100.0, 0.35))
VENT_TONE = (116.0, 0.05)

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


def write_vorbis(encoder: str, path: pathlib.Path, samples: list[float], channels: int) -> None:
    with tempfile.TemporaryDirectory() as folder:
        source = pathlib.Path(folder) / "samples.wav"
        write_wav(source, samples, channels)
        # Always the same number for the stream, so that the same samples give the same file.
        subprocess.run([encoder, "--quiet", "--quality", "3", "--serial", "1", "--output", str(path), str(source)],
                       check=True)


def strike(what: Strike, generator: random.Random, seconds: float) -> list[float]:
    """Never twice the same: the tones move a little, and so does how loud each of them is."""
    modes = [(frequency * generator.uniform(0.95, 1.05), loudness * generator.uniform(0.7, 1.3), decay)
             for frequency, loudness, decay in what.modes]
    smoothing = 1.0 - math.exp(-2.0 * math.pi * what.noise_cutoff / RATE)
    noise = 0.0
    samples = []
    for i in range(round(seconds * RATE)):
        time = i / RATE
        value = sum(loudness * math.exp(-time / decay) * math.sin(2.0 * math.pi * frequency * time)
                    for frequency, loudness, decay in modes)
        noise += smoothing * (generator.uniform(-1.0, 1.0) - noise)
        # The lower the noise is cut, the less of it is left.
        value += what.noise / math.sqrt(smoothing) * noise * math.exp(-time / what.noise_decay)
        samples.append(value)
    return samples


def hit(what: Strike, seed: str) -> list[float]:
    samples = strike(what, random.Random(seed), what.seconds)
    return scaled([sample * ends(i, len(samples), 0.05) for i, sample in enumerate(samples)], 0.7)


def footstep(what: Strike, seed: str) -> list[float]:
    generator = random.Random(seed)
    samples = strike(what, generator, what.seconds)
    toe_start = round(TOE_SECONDS * generator.uniform(0.85, 1.15) * RATE)
    toe = strike(what, generator, what.seconds - toe_start / RATE)
    for i, sample in enumerate(toe[:len(samples) - toe_start]):
        attack = min(1.0, i / RATE / ATTACK_SECONDS)
        samples[toe_start + i] += TOE_LOUDNESS * sample * attack
    return scaled([sample * ends(i, len(samples), 0.05) for i, sample in enumerate(samples)], 0.7)


def vent() -> list[float]:
    generator = random.Random(3)
    count = round(VENT_SECONDS * RATE)
    source = [generator.uniform(-1.0, 1.0) for _ in range(count)]
    samples = [VENT_TONE[1] * math.sin(2.0 * math.pi * VENT_TONE[0] * i / RATE) for i in range(count)]
    for cutoff, loudness in VENT_NOISES:
        smoothing = 1.0 - math.exp(-2.0 * math.pi * cutoff / RATE)
        first = second = 0.0
        # Twice around: at the second time the filter starts as it has ended.
        for turn in range(2):
            for i, value in enumerate(source):
                first += smoothing * (value - first)
                second += smoothing * (first - second)
                if turn == 1:
                    samples[i] += loudness * second
    return scaled(samples, 0.6)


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
    for name, sounds, make in (("footsteps", FOOTSTEPS, footstep), ("hits", HITS, hit)):
        (folder / name).mkdir(exist_ok=True)
        for surface, what in sounds.items():
            for number in range(1, VARIANTS + 1):
                write_wav(folder / name / f"{surface}_{number}.wav", make(what, f"{name} {surface} {number}"))
    if "--vorbis" in sys.argv[1:]:
        oggenc = shutil.which("oggenc")
        if oggenc is None:
            sys.exit("make_sounds.py: oggenc, of vorbis-tools, is not installed: the .ogg files stay as they are")
        write_vorbis(oggenc, folder / "vent.ogg", vent(), 1)
        write_vorbis(oggenc, folder / "music.ogg", music(), 2)

# SPDX-License-Identifier: MIT
"""Checks a Tracy capture of the sandbox: the CPU and GPU zones of every frame line up.

The capture must hold the program's frames from the first one, so take it with --wait-for-profiler:

    ./build/profile/bin/kay-sandbox --wait-for-profiler --frames 300 &
    build/tracy-tools/capture/tracy-capture -o room.tracy -f
    python3 tools/tracy/check_alignment.py room.tracy

Tracy converts the GPU's clock to the CPU's. Two facts that hold in every frame show how far off it can be:
the GPU cannot start a frame before the CPU submits it, and the CPU cannot stop waiting for a frame before the
GPU has finished it. The script also checks that every pass has both its zones, and that no two GPU zones
partly overlap. It exits with 1 when a check fails, 2 when the capture cannot be read.

How to build Tracy's tools: tools/tracy/README.md.
"""

import argparse
import csv
import io
import pathlib
import subprocess
import sys
from collections import Counter
from typing import NamedTuple

ROOT = pathlib.Path(__file__).resolve().parents[2]
CSVEXPORT = ROOT / "build/tracy-tools/csvexport/tracy-csvexport"
FRAMES_IN_FLIGHT = 2  # rhi::kFramesInFlight
SUBMIT = "Submit"  # the zones of rhi::Device this script relies on
WAIT = "Wait for GPU"


class Zone(NamedTuple):
    start: int  # nanoseconds since the start of the program
    end: int
    name: str


class Failure(Exception):
    """The capture cannot be checked."""


def export(
    csvexport: pathlib.Path, trace: pathlib.Path, option: str, start_column: str, time_column: str
) -> list[Zone]:
    """The zones of the capture, in the order they started."""
    try:
        run = subprocess.run([csvexport, option, trace], capture_output=True, text=True, check=False)
    except OSError as error:
        raise Failure(f"cannot run {csvexport}: {error}") from error
    if run.returncode != 0:
        raise Failure(f"tracy-csvexport cannot read {trace}: {run.stderr.strip() or run.stdout.strip()}")
    zones = []
    for row in csv.DictReader(io.StringIO(run.stdout)):
        start = int(row[start_column])
        zones.append(Zone(start, start + int(row[time_column]), row["name"]))
    # A zone that contains another starts first, or ends last.
    return sorted(zones, key=lambda zone: (zone.start, -zone.end))


def partial_overlaps(zones: list[Zone]) -> list[tuple[Zone, Zone]]:
    """Pairs of zones that overlap without one containing the other."""
    pairs = []
    open_zones = []
    for zone in zones:
        while open_zones and open_zones[-1].end <= zone.start:
            open_zones.pop()
        if open_zones and open_zones[-1].end < zone.end:
            pairs.append((open_zones[-1], zone))
        open_zones.append(zone)
    return pairs


def frames_of_passes(
    cpu: list[Zone], gpu: list[Zone], submits: list[Zone]
) -> tuple[list[list[Zone]], list[str]]:
    """The GPU zones of every submitted frame, and the errors found while pairing them.

    The n-th GPU zone of a pass belongs to the n-th CPU zone with its name, which was recorded into the first
    frame submitted after it.
    """
    errors: list[str] = []
    frames: list[list[Zone]] = [[] for _ in submits]
    names = Counter(zone.name for zone in gpu)
    for name, count in names.items():
        recorded = [zone for zone in cpu if zone.name == name]
        if len(recorded) != count:
            errors.append(f'pass "{name}" has {len(recorded)} CPU zones and {count} GPU zones')
            continue
        frame = 0
        for cpu_zone, gpu_zone in zip(recorded, (zone for zone in gpu if zone.name == name)):
            while frame < len(submits) and submits[frame].start < cpu_zone.end:
                frame += 1
            if frame == len(submits):
                errors.append(f'pass "{name}" was recorded but no frame was submitted after it')
                break
            frames[frame].append(gpu_zone)
    return frames, errors


def check(cpu: list[Zone], gpu: list[Zone]) -> list[str]:
    """Prints the figures of the capture and returns the errors."""
    submits = [zone for zone in cpu if zone.name == SUBMIT]
    waits = [zone for zone in cpu if zone.name == WAIT]
    if not submits or not gpu:
        raise Failure(f"{len(submits)} submitted frames and {len(gpu)} GPU zones: nothing to compare")
    if len(waits) != len(submits) - FRAMES_IN_FLIGHT:
        raise Failure(
            f'{len(submits)} frames submitted and {len(waits)} "{WAIT}" zones, not {FRAMES_IN_FLIGHT} less: '
            "the capture does not start with the program (--wait-for-profiler), or a frame was skipped"
        )

    frames, errors = frames_of_passes(cpu, gpu, submits)
    empty = sum(1 for zones in frames if not zones)
    if empty > 0:
        errors.append(f"{empty} frames have no GPU zones")
    overlaps = partial_overlaps(gpu)
    for first, second in overlaps[:5]:
        errors.append(
            f'GPU zones "{first.name}" and "{second.name}" overlap by '
            f"{(first.end - second.start) / 1e6:.3f} ms, {second.start / 1e6:.3f} ms after the start"
        )

    # How long after its submission the GPU started each frame, and how long after the GPU had finished it the
    # CPU stopped waiting; the last frames are waited for outside the frame loop.
    after_submit = [
        (min(zone.start for zone in zones) - submit.start) / 1e6
        for zones, submit in zip(frames, submits)
        if zones
    ]
    before_wake = [
        (wait.end - max(zone.end for zone in zones)) / 1e6 for zones, wait in zip(frames, waits) if zones
    ]
    passes = len({zone.name for zone in gpu})
    print(f"{len(submits)} frames, {len(cpu)} CPU zones, {len(gpu)} GPU zones of {passes} passes")
    for what, margins in (
        ("from the submission to the start of the GPU's work", after_submit),
        ("from the end of the GPU's work to the end of the wait for it", before_wake),
    ):
        if not margins:
            errors.append(f"no frame to measure the time {what}")
            continue
        early = sum(1 for margin in margins if margin < 0.0)
        median = sorted(margins)[len(margins) // 2]
        print(f"Time {what}: min {min(margins):.3f} ms, median {median:.3f}")
        if early > 0:
            errors.append(
                f"the time {what} is negative in {early} frames of {len(margins)}: the clocks are not aligned"
            )
    if not errors:
        late = min(after_submit)
        print(f"Aligned: the GPU zones are at most {late:.3f} ms late and {min(before_wake):.3f} ms early")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Checks that the CPU and GPU zones of a Tracy capture line up."
    )
    parser.add_argument("trace", type=pathlib.Path, help="taken with the sandbox's --wait-for-profiler")
    parser.add_argument(
        "--csvexport", type=pathlib.Path, default=CSVEXPORT, help="tracy-csvexport (default: %(default)s)"
    )
    arguments = parser.parse_args()
    try:
        tool, trace = arguments.csvexport, arguments.trace
        cpu = export(tool, trace, "-u", "ns_since_start", "exec_time_ns")
        gpu = export(tool, trace, "-g", "Time from start of program", "GPU execution time")
        errors = check(cpu, gpu)
    except Failure as failure:
        print(f"error: {failure}", file=sys.stderr)
        return 2
    for error in errors:
        print(f"error: {error}", file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())

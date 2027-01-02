#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Measures the performance of the engine: runs the sandbox as cases.json says, along a path of the camera or still,
and compares the times with those of the same machine, in machines/.

    ctest --test-dir build/release -C perf --output-on-failure    # as a test
    python3 -I tests/perf/run.py build/release/bin/kay-sandbox     # the same by hand
    ... --update         # takes these times as the ones to compare with: for a new machine, or a wanted change
    ... --case room-720p # one case alone

A case compares the figures of the GPU or those of the CPU, as its "compares" says: those of the slower one. The other
one waits at every frame, and then the system puts it to sleep or slows it down, as much as it likes: its times there
change by half from one minute to the next, with nothing changed in the engine.

On an idle machine, and with a release build. Each case runs a few times and the fastest run counts, figure by figure:
what else the machine does can only make a run slower. It can do so for a whole minute, so the cases over a limit run
again after all the others, and only what is still over it counts. The CSV of every run stays in the output folder.
Exit code 1 when a figure is over its limit, or a run fails. Without figures of this machine there is nothing to
compare with: it says so, and ends well."""

import argparse
import csv
import json
import os
import pathlib
import re
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
# The figures compared, and how much worse than the saved ones each can be before the test fails: a fraction of it, and
# what is added to it, for the figures so small that a little noise is a large fraction. The others are only in the CSV.
LIMITS = {
    "gpu": {
        "gpu frame, median": (0.05, 0.10),
        "gpu frame, worst 1%": (0.15, 0.30),
        "video memory": (0.02, 2.0),
        "system memory": (0.25, 20.0),  # what the allocator keeps after the loading changes from run to run
        "start": (0.30, 0.30),
    },
    "cpu": {
        "cpu frame, median": (0.10, 0.03),
        "cpu frame, worst 1%": (0.35, 0.30),
    },
}
# The CPUs that the other programs can use before the script says that the machine is not idle.
BUSY = 0.3


def read_csv(path):
    with open(path, newline="", encoding="utf-8") as file:
        return {row["measure"]: (row["unit"], row["value"]) for row in csv.DictReader(file)}


def busy_seconds():
    """The seconds of CPU used so far by the whole machine, and by the programs started here. None where the system
    does not say it."""
    try:
        with open("/proc/stat", encoding="ascii") as file:
            ticks = [int(value) for value in file.readline().split()[1:]]
    except OSError:
        return None
    used = os.times()
    # user, nice, system, idle, iowait, irq, softirq, steal
    return (sum(ticks[:3]) + sum(ticks[5:8])) / os.sysconf("SC_CLK_TCK"), used.children_user + used.children_system


def run_case(sandbox, name, arguments, runs, output, first=1):
    """The facts of the last run and the best of each figure; None when a run fails."""
    best = {}
    facts = {}
    begin, busy_before = time.monotonic(), busy_seconds()
    for index in range(first, first + runs):
        path = output / f"{name}-{index}.csv"
        path.unlink(missing_ok=True)
        command = [str(sandbox), "--no-vsync", "--no-interface", "--csv", str(path)]
        command += [a.replace("{paths}", str(HERE / "paths")) for a in arguments]
        environment = dict(os.environ)
        environment.setdefault("SDL_VIDEO_DRIVER", "offscreen")
        result = subprocess.run(command, capture_output=True, text=True, env=environment, check=False)
        if result.returncode != 0 or not path.exists():
            print(f"{name}: the sandbox failed with code {result.returncode}")
            print(result.stdout[-2000:] + result.stderr[-2000:])
            return None
        for measure, (unit, value) in read_csv(path).items():
            if unit:
                best[measure] = min(best.get(measure, float("inf")), float(value))
            else:
                facts[measure] = value
    busy = busy_seconds()
    if busy is not None:
        others = ((busy[0] - busy_before[0]) - (busy[1] - busy_before[1])) / (time.monotonic() - begin)
        if others > BUSY:
            print(f"{name}: the machine is not idle, other programs use {others:.1f} CPUs")
    return facts, best


def machine_file(facts):
    """One file for each GPU: its name, in lower case, with dashes."""
    return HERE / "machines" / (re.sub(r"[^a-z0-9]+", "-", facts["gpu"].lower()).strip("-") + ".json")


def compare(name, limits, figures, saved):
    """The lines to print, and whether every figure is within its limit."""
    lines = []
    good = True
    for measure, (fraction, margin) in limits.items():
        if measure not in figures:
            continue
        now = figures[measure]
        if measure not in saved:
            lines.append(f"  {measure:22} {now:9.3f}")
            continue
        before = saved[measure]
        limit = before * (1.0 + fraction) + margin
        over = now > limit
        good = good and not over
        change = (now / before - 1.0) * 100.0 if before > 0 else 0.0
        lines.append(f"  {measure:22} {now:9.3f}  before {before:9.3f}  {change:+6.1f}%"
                     f"{f'  OVER THE LIMIT, {limit:.3f}' if over else ''}")
    print("\n".join([f"{name}:"] + lines), flush=True)
    return good


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("sandbox", type=pathlib.Path)
    parser.add_argument("--output", type=pathlib.Path, default=pathlib.Path("build/release/perf"))
    parser.add_argument("--case", action="append", help="this case alone; can be given more than once")
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--update", action="store_true")
    options = parser.parse_args()

    cases = json.loads((HERE / "cases.json").read_text(encoding="utf-8"))
    unknown = set(options.case or []) - set(cases)
    if unknown:
        parser.error(f"there is no case {', '.join(sorted(unknown))}: {', '.join(cases)}")
    options.output.mkdir(parents=True, exist_ok=True)

    sandbox, output, runs = options.sandbox.resolve(), options.output.resolve(), max(options.runs, 1)
    good = True
    file = None
    saved = {"cases": {}}
    over = {}
    for name, case in cases.items():
        if options.case and name not in options.case:
            continue
        result = run_case(sandbox, name, case["arguments"], runs, output)
        if result is None:
            good = False
            continue
        facts, figures = result
        if file is None:
            file = machine_file(facts)
            if file.exists():
                saved = json.loads(file.read_text(encoding="utf-8"))
            else:
                print(f"There are no figures of {facts['gpu']} yet: --update writes {file.relative_to(HERE)}")
        limits = LIMITS[case["compares"]]
        within = compare(name, limits, figures, saved["cases"].get(name, {}))
        if options.update:
            saved.update({"gpu": facts["gpu"], "driver": facts["driver"], "version": facts["version"]})
            saved["cases"][name] = {measure: round(figures[measure], 3) for measure in limits if measure in figures}
        elif not within:
            over[name] = figures
    if over:
        print("Once more, the cases over a limit:")
    for name, figures in over.items():
        result = run_case(sandbox, name, cases[name]["arguments"], runs, output, first=runs + 1)
        if result is None:
            good = False
            continue
        best = {measure: min(value, result[1].get(measure, value)) for measure, value in figures.items()}
        good = compare(name, LIMITS[cases[name]["compares"]], best, saved["cases"][name]) and good
    if options.update and file is not None:
        file.parent.mkdir(exist_ok=True)
        file.write_text(json.dumps(saved, indent=2) + "\n", encoding="utf-8")
        print(f"Written {file}")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Print an FM1_BENCH_KEYS script for the emulator's scripted-input runs (docs/DESIGN.md, performance).

Usage (from the fm1-emu folder next door):
  FM1_BENCH_KEYS="$(python3 ../geomeusic/tools/perf_scenario.py fullfield)" \\
    cargo run --release -p fm1-live -- --fwsc ../geomeusic/build/geomeusic.fwsc --bench 9000

Scenes:
  fullfield  FX sheet on, all 27 keys staggered in and released to bounce: the sluggish corner
             (CA + bounce + full field) the December 8 numbers were measured on.
  weave      the same sheet and key timings with the rotating Weave path
  light      three keys, no CA sheet: the cheap end of the scale.
  stress     60 s of seeded random mashing (keys, algo/FX/SAVE/HOME buttons, knobs):
             the bug hunt scene. Seeded, so the run is reproducible.

For paint counts, flip GM_PERF_TRACE to 1 in firmware/src/geomode.c, rebuild, and read gm_perf
with FM1_DUMP=<address from nm build/geomeusic.elf | grep gm_perf> (two dumps 2 s apart give
paints/s, cells and bytes per paint, and ms per paint at 24 ticks/us... TIMER4 ticks are 24 MHz,
so ms = ticks / 24000). Trust STRICT + FM1_NO_LOOPSKIP for the numbers; the fast JIT expands
idle polls into jumps and its bench totals count requested chunks, not executed work.
"""
import random
import sys


def fullfield(algorithm=-1):
    # Wait out the animated splash. The keyboard boots in the still world.
    parts = [f"2300:e1:{algorithm}", "2450:2", "2570:2^"]  # Bounce or Weave, FX (rule 110)
    for i in range(27):
        t = 2650 + i * 110
        parts += [f"{t}:{i + 14}", f"{t + 70}:{i + 14}^"]
    return ",".join(parts)


def light():
    return "2400:14,2600:14^,2700:23,2900:23^,3000:32,3200:32^"


def stress(seed=12345, seconds=60):
    rng = random.Random(seed)
    parts = []
    t = 2300
    while t < seconds * 1000:
        r = rng.random()
        if r < 0.55:                                 # a key tap
            k = rng.randint(14, 40)
            parts += [f"{t}:{k}", f"{t + 120}:{k}^"]
        elif r < 0.65:                               # a fun button: FX, SCL, ENV, EDIT, GLO, SEQ, PLAY
            b = rng.choice([2, 3, 4, 6, 7, 11, 12])
            parts += [f"{t}:{b}", f"{t + 100}:{b}^"]
        elif r < 0.70:                               # SAVE: freeze toggle
            parts += [f"{t}:9", f"{t + 100}:9^"]
        elif r < 0.74:                               # HOME: clear the field
            parts += [f"{t}:8", f"{t + 100}:8^"]
        elif r < 0.82:                               # ALGO knob
            parts.append(f"{t}:e1:{rng.choice([1, -1])}")
        elif r < 0.88:                               # PRESETS knob
            parts.append(f"{t}:e6:{rng.choice([1, -1])}")
        elif r < 0.94:                               # SELECT knob
            parts.append(f"{t}:e0:{rng.choice([1, -1, 2, -2])}")
        else:                                        # KNOB 1..4
            e = rng.randint(2, 5)
            parts.append(f"{t}:e{e}:{rng.choice([1, -1, 2, -2, 3, -3])}")
        t += rng.randint(150, 450)
    return ",".join(parts)


if __name__ == "__main__":
    scene = sys.argv[1] if len(sys.argv) > 1 else "fullfield"
    if scene == "fullfield":
        print(fullfield())
    elif scene == "weave":
        print(fullfield(1))
    elif scene == "light":
        print(light())
    elif scene == "stress":
        seed = int(sys.argv[2]) if len(sys.argv) > 2 else 12345
        print(stress(seed))
    else:
        raise SystemExit(__doc__)

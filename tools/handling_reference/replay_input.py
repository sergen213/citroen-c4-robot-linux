#!/usr/bin/env python3
"""Native --input-script that replays the key timeline one original run actually delivered.

Key edges are taken from the original engine's own key array (sampler columns key_*),
in original game ticks after race GO, and mapped to native source frames:
frame = 344 + round(ticks_after_go * 2): native GO acts in frame 345, i.e. from 344*0.5 ticks,
and there are two 32 Hz frames per 1/16 s tick.
This removes harness key-delivery jitter (~0.1 s late, +/-0.02 s holds) from physics
comparisons; residual mapping quantum is 1/32 s versus the original ~1/33 s frame.
"""
import argparse
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analyze  # noqa: E402

TO_NATIVE = {"key_cuu": "Up", "key_cud": "Down", "key_cul": "Left", "key_cur": "Right",
             "key_space": "Space", "key_s": "S", "key_d": "D"}


def replay_lines(run_dir, go_frame=344):
    s = analyze.load_original(run_dir)
    events = []
    pre = max(int(np.searchsorted(s["t"], s["go_t"])) - 1, 0)
    for key, name in TO_NATIVE.items():
        if s[key][pre] > 0:  # held through the countdown (plan hold_before_go): press from frame 0
            events.append((0, 1, name))
        for e in analyze.edges(s, key, s["go_t"]):
            events.append((go_frame + round((e["t"] - s["go_t"]) * 2), int(e["rising"]), name))
    events.sort(key=lambda e: (e[0], e[1]))
    return ["0 Play 1"] + [f"{f} {k} {state}" for f, state, k in events]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("--go-frame", type=int, default=344)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    lines = replay_lines(args.run_dir, args.go_frame)
    args.output.write_text("\n".join(lines) + "\n")
    print(f"{len(lines)} lines -> {args.output}")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Convert a race-relative handling plan (plans/*.json) to a native --input-script.

Native race GO is the first completed source frame with ghost_yaris_start == 1
(345 for "0 Play 1", measured with native_series.py). A plan time `at` seconds
maps to source frame GO + round(at * 32).
"""
import argparse
import json
from pathlib import Path

NATIVE_KEYS = {"Up": "Up", "Down": "Down", "Left": "Left", "Right": "Right", "space": "Space",
               "s": "S", "d": "D", "c": "C"}


def convert(plan, go_frame, shift=None):
    shift = shift or {}
    events = []
    for action in plan["actions"]:
        for key in action["keys"]:
            at = float(action["at"]) + shift.get(action.get("label", ""), 0.0)
            down = go_frame + round(at * 32)
            up = go_frame + round((at + float(action["hold"])) * 32)
            events.append((down, 1, NATIVE_KEYS[key]))
            events.append((max(up, down + 1), 0, NATIVE_KEYS[key]))
    events.sort(key=lambda e: (e[0], e[1]))
    return ["0 Play 1"] + [f"{frame} {key} {state}" for frame, state, key in events]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("--go-frame", type=int, default=345)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    lines = convert(json.loads(args.plan.read_text()), args.go_frame)
    args.output.write_text("\n".join(lines) + "\n")
    print(f"{len(lines)} lines -> {args.output}")


if __name__ == "__main__":
    main()

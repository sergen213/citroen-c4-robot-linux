#!/usr/bin/env python3
"""Build a closed-loop "follow" plan for run_original.py from a native reference series of a
route script (native_series.py output) and the script itself.

Waypoints are the native positions and speed (arac_ivme) between --from-frame and --to-frame;
route-only keys (D transform, S jump/turbo) are placed at the arc length where the native
route pressed them; --segment FRAME0:FRAME1:MODE (full | turbo) overrides the speed governor.
"""
import argparse
import csv
import json
from pathlib import Path

import numpy as np

ROUTE_KEYS = {"D": "d", "S": "s"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference_csv", type=Path)
    parser.add_argument("script", type=Path)
    parser.add_argument("--from-frame", type=int, required=True)
    parser.add_argument("--to-frame", type=int, required=True)
    parser.add_argument("--segment", action="append", default=[])
    parser.add_argument("--turbo-from-ivme", type=float, default=300)
    parser.add_argument("--seconds", type=float, required=True, help="game-time budget after GO")
    parser.add_argument("--description", default="")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    rows = [r for r in csv.DictReader(open(args.reference_csv))
            if args.from_frame <= int(r["source_frame"]) <= args.to_frame]
    frame = np.array([float(r["source_frame"]) for r in rows])
    x = np.array([float(r["x"]) for r in rows])
    y = np.array([float(r["y"]) for r in rows])
    v = np.array([float(r["arac_ivme"]) for r in rows])
    s = np.concatenate([[0.0], np.cumsum(np.hypot(np.diff(x), np.diff(y)))])
    at = lambda f: float(np.interp(f, frame, s))
    events = []
    for line in args.script.read_text().splitlines():
        f, key, state = line.split()
        if key in ROUTE_KEYS and args.from_frame <= int(f) <= args.to_frame:
            events.append([round(at(int(f)), 1), ROUTE_KEYS[key], int(state)])
    segments = []
    for spec in args.segment:
        f0, f1, mode = spec.split(":")
        segments.append([round(at(int(f0)), 1), round(at(int(f1)), 1), mode])
    plan = {"description": args.description or f"follow {args.script.name} frames {args.from_frame}..{args.to_frame}",
            "reference": {"csv": str(args.reference_csv), "script": str(args.script),
                          "from_frame": args.from_frame, "to_frame": args.to_frame},
            "follow": {"waypoints": [[round(a, 1), round(b, 1), round(c, 2)] for a, b, c in zip(x, y, v)],
                       "events": events, "segments": segments, "turbo_from_ivme": args.turbo_from_ivme,
                       "end_s": round(float(s[-1]), 1)},
            "actions": [], "end": args.seconds}
    args.output.write_text(json.dumps(plan) + "\n")
    print(f"{len(x)} waypoints, {len(events)} events, {len(segments)} segments, path {s[-1]:.0f} units -> {args.output}")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Convert a native --input-script (e.g. a race_two_lap.input prefix) into a race-relative
original plan for run_original.py.

Native race GO acts in source frame 345, i.e. from 344*0.5 ticks; a script event at frame F
acts from F*0.5 ticks, so it maps to t = (F - 344) / 32 seconds after GO. Keys held before
GO (pressed before frame 345 and not released by then) become "hold_before_go".
"""
import argparse
import json
from pathlib import Path

TO_X = {"Up": "Up", "Down": "Down", "Left": "Left", "Right": "Right", "Space": "space", "S": "s",
        "D": "d", "C": "c"}


def convert(script, end_frame, go_frame=344):
    held, events = set(), []
    for line in Path(script).read_text().splitlines():
        f, key, state = line.split()
        f, state = int(f), int(state)
        if f > end_frame or key not in TO_X:
            continue
        if f <= go_frame:
            (held.add if state else held.discard)(TO_X[key])
            continue
        events.append([round((f - go_frame) / 32, 6), TO_X[key], state])
    return {"description": f"{Path(script).name} frames <= {end_frame}, rebased to race GO",
            "source_script": str(script), "end_frame": end_frame,
            "hold_before_go": sorted(held), "events": events, "end": round((end_frame - go_frame) / 32, 4)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("script", type=Path)
    parser.add_argument("--end-frame", type=int, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    plan = convert(args.script, args.end_frame)
    args.output.write_text(json.dumps(plan, indent=1) + "\n")
    print(f"{len(plan['events'])} events, hold_before_go={plan['hold_before_go']} -> {args.output}")


if __name__ == "__main__":
    main()

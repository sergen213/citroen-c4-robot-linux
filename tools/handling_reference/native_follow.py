#!/usr/bin/env python3
"""Closed-loop native counterpart of run_original.py's follow plans, by iterative re-simulation.

Starts from a route script prefix (frames < --start-frame) and then, every --chunk source
frames, runs the deterministic headless port to the current frame, feeds its state to the same
Follower controller used for the original, and appends the resulting key changes to the
script. Decisions are every chunk frames (the original decides every engine frame).
Output: the generated --input-script and a per-chunk CSV of the states seen.
"""
import argparse
import csv
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from native_series import run_one  # noqa: E402
from run_original import Follower  # noqa: E402

TO_NATIVE = {"Up": "Up", "Down": "Down", "Left": "Left", "Right": "Right", "s": "S", "d": "D", "space": "Space"}


class ScriptKeys:
    """Stands in for Xtest: key changes become script lines at the current frame. With tap > 0,
    a steering press is released again after tap frames (low-gain steering between the sparse
    native decisions; holding for a whole chunk made the car weave and lose speed)."""
    def __init__(self, lines, tap=0):
        self.lines, self.frame, self.tap = lines, 0, tap

    def key(self, name, down):
        self.lines.append(f"{self.frame} {TO_NATIVE[name]} {1 if down else 0}")
        if down and self.tap and name in ("Left", "Right"):
            self.lines.append(f"{self.frame + self.tap} {TO_NATIVE[name]} 0")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--route-script", type=Path, required=True)
    parser.add_argument("--start-frame", type=int, required=True)
    parser.add_argument("--end-frame", type=int, required=True)
    parser.add_argument("--chunk", type=int, default=8)
    parser.add_argument("--tap", type=int, default=0, help="release steering presses after N frames")
    parser.add_argument("--game-dir", default=str(Path(__file__).resolve().parents[2] / "work/original/app"))
    parser.add_argument("--output-script", type=Path, required=True)
    parser.add_argument("--output-csv", type=Path, required=True)
    args = parser.parse_args()
    plan = json.loads(args.plan.read_text())
    lines, held = [], set()
    for line in args.route_script.read_text().splitlines():
        f, key, state = line.split()
        if int(f) >= args.start_frame:
            break
        lines.append(line)
        if key in TO_NATIVE.values():
            (held.add if int(state) else held.discard)(key)
    lines += [f"{args.start_frame} {k} 0" for k in sorted(held)]
    keys = ScriptKeys(lines, args.tap)
    log = open(args.output_csv.with_suffix(".jsonl"), "w")
    follower = Follower(plan["follow"], keys, log)
    rows = []
    with tempfile.TemporaryDirectory(prefix="c4-native-follow-") as tmp:
        script = Path(tmp) / "follow.input"
        for frame in range(args.start_frame, args.end_frame + 1, args.chunk):
            lines.sort(key=lambda line: int(line.split()[0]))  # tap releases are appended ahead of time
            script.write_text("\n".join(lines) + "\n")
            row = run_one(args.binary, args.game_dir, str(script), frame, tmp)
            rows.append(row)
            keys.frame = frame
            if args.tap:
                follower.held -= {"Left", "Right"}  # taps already released themselves
            follower.update(frame * 0.5 / 16, row["x"], row["y"], row["pan"], row["arac_ivme"],
                            row["turbo_ekle_miktar"])
            if follower.done:
                break
    lines.sort(key=lambda line: int(line.split()[0]))
    args.output_script.write_text("\n".join(lines) + "\n")
    with open(args.output_csv, "w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    print(f"{len(rows)} chunks, {len(lines)} script lines -> {args.output_script}")


if __name__ == "__main__":
    main()

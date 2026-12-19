#!/usr/bin/env python3
"""Native script for a re-synchronized local comparison with a closed-loop original run.

The native route script runs unchanged up to --sync-frame (native position P). The original
run's sample nearest to P marks the original sync time; from there the original's own key
timeline (engine key array) is replayed, mapped to native frames
sync_frame + round((t_orig - t_sync) * 32). Keys held by the route at the sync frame are
released there and re-pressed if the original holds them.
"""
import argparse
import csv
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analyze  # noqa: E402
from replay_input import TO_NATIVE  # noqa: E402


def splice(route_script, reference_csv, run_dir, sync_frame):
    ref = {int(r["source_frame"]): r for r in csv.DictReader(open(reference_csv))}
    near = min(ref, key=lambda f: abs(f - sync_frame))
    px, py = float(ref[near]["x"]), float(ref[near]["y"])
    o = analyze.load_original(run_dir)
    after = np.where(o["t"] > o["go_t"])[0]
    k = after[int(np.argmin(np.hypot(o["x"][after] - px, o["y"][after] - py)))]
    t_sync = o["t"][k]
    lines, held = [], set()
    for line in Path(route_script).read_text().splitlines():
        f, key, state = line.split()
        if int(f) >= sync_frame:
            break
        lines.append(line)
        if key in TO_NATIVE.values():
            (held.add if int(state) else held.discard)(key)
    for key in sorted(held):
        lines.append(f"{sync_frame} {key} 0")
    events = []
    for col, name in TO_NATIVE.items():
        if o[col][k] > 0:
            events.append((sync_frame, 1, name))
        for e in analyze.edges(o, col, t_sync):
            events.append((sync_frame + round((e["t"] - t_sync) * 2), int(e["rising"]), name))
    events.sort(key=lambda e: (e[0], e[1]))
    lines += [f"{max(f, sync_frame)} {k} {s}" for f, s, k in events]
    info = {"sync_frame": sync_frame, "native_xy": [px, py], "original_sample": int(k),
            "original_t_go_s": float((t_sync - o["go_t"]) / 16),
            "original_xy": [float(o["x"][k]), float(o["y"][k])],
            "offset_units": float(np.hypot(o["x"][k] - px, o["y"][k] - py)),
            "native_ivme": float(ref[near]["arac_ivme"]), "original_ivme": float(o["arac_ivme"][k]),
            "native_pan": float(ref[near]["pan"]), "original_pan": float(o["pan"][k])}
    return lines, info


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("route_script", type=Path)
    parser.add_argument("reference_csv", type=Path)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("--sync-frame", type=int, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    lines, info = splice(args.route_script, args.reference_csv, args.run_dir, args.sync_frame)
    args.output.write_text("\n".join(lines) + "\n")
    print(info)


if __name__ == "__main__":
    main()

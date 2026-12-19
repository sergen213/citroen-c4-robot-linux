#!/usr/bin/env python3
"""Trajectory divergence between an original run and a native series driven by the same keys.

Time base: seconds of game time after an alignment point — race GO by default, or a splice
sync point (--sync-frame N: native frame N vs the original sample splice_input.py chose).
Divergence = first time the horizontal position gap exceeds --tolerance units (default 100,
about 0.1 s of travel at the route speed). Prints JSON: divergence time, per-step table and
the paired speed/heading/fuel/airborne values up to that point.
"""
import argparse
import csv
import json
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analyze  # noqa: E402

FIELDS = ["x", "y", "z", "pan", "arac_ivme", "turbo_ekle_miktar", "arac_turbo", "c4_eski_havazaman",
          "model_robot_ok", "collision_ok"]


def native_columns(path):
    rows = list(csv.DictReader(open(path)))
    out = {"frame": np.array([float(r["source_frame"]) for r in rows])}
    for f in FIELDS:
        out[f] = np.array([float(r[f]) for r in rows])
    return out


def compare(run_dir, native_csv, tolerance, step, sync_frame=None, sync_sample=None):
    o = analyze.load_original(run_dir)
    n = native_columns(native_csv)
    if sync_frame is None:
        t0o, t0n = o["go_t"], 344 * 0.5
    else:
        t0o, t0n = o["t"][sync_sample], sync_frame * 0.5
    to = (o["t"] - t0o) / 16
    tn = (n["frame"] * 0.5 - t0n) / 16
    t_end = min(to[-1], tn[-1])
    table, div = [], None
    for t in np.arange(max(0.0, tn[0]), t_end, step):
        row = {"t": round(float(t), 3)}
        for f in FIELDS:
            row["o_" + f] = float(np.interp(t, to, o[f])) if f in o else None
            row["n_" + f] = float(np.interp(t, tn, n[f]))
        row["gap"] = float(np.hypot(row["o_x"] - row["n_x"], row["o_y"] - row["n_y"]))
        table.append(row)
        if div is None and row["gap"] > tolerance:
            div = row["t"]
    return {"run": str(run_dir), "native": str(native_csv), "tolerance_units": tolerance,
            "alignment": "race GO" if sync_frame is None else f"sync native frame {sync_frame} / original sample {sync_sample}",
            "divergence_t_s": div, "table": table}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("native_csv", type=Path)
    parser.add_argument("--tolerance", type=float, default=100.0)
    parser.add_argument("--step", type=float, default=0.25)
    parser.add_argument("--sync-frame", type=int)
    parser.add_argument("--sync-sample", type=int)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    result = compare(args.run_dir, args.native_csv, args.tolerance, args.step, args.sync_frame, args.sync_sample)
    if args.output:
        args.output.write_text(json.dumps(result, indent=1) + "\n")
    print(json.dumps({k: v for k, v in result.items() if k != "table"}))
    for r in result["table"]:
        print(f"{r['t']:6.2f} gap {r['gap']:7.1f} | v {r['o_arac_ivme']:7.2f} {r['n_arac_ivme']:7.2f} | pan "
              f"{r['o_pan']:7.2f} {r['n_pan']:7.2f} | z {r['o_z']:8.1f} {r['n_z']:8.1f} | fuel "
              f"{r['o_turbo_ekle_miktar']:5.1f} {r['n_turbo_ekle_miktar']:5.1f} | air {r['o_c4_eski_havazaman']:.2f} "
              f"{r['n_c4_eski_havazaman']:.2f}")


if __name__ == "__main__":
    main()

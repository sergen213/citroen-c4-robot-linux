#!/usr/bin/env python3
"""Turbo, airborne and top-speed metrics on an original run and a spliced native series over the
same aligned window (see splice_input.py / divergence.py for the alignment).

  route_metrics.py RUN_DIR NATIVE.csv --sync-frame N --sync-sample K [--t0 S --t1 S] [--output F]
"""
import argparse
import json
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analyze  # noqa: E402
from divergence import native_columns  # noqa: E402


def series(t, v, turbo, air, z, fuel, keys_s=None):
    return {"t": t, "v": v, "turbo": turbo, "air": air, "z": z, "fuel": fuel}


def metrics(s, t0, t1):
    t, v = s["t"], s["v"]
    w = (t >= t0) & (t <= t1)
    out = {"max_ivme": float(v[w].max()), "t_of_max": float(t[w][np.argmax(v[w])])}
    on = w & (s["turbo"] > 1)
    if on.any():
        ti = np.where(on)[0]
        out["turbo_start_t"] = float(t[ti[0]])
        out["turbo_start_ivme"] = float(v[ti[0]])
        bands = {}
        for lo, hi in [(120, 200), (200, 280), (280, 350), (350, 440)]:
            sel = on & (v > lo) & (v < hi - 0.5) & (s["air"] == 0)
            if sel.sum() >= 4:
                bands[f"{lo}-{hi}"] = float(np.polyfit(t[sel], v[sel], 1)[0])
        out["turbo_rate_ivme_per_s_by_band"] = bands
        # Consumption only (pickups add fuel in one step). Median per-step rate: the asynchronous
        # original reader sometimes lands two script updates in one row and none in the next.
        df, dt = np.diff(s["fuel"][ti]), np.diff(t[ti])
        use = (df < 0) & (dt > 0)
        out["fuel_use_per_s"] = float(np.median(df[use] / dt[use])) if use.any() else None
        for cap in (350, 440):
            hit = np.where(on & (v >= cap - 0.01))[0]
            if len(hit):
                out[f"time_to_{cap}_s_from_turbo_start"] = float(t[hit[0]] - t[ti[0]])
    for lv in (300, 320, 340, 349.9):
        hit = np.where(w & (v >= lv))[0]
        if len(hit):
            out[f"t_reach_{lv}"] = float(t[hit[0]])
    air = np.where(w & (s["air"] > 0))[0]
    if len(air):
        a0, a1 = air[0], air[-1]
        out["air"] = {"takeoff_t": float(t[a0] - (t[a0] - t[a0 - 1])), "takeoff_ivme": float(v[a0 - 1]),
                      "takeoff_z": float(s["z"][a0 - 1]), "landing_t": float(t[a1 + 1]),
                      "airtime_s": float(t[a1 + 1] - t[a0 - 1]), "max_havazaman": float(s["air"][air].max()),
                      "z_drop": float(s["z"][a0 - 1] - s["z"][air].min()),
                      "ivme_during_air_change": float(v[a1] - v[a0]),
                      "ivme_0p25s_after_landing": float(np.interp(t[a1 + 1] + 0.25, t, v))}
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("native_csv", type=Path)
    parser.add_argument("--sync-frame", type=int, required=True)
    parser.add_argument("--sync-sample", type=int, required=True)
    parser.add_argument("--t0", type=float, default=0.0)
    parser.add_argument("--t1", type=float, default=1e9)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    o = analyze.load_original(args.run_dir)
    n = native_columns(args.native_csv)
    to = (o["t"] - o["t"][args.sync_sample]) / 16
    tn = (n["frame"] - args.sync_frame) * 0.5 / 16
    t1 = min(args.t1, to[-1], tn[-1])
    res = {"alignment": f"native frame {args.sync_frame} = original sample {args.sync_sample}", "window_s": [args.t0, t1],
           "original": metrics(series(to, o["arac_ivme"], o["arac_turbo"], o["c4_eski_havazaman"], o["z"],
                                      o["turbo_ekle_miktar"]), args.t0, t1),
           "native": metrics(series(tn, n["arac_ivme"], n["arac_turbo"], n["c4_eski_havazaman"], n["z"],
                                    n["turbo_ekle_miktar"]), args.t0, t1)}
    if args.output:
        args.output.write_text(json.dumps(res, indent=1) + "\n")
    print(json.dumps(res, indent=1))


if __name__ == "__main__":
    main()

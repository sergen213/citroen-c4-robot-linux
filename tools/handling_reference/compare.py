#!/usr/bin/env python3
"""Compare original runs (mean +/- spread) with the native series for one plan.

  compare.py --kind straight --native NATIVE.csv SCRIPT.input --original RUN1 RUN2 ... --out DIR

Writes DIR/<kind>-metrics.json, DIR/<kind>-table.md, DIR/<kind>-*.csv and DIR/<kind>.png.
A metric "matches" when the native value lies inside the original min..max widened by
the larger of 3 % and the original standard deviation (run-to-run noise floor).
"""
import argparse
import json
import math
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analyze  # noqa: E402


def flatten(d, prefix=""):
    out = {}
    for k, v in d.items():
        key = f"{prefix}{k}"
        if isinstance(v, dict):
            out.update(flatten(v, key + "."))
        elif isinstance(v, list):
            for i, item in enumerate(v):
                if isinstance(item, dict):
                    out.update(flatten(item, f"{key}[{i}]."))
        elif isinstance(v, (int, float)) and not isinstance(v, bool) and v is not None and not math.isnan(v):
            out[key] = float(v)
    return out


# Native input resolution is one 32 Hz frame, so a replayed key edge can sit up to 1/64 s from
# the original edge. Absolute replay tolerance per metric family = rate x 1/32 s, rounded up:
# speed var ~30-45 ivme/s -> 1.5; heading ~65 deg/s -> 2.5; steering ramp 166 %/s -> 6.
# Measured: replayed holds carried a consistent +0.017 s rounding (steer segment 0: yon peak
# +2.8 = 166 %/s x 0.017 s, peak heading rate +2.7 deg/s), so borderline excess is input timing.
def quantum_tolerance(metric, value):
    leaf = metric.split(".")[-1] if not metric.split(".")[-1].replace("-", "").replace(".", "").isdigit() else metric
    if metric.startswith("boost_ivme"):
        return 8.0  # boosted acceleration ~490 ivme/s x 1/64 s
    if "start_turbo" in metric:
        return 1.0  # start_turbo decays 24/s; peak also seen at ~33 Hz frame resolution
    if "heading_rate" in metric:
        return 3.0
    if "heading_change" in metric:
        return 2.5
    if "slip" in metric:
        return 1.0
    if "yon" in leaf and not leaf.endswith("_s"):
        return 6.0
    if metric.endswith("_s") or metric.endswith(".t_s"):
        return 1 / 32 + 1 / 33
    if "ivme" in metric or "start_turbo" in metric:
        return 1.5
    return 0.03 * abs(value)


# Outcomes that depend on wall contacts (the handbrake turn and the robot run in the
# boost/wall plan end against walls in some runs): reported, not scored.
def contact_dependent(kind, metric):
    return (metric.startswith(("handbrake", "steer_segments[7]", "collisions_after_go"))
            or (kind == "bwr" and metric.startswith(("robot_run_", "held_run_end"))))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kind", required=True)
    parser.add_argument("--native", nargs=2, required=True)
    parser.add_argument("--original", nargs="+", required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--replay", type=Path,
                        help="dir with <run>.input/<run>-series.csv native replays of each original run's key timeline")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    native = analyze.load_native(*args.native)
    originals = [analyze.load_original(r) for r in args.original]
    nat = analyze.analyze(native, args.kind)
    orig = [analyze.analyze(o, args.kind) for o in originals]
    analyze.write_csv(native, args.out / f"{args.kind}-native.csv")
    for path, o in zip(args.original, originals):
        analyze.write_csv(o, args.out / f"{args.kind}-original-{Path(path).name}.csv")
    nflat = flatten(nat["metrics"])
    oflat = [flatten(o["metrics"]) for o in orig]
    # One original frame (median time_step) is the time quantum of every original event.
    frame_s = float(np.median([o["timing"]["time_step_ticks_median"] for o in orig])) / 16
    # Native series may be sampled every N source frames; events are then quantized to N/32 s.
    native_step_s = float(np.median(np.diff(native["frame"]))) / 32 if len(native["frame"]) > 1 else 1 / 32
    frame_s = max(frame_s, native_step_s)
    rows = []
    for key in sorted(set().union(*oflat) | set(nflat)):
        vals = [f[key] for f in oflat if key in f]
        row = {"metric": key, "native": nflat.get(key), "original_runs": vals}
        if vals:
            mean, lo, hi = float(np.mean(vals)), min(vals), max(vals)
            sd = float(np.std(vals, ddof=1)) if len(vals) > 1 else 0.0
            tol = max(0.03 * abs(mean), sd)
            if key.endswith("_s") or key.endswith(".t_s"):
                tol = max(tol, frame_s)
            row.update(original_mean=mean, original_min=lo, original_max=hi, original_sd=sd, tolerance=tol)
            if key.split(".")[-1] in ("accel_press_after_go_s", "accel_hold_s", "boost_press_after_go_s",
                                      "robot_press_after_go_s", "press_after_go_s", "hold_s") or key.endswith("press_after_go_s"):
                row["category"] = "input timing (harness), not physics"
                row["diff"] = row["native"] - mean if row["native"] is not None else None
            elif row["native"] is not None:
                row["diff"] = row["native"] - mean
                row["rel_diff"] = row["diff"] / mean if mean else None
                row["match"] = lo - tol <= row["native"] <= hi + tol
        rows.append(row)
    replay_pairs = []
    if args.replay:
        for path, of in zip(args.original, oflat):
            name = Path(path).name
            series, script = args.replay / f"{name}-series.csv", args.replay / f"{name}.input"
            if series.exists():
                rs = analyze.load_native(series, script)
                replay_pairs.append((name, of, flatten(analyze.analyze(rs, args.kind)["metrics"]), rs))
        for row in rows:
            diffs = [rf[row["metric"]] - of[row["metric"]] for _, of, rf, _ in replay_pairs
                     if row["metric"] in of and row["metric"] in rf]
            if diffs and "original_mean" in row:
                row["replay_paired_diffs"] = diffs
                row["replay_mean_diff"] = float(np.mean(diffs))
                row["replay_max_abs_diff"] = float(np.max(np.abs(diffs)))
                row["replay_tolerance"] = max(row["tolerance"], quantum_tolerance(row["metric"], row["original_mean"]))
                if "category" not in row:
                    row["replay_match"] = row["replay_max_abs_diff"] <= row["replay_tolerance"]
    for row in rows:
        if contact_dependent(args.kind, row["metric"]) and "category" not in row:
            row["category"] = "wall-contact dependent, reported not scored"
            row.pop("match", None)
            row.pop("replay_match", None)
    result = {"kind": args.kind, "native_timing": nat["timing"], "original_timing": [o["timing"] for o in orig],
              "original_constants": orig[0].get("constants"), "original_runs": args.original, "rows": rows,
              "native_metrics": nat["metrics"], "original_metrics": [o["metrics"] for o in orig]}
    (args.out / f"{args.kind}-metrics.json").write_text(json.dumps(result, indent=1) + "\n")

    def fmt(v):
        return "—" if v is None else f"{v:.3f}" if abs(v) < 1000 else f"{v:.0f}"
    lines = [f"| metric | original mean ± sd (min..max, n) | native (plan timeline) | diff | match | "
             f"replay paired diff mean (max abs, n) | replay match |", "|---|---|---|---|---|---|---|"]
    for r in rows:
        if "original_mean" in r:
            rep = (f"{fmt(r['replay_mean_diff'])} ({fmt(r['replay_max_abs_diff'])}, {len(r['replay_paired_diffs'])})"
                   if "replay_mean_diff" in r else "—")
            rmatch = "yes" if r.get("replay_match") else "NO" if "replay_match" in r else "—"
            lines.append(f"| {r['metric']} | {fmt(r['original_mean'])} ± {fmt(r['original_sd'])} "
                         f"({fmt(r['original_min'])}..{fmt(r['original_max'])}, {len(r['original_runs'])}) | "
                         f"{fmt(r['native'])} | {fmt(r.get('diff'))} | {'yes' if r.get('match') else 'NO' if 'match' in r else ('input' if 'input' in r.get('category', '') else 'contact') if 'category' in r else '—'} | {rep} | {rmatch} |")
        else:
            lines.append(f"| {r['metric']} | — | {fmt(r['native'])} | — | — |")
    (args.out / f"{args.kind}-table.md").write_text("\n".join(lines) + "\n")

    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    for series in originals + [native]:
        series["world_speed"], series["heading_rate"] = analyze.speed_units(series)
    panels = [("arac_ivme", "arac_ivme (speed var)"), ("world_speed", "world speed (units/s)"),
              ("c4_leftright_yon", "steering yon %"), ("pan", "heading pan (deg)")]
    fig, axes = plt.subplots(len(panels), 1, figsize=(11, 11), sharex=True)
    t_end = float((native["t"][-1] - native["go_t"]) / 16)
    for ax, (name, label) in zip(axes, panels):
        for path, o in zip(args.original, originals):
            t = (o["t"] - o["go_t"]) / 16
            keep = (t >= -0.5) & (t <= t_end)
            ax.plot(t[keep], o[name][keep], lw=1, alpha=0.8, label=f"original {Path(path).name}")
        t = (native["t"] - native["go_t"]) / 16
        ax.plot(t, native[name], "k--", lw=1.2, label="native (plan timeline)")
        for rname, _, _, rs in replay_pairs:
            rs.setdefault("world_speed", analyze.speed_units(rs)[0])
            ax.plot((rs["t"] - rs["go_t"]) / 16, rs[name], ":", lw=1, label=f"native replay {rname}")
        ax.set_ylabel(label)
        ax.grid(alpha=0.3)
    axes[0].legend(fontsize=7)
    axes[-1].set_xlabel("seconds after race GO (game time)")
    fig.suptitle(f"Handling reference: {args.kind}")
    fig.tight_layout()
    fig.savefig(args.out / f"{args.kind}.png", dpi=90)
    n_match = sum(1 for r in rows if r.get("match"))
    n_cmp = sum(1 for r in rows if "match" in r)
    r_match = sum(1 for r in rows if r.get("replay_match"))
    r_cmp = sum(1 for r in rows if "replay_match" in r)
    print(f"{args.kind}: plan-timeline {n_match}/{n_cmp} match; replay {r_match}/{r_cmp} match -> {args.out}")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Compare two tools/benchmark_native.py summaries (before/after) as a markdown table.

Medians of ok runs per configuration and phase; also checks that every ok run in both
summaries has the same reported source dictionaries per configuration.
Usage: tools/perf_compare.py BEFORE/summary.json AFTER/summary.json [--phase warm] > out.md
"""

import argparse
import json
from pathlib import Path
import statistics
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import benchmark_native as bench  # noqa: E402

COLUMNS = (("avg_fps", "avg FPS", 1), ("low_1pct_fps", "1% low", 1), ("low_0_1pct_fps", "0.1% low", 1),
           ("p99_ms", "p99 ms", 2), ("median_ms", "median ms", 2), ("vk_gpu_p95_ms", "VK GPU p95 ms", 2),
           ("draw_calls_per_frame", "draws/f", 0))


def load(path):
    summary = json.loads(Path(path).read_text(encoding="utf-8"))
    for run in summary["runs"]:
        run["metrics"] = bench.run_metrics(run)
    return summary


def medians(summary, name, phase):
    ok = [r["metrics"] for r in summary["runs"] if r["configuration"] == name and r["phase"] == phase and r["ok"]]
    return len(ok), {key: statistics.median(v) if (v := [m[key] for m in ok if m[key] is not None]) else None
                     for key, _, _ in COLUMNS}


def source_digests(summary, name):
    return {json.dumps(bench.source_tuple(r["diagnostics"]), sort_keys=True)
            for r in summary["runs"] if r["configuration"] == name and r["ok"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before")
    parser.add_argument("after")
    parser.add_argument("--phase", default="warm", choices=("cold", "warm"))
    args = parser.parse_args()
    before, after = load(args.before), load(args.after)
    cell = lambda v, d: "–" if v is None else f"{v:.{d}f}"
    print(f"Before `{before['runtime']}` ({before['runtime_sha256'][:12]}), after `{after['runtime']}` "
          f"({after['runtime_sha256'][:12]}); {args.phase} runs, medians of ok runs.\n")
    print("| config | runs b/a | " + " | ".join(f"{label} before | after" for _, label, _ in COLUMNS)
          + " | source dicts |")
    print("|" + "---|" * (2 + 2 * len(COLUMNS) + 1))
    for name in dict.fromkeys(r["configuration"] for r in before["runs"]):
        nb, mb = medians(before, name, args.phase)
        na, ma = medians(after, name, args.phase)
        digests_before, digests_after = source_digests(before, name), source_digests(after, name)
        same = "equal" if digests_before and digests_before == digests_after and len(digests_before) == 1 else "DIFFERENT"
        print(f"| {name} | {nb}/{na} | " + " | ".join(f"{cell(mb[k], d)} | {cell(ma[k], d)}" for k, _, d in COLUMNS)
              + f" | {same} |")


if __name__ == "__main__":
    main()

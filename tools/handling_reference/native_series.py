#!/usr/bin/env python3
"""Native handling time series: run the headless port once per sample tick.

The headless runtime reports only end-of-run state, so a series of N samples is
N deterministic runs of the same input script stopped at increasing
--source-frames. Output CSV: one row per sampled source frame.

Example:
  python3 tools/handling_reference/native_series.py --binary BIN \
      --script tests.input --frames 340:700:4 --output out.csv
"""
import argparse
import concurrent.futures
import csv
import json
import os
from pathlib import Path
import subprocess
import tempfile

FIELDS = ["arac_ivme", "arac_vites_no", "c4_leftright_yon", "c4_eski_havazaman",
          "c4_guncel_havazaman", "collision_ok", "crash_miktar", "crash_hedef",
          "turbo_ekle_miktar", "arac_turbo", "start_turbo", "model_robot_ok",
          "robot_percent", "arac_durum_tip", "ghost_yaris_start", "game_over_ok",
          "t_oyun_zaman", "hud_speed", "arac_gidis_pan", "body_skill2"]


def run_one(binary, game_dir, script, frames, tmp):
    out = Path(tmp) / f"d{frames}.json"
    subprocess.run([binary, "--game-dir", game_dir, "--headless", "--input-script", script,
                    "--source-frames", str(frames), "--diagnostics-json", str(out)],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True, timeout=600)
    game = json.loads(out.read_text())["game"]
    out.unlink()
    row = {"source_frame": frames, "phase": game["phase"]}
    for name in FIELDS:
        row[name] = game.get(name)
    row["x"], row["y"], row["z"] = game["body_position"]
    row["pan"], row["tilt"], row["roll"] = game["body_angles"]
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True)
    parser.add_argument("--game-dir", default=str(Path(__file__).resolve().parents[2] / "work/original/app"))
    parser.add_argument("--script", required=True)
    parser.add_argument("--frames", required=True, help="start:stop:step (stop inclusive) or comma list")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    if ":" in args.frames:
        start, stop, step = (int(v) for v in args.frames.split(":"))
        frames = list(range(start, stop + 1, step))
    else:
        frames = [int(v) for v in args.frames.split(",")]
    binary = os.path.abspath(args.binary)
    game_dir = os.path.abspath(args.game_dir)
    script = os.path.abspath(args.script)
    with tempfile.TemporaryDirectory(prefix="c4-native-series-") as tmp:
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            rows = list(pool.map(lambda f: run_one(binary, game_dir, script, f, tmp), frames))
    rows.sort(key=lambda r: r["source_frame"])
    Path(args.output).parent.mkdir(parents=True, exist_ok=True)
    with open(args.output, "w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    print(f"{len(rows)} rows -> {args.output}")


if __name__ == "__main__":
    main()

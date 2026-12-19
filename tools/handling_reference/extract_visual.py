#!/usr/bin/env python3
"""Crop the 640x480 original game window from a run's race captures and index each crop with
the sampled state at that moment: race clock (t_oyun_zaman ticks / 16 = HUD seconds), position,
heading, speed variable, and the native race_two_lap frame the follower was targeting
(waypoint index -> reference frame).

  extract_visual.py RUN_DIR OUT_DIR [--ref-first-frame 641 --ref-step 8]
"""
import argparse
import csv
import json
from pathlib import Path
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analyze  # noqa: E402

WINDOW = (321, 267, 961, 747)  # measured bounding box of the 640x480 game window in the 1280x960 display


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("out_dir", type=Path)
    parser.add_argument("--ref-first-frame", type=int, default=641)
    parser.add_argument("--ref-step", type=int, default=8)
    args = parser.parse_args()
    o = analyze.load_original(args.run_dir)
    rows = [l.split(",") for l in (args.run_dir / "handling-samples.csv").read_text().splitlines()
            if l.startswith(("H,", "S,"))]
    header = rows[0]
    clock = np.array([float(r[header.index("t_oyun_zaman")]) / 1024 for r in rows[1:] if len(r) == len(header)])
    t_go = (o["t"] - o["go_t"]) / 16
    follow = [json.loads(l) for l in open(args.run_dir / "follower.jsonl")]
    ft, fidx = np.array([d["t"] for d in follow]), np.array([d["idx"] for d in follow])
    run = json.loads((args.run_dir / "run.json").read_text())
    args.out_dir.mkdir(parents=True, exist_ok=True)
    index = []
    for cap in run["captures"]:
        if "go_relative" not in cap or not (args.run_dir / cap["file"]).exists():
            continue
        t = cap["go_relative"]
        i = int(np.argmin(np.abs(t_go - t)))
        j = int(np.argmin(np.abs(ft - t))) if len(ft) else None
        name = f"orig-go{t:07.2f}.png"
        Image.open(args.run_dir / cap["file"]).crop(WINDOW).save(args.out_dir / name)
        hud = clock[i] / 16
        index.append({"file": name, "t_after_go_s": round(t, 2), "hud_clock_s": round(hud, 2),
                      "hud_clock": f"{int(hud // 60):02d}:{hud % 60:05.2f}", "lap": 1,
                      "x": round(float(o["x"][i]), 1), "y": round(float(o["y"][i]), 1), "z": round(float(o["z"][i]), 1),
                      "pan": round(float(o["pan"][i]), 2), "arac_ivme": round(float(o["arac_ivme"][i]), 2),
                      "robot": int(o["model_robot_ok"][i]),
                      "native_target_frame": None if j is None else args.ref_first_frame + args.ref_step * int(fidx[j])})
    with open(args.out_dir / "index.csv", "w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(index[0]))
        writer.writeheader()
        writer.writerows(index)
    print(f"{len(index)} crops -> {args.out_dir}")


if __name__ == "__main__":
    main()

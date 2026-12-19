#!/usr/bin/env python3
"""Summarise c4-world-audit output into clustered findings and a checkpoint table.

Usage: report.py AUDIT_DIR TRAJECTORY.tsv RECEIPT.json > AUDIT_DIR/report.json
"""
import csv
import json
import math
import sys

GATES = [  # ghost_car.wdl:144-154 chpoints_koor
    (16811.617, 52681.492, 16126.169, 53152.059),
    (-19825.926, 45132.727, -19085.248, 45219.867),
    (-43974.715, -30874.541, -45091.395, -31609.875),
    (-6221.184, -22568.174, -6782.038, -22119.979),
    (27881.670, -32164.383, 27565.885, -32102.354),
]


def rows(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def cluster(events, radius=400.0):
    """Group (x, y, payload) events whose XY lies within radius of the cluster seed."""
    out = []
    for x, y, p in events:
        for c in out:
            if math.hypot(c["x"] - x, c["y"] - y) < radius:
                c["n"] += 1
                c["items"].add(p)
                break
        else:
            out.append({"x": x, "y": y, "n": 1, "items": {p}})
    return [{"x": round(c["x"]), "y": round(c["y"]), "samples": c["n"], "what": sorted(c["items"])} for c in out]


def main():
    audit, traj_path, receipt_path = sys.argv[1:4]
    floor = rows(f"{audit}/floor.tsv")
    walls = rows(f"{audit}/walls.tsv")
    lateral = rows(f"{audit}/lateral.tsv")
    traj = rows(traj_path)
    receipt = json.load(open(receipt_path))
    report = {}

    steps, holes, mism = [], [], []
    for r in floor:
        cls = r["class"]
        x, y = float(r["x"]), float(r["y"])
        if "height_step" in cls:
            dz = float(cls.split("height_step:")[1].split(";")[0])
            steps.append((x, y, f'{r["area"]} {r["box_entity"].split("[")[1].split("|")[0]} dz={dz:+.0f} traj_z={float(r["traj_z"]):.0f}'))
        if "hole" in cls:
            holes.append((x, y, r["area"]))
        if "traj_z_mismatch" in cls:
            mism.append((x, y, f'{r["area"]} rest={r["box_rest_z"]} traj={r["traj_z"]}'))
    report["height_step_clusters"] = cluster(steps)
    report["hole_clusters"] = cluster(holes)
    report["traj_z_mismatch_clusters"] = cluster(mism)

    for kind in ("forward", "lateral"):
        for verdict in ("invisible", "box_overhang", "visible"):
            ev = [(float(w["x"]), float(w["y"]), f'{w["area"]} {w["entity"].split("[")[1].split("|")[0]} {w["flags"]}')
                  for w in walls if w["probe"] == kind and w["verdict"] == verdict]
            report[f"{kind}_walls_{verdict}_clusters"] = cluster(ev)
    centre = [(float(w["x"]), float(w["y"]), f'{w["area"]} {w["entity"].split("[")[1].split("|")[0]} {w["verdict"]}')
              for w in walls if w["probe"] == "forward" and float(w["lateral"]) == 0.0]
    report["forward_centre_wall_clusters"] = cluster(centre)

    ends = {}
    for r in lateral:
        for side in ("left_end", "right_end"):
            key = r[side].split(":")[0]
            if key == "wall":
                key += ":" + r[side].split("[")[1].split("|")[0] if "[" in r[side] else ""
            ends.setdefault(r["area"], {}).setdefault(key, 0)
            ends[r["area"]][key] += 1
    report["lateral_corridor_ends_by_area"] = ends
    widths = {}
    narrow = []
    for r in lateral:
        w = float(r["left_extent"]) + float(r["right_extent"])
        widths.setdefault(r["area"], []).append(w)
        if w < 300 and "wall" in r["left_end"] + r["right_end"]:
            narrow.append((float(r["x"]), float(r["y"]), f'{r["area"]} width={w:.0f}'))
    report["corridor_width_by_area"] = {
        a: {"samples": len(v), "min": min(v), "median": sorted(v)[len(v) // 2]} for a, v in widths.items()}
    report["narrow_corridor_clusters_under_300"] = cluster(narrow)
    report["lateral_floor_edge_within_250"] = [
        {"frame": int(r["frame"]), "x": round(float(r["x"])), "y": round(float(r["y"])), "area": r["area"],
         "left": f'{r["left_extent"]} {r["left_end"].split("[")[0]}', "right": f'{r["right_extent"]} {r["right_end"].split("[")[0]}'}
        for r in lateral
        if (r["left_end"] == "no_floor" and float(r["left_extent"]) < 250) or
           (r["right_end"] == "no_floor" and float(r["right_extent"]) < 250)]

    # Native gate events: checkpoint column increments (and the 9 -> 0 finish).
    events, prev = [], 0
    for t in traj:
        c = int(t["checkpoint"])
        if c != prev:
            events.append((int(t["frame"]), prev, float(t["x"]), float(t["y"])))
            prev = c
    gates = []
    ghost = {int(g["gate"]): g for g in rows(f"{audit}/gates.tsv")}
    for frame, gate_no, x, y in events:
        ax, ay, bx, by = GATES[gate_no % 5]
        w = math.hypot(bx - ax, by - ay)
        t = ((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / (w * w)
        d = ((bx - ax) * (y - ay) - (by - ay) * (x - ax)) / w
        gates.append({"event": gate_no, "gate": gate_no % 5, "frame": frame, "x": round(x, 1), "y": round(y, 1),
                      "along_gate_t": round(t, 3), "signed_offset_from_line": round(d, 1)})
    finish = receipt.get("finish_frame")
    report["native_gate_events"] = gates
    report["native_gate_order_ok"] = [g["event"] for g in gates] == list(range(10)) or \
        [g["event"] for g in gates][:10] == list(range(10))
    report["receipt_finish_frame"] = finish
    report["gate_geometry"] = [{k: ghost[i][k] for k in ("gate", "ax", "ay", "bx", "by", "width", "heading", "line_floor_points",
                                                        "line_holes", "min_floor_z", "max_floor_z", "ghost_cross_records")}
                               for i in sorted(ghost)]
    json.dump(report, sys.stdout, indent=1)
    sys.stdout.write("\n")


if __name__ == "__main__":
    main()

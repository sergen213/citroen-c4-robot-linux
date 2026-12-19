#!/usr/bin/env python3
"""Handling metrics from original sampler runs and native headless series.

Common time base: original engine ticks (1/16 s). Original rows integrate the
engine's own time_step (the value the WDL `time` multiplies); native rows are
0.5 tick per 32 Hz source frame. A key that is first seen in original frame k is
active over (T[k-1], T[k]]; a native script event at frame F is active from F*0.5
ticks. Both use the start of that interval as the event time.

Usage:
  analyze.py original RUN_DIR [--out-csv F]           -> JSON metrics on stdout
  analyze.py native SERIES.csv SCRIPT.input [--out-csv F]
"""
import argparse
import csv
import json
import math
from pathlib import Path

import numpy as np

KEYS = ["key_cuu", "key_cud", "key_cul", "key_cur", "key_space", "key_s", "key_d"]
NATIVE_KEY = {"Up": "key_cuu", "Down": "key_cud", "Left": "key_cul", "Right": "key_cur",
              "Space": "key_space", "S": "key_s", "D": "key_d"}
Q10 = 1024.0


def load_original(run_dir):
    run_dir = Path(run_dir)
    header, rows, notes = None, [], []
    for line in (run_dir / "handling-samples.csv").read_text().splitlines():
        if line.startswith("#"):
            notes.append(line[2:])
        elif line.startswith("H,"):
            header = line.split(",")
        elif line.startswith("S,") and header:
            fields = line.split(",")
            if len(fields) == len(header):
                rows.append(fields)
    col = {name: i for i, name in enumerate(header)}

    def column(name, scale=Q10):
        return np.array([float(r[col[name]]) / scale if r[col[name]] != "NA" else np.nan for r in rows])

    frame = column("frame", 1)
    step = column("time_step")
    gap = np.diff(frame, prepend=frame[0] - 1)
    # A missed frame (gap > 1) is filled with the current time_step per missing frame.
    dt = step * np.maximum(gap, 1)
    s = {"source": "original", "frame": frame, "dt": dt, "t": np.cumsum(dt), "missed_frames": int((gap > 1).sum()),
         "max_gap": int(gap.max()), "qpc_s": column("qpc", 1) / 1e7}
    for name in ["arac_ivme", "arac_vites_no", "c4_leftright_yon", "c4_eski_havazaman", "collision_ok", "crash_miktar",
                 "start_turbo", "arac_turbo", "turbo_ekle_miktar", "model_robot_ok", "arac_durum_tip",
                 "ghost_yaris_start", "time_step", "time_frame", "total_ticks", "fps_min", "fps_max", "freeze_mode",
                 "x", "y", "z", "pan", "tilt", "roll", "robot_action_no"] + KEYS:
        s[name] = column(name)
    s["constants"] = {n: float(rows[-1][col[n]]) / Q10 for n in
                      ["arac_max_hiz", "fe_max_donmehiz", "fe_hiz_donmeazal", "fe_yol_tutusmik", "fe_donmeivme_time",
                       "fe_toparlaivme_time", "fe_hiz_tutusazal", "fe_hiz_gazbirak", "yercekimi_gucu", "fps_min",
                       "fps_max"]}
    run = json.loads((run_dir / "run.json").read_text())
    s["run_status"] = run.get("status")
    s["events_sent"] = [e for e in run.get("events_sent", []) if "key" in e]
    go_index = int(np.argmax(s["ghost_yaris_start"] > 0))
    s["go_t"] = s["t"][go_index - 1] if go_index > 0 else s["t"][0]
    return s


def load_native(series_csv, script):
    rows = list(csv.DictReader(open(series_csv)))
    frame = np.array([float(r["source_frame"]) for r in rows])
    s = {"source": "native", "frame": frame, "t": frame * 0.5, "dt": np.diff(frame * 0.5, prepend=frame[0] * 0.5 - 0.5),
         "missed_frames": 0, "max_gap": int(np.diff(frame).max()) if len(frame) > 1 else 1}
    for name in ["arac_ivme", "arac_vites_no", "c4_leftright_yon", "c4_eski_havazaman", "collision_ok", "crash_miktar",
                 "start_turbo", "arac_turbo", "turbo_ekle_miktar", "model_robot_ok", "arac_durum_tip",
                 "ghost_yaris_start", "x", "y", "z", "pan", "tilt", "roll"]:
        s[name] = np.array([float(r[name]) if r[name] not in ("", "None") else np.nan for r in rows])
    # Key state per sample from the script: event at frame F is active in samples N >= F+1.
    events = []
    for line in Path(script).read_text().splitlines():
        f, key, state = line.split()
        if key in NATIVE_KEY:
            events.append((int(f), NATIVE_KEY[key], int(state)))
    for name in KEYS:
        s[name] = np.zeros(len(frame))
    for f, name, state in sorted(events):
        s[name][frame >= f + 1] = state
    s["key_events_frames"] = events
    # GO happens during the first flagged source frame F: interval ((F-1)*0.5, F*0.5] ticks.
    # Series start at the bisected GO frame (345), so the first flagged sample is F itself.
    go_index = int(np.argmax(s["ghost_yaris_start"] > 0))
    s["go_t"] = (frame[go_index] - 1) * 0.5
    return s


def edges(s, key, after=0.0):
    """Start times (ticks) and sample indices of rising and falling edges of key.
    Native edges come from the script (event at frame F acts from F*0.5 ticks), so sparse
    native sampling does not quantize them."""
    if "key_events_frames" in s:
        out = []
        for f, name, state in sorted(s["key_events_frames"]):
            if name == key and f * 0.5 >= after:
                out.append({"rising": bool(state), "t": f * 0.5, "i": int(np.searchsorted(s["frame"], f + 1))})
        return out
    v = s[key] > 0
    out = []
    for i in range(1, len(v)):
        if v[i] != v[i - 1]:
            start = s["t"][i] - s["dt"][i]
            if start >= after:
                out.append({"rising": bool(v[i]), "t": float(start), "i": i})
    return out


def interp_time(t, y, level, rising=True):
    for i in range(1, len(y)):
        if (rising and y[i - 1] < level <= y[i]) or (not rising and y[i - 1] > level >= y[i]):
            return float(t[i - 1] + (level - y[i - 1]) * (t[i] - t[i - 1]) / (y[i] - y[i - 1]))
    return None


def path_length(s, a, b):
    x, y = s["x"][a:b + 1], s["y"][a:b + 1]
    return float(np.sum(np.hypot(np.diff(x), np.diff(y))))


def window(s, t0, t1):
    return np.where((s["t"] > t0) & (s["t"] <= t1))[0]


def rate(s, name, idx):
    """Least-squares d(name)/dt in units per second over sample indices idx (end-of-step times)."""
    if len(idx) < 2:
        return None
    t = s["t"][idx] / 16.0
    return float(np.polyfit(t, s[name][idx], 1)[0])


def clean(s, idx):
    return idx[(s["collision_ok"][idx] == 0) & (s["c4_eski_havazaman"][idx] == 0)]


def speed_units(s):
    """World speed (units/s) and heading rate (deg/s) per sample, central differences."""
    t = s["t"] / 16.0
    vx, vy = np.gradient(s["x"], t), np.gradient(s["y"], t)
    pan = np.unwrap(np.radians(s["pan"]))
    return np.hypot(vx, vy), np.degrees(np.gradient(pan, t))


def slip_deg(s):
    """Angle between the travel direction (position derivative) and the heading pan, degrees.
    Reverse travel is folded so a straight reverse reads 0. NaN below 50 units/s."""
    t = s["t"] / 16.0
    vx, vy = np.gradient(s["x"], t), np.gradient(s["y"], t)
    travel = np.degrees(np.arctan2(vy, vx))
    d = (travel - s["pan"] + 180) % 360 - 180
    d = np.where(np.abs(d) > 90, d - np.sign(d) * 180, d)
    return np.where(np.hypot(vx, vy) > 50, d, np.nan)


def straight_metrics(s):
    """Plan straight.json: Up press1/release1, Down press/release, Up press2/release2."""
    m = {}
    go = s["go_t"]
    up = edges(s, "key_cuu", go)
    down = edges(s, "key_cud", go)
    up_on = [e["t"] for e in up if e["rising"]]
    up_off = [e["t"] for e in up if not e["rising"]]
    dn_on = [e["t"] for e in down if e["rising"]]
    dn_off = [e["t"] for e in down if not e["rising"]]
    end = s["t"][-1]
    ivme = s["arac_ivme"]
    sp, _ = speed_units(s)
    if up_on:
        t0 = up_on[0]
        t1 = up_off[0] if up_off else end
        m["accel_press_after_go_s"] = (t0 - go) / 16
        m["accel_hold_s"] = (t1 - t0) / 16
        seg = window(s, t0, t1)
        tt, yy = s["t"][seg] - t0, ivme[seg]
        m["accel_ivme_at_s"] = {f"{k:.1f}": float(np.interp(k * 16, tt, yy)) for k in (0.5, 1, 2, 3, 4) if k * 16 <= tt[-1]}
        m["accel_time_to_ivme_s"] = {str(lv): (lambda r: r / 16 if r is not None else None)(interp_time(tt, yy, lv))
                                     for lv in (25, 50, 75, 100, 125)}
        m["accel_end_ivme"] = float(yy[-1])
        m["accel_distance_units"] = path_length(s, max(seg[0] - 1, 0), seg[-1])
        law = {}
        for lo, hi in [(0, 17.2), (17.2, 86), (86, 128), (128, 200)]:
            idx = clean(s, seg[(ivme[seg] > lo) & (ivme[seg] <= hi)])
            if len(idx) >= 3:
                law[f"{lo}-{hi}"] = rate(s, "arac_ivme", idx)
        m["accel_rate_ivme_per_s_by_band"] = law
        shifts = []
        v = s["arac_vites_no"]
        for i in seg[1:]:
            if v[i] != v[i - 1] and v[i - 1] > 0:
                shifts.append({"to_gear": int(v[i]), "t_s": float((s["t"][i] - t0) / 16), "ivme": float(ivme[i])})
        m["accel_gear_shifts"] = shifts
    moving = clean(s, np.where(np.abs(ivme) > 30)[0])
    if len(moving) > 5:
        m["world_units_per_s_per_ivme"] = float(np.median(sp[moving] / np.abs(ivme[moving])))
    if dn_on:
        tb = dn_on[0]
        tr = dn_off[0] if dn_off else end
        seg = window(s, tb, tr)
        v0 = float(np.interp(tb, s["t"], ivme))
        m["brake_v0_ivme"] = v0
        stop = interp_time(s["t"][seg] - tb, ivme[seg], 0.0, rising=False)
        m["brake_time_to_stop_s"] = stop / 16 if stop is not None else None
        if stop is not None:
            m["brake_rate_ivme_per_s"] = -v0 / (stop / 16)
            istop = seg[np.argmax(ivme[seg] <= 0)]
            m["brake_distance_units"] = path_length(s, max(seg[0] - 1, 0), istop)
            rev = seg[seg > istop]
            t_neg = interp_time(s["t"][rev] - s["t"][istop], ivme[rev], -0.001, rising=False)
            m["reverse_engage_delay_s"] = t_neg / 16 if t_neg is not None else None
            m["reverse_min_ivme"] = float(ivme[rev].min()) if len(rev) else None
            t107 = interp_time(s["t"][rev] - s["t"][istop], ivme[rev], -106.5, rising=False)
            m["reverse_time_to_full_s"] = t107 / 16 if t107 is not None else None
            mid = clean(s, rev[(ivme[rev] < -5) & (ivme[rev] > -100)])
            m["reverse_rate_ivme_per_s"] = rate(s, "arac_ivme", mid)
            full = clean(s, rev[ivme[rev] <= -106.9])
            if len(full) > 3:
                m["reverse_full_world_speed_units_s"] = float(np.median(sp[full]))
        nxt = up_on[1] if len(up_on) > 1 else end
        seg = clean(s, window(s, tr + 1, nxt))
        m["reverse_coast_rate_ivme_per_s"] = rate(s, "arac_ivme", seg[ivme[seg] < -2])
    if len(up_on) > 1:
        t2 = up_on[1]
        t3 = up_off[1] if len(up_off) > 1 else end
        seg = clean(s, window(s, t2 + 1, t3))
        m["reverse_to_forward_rate_ivme_per_s"] = rate(s, "arac_ivme", seg[ivme[seg] < -2])
        fwd = seg[ivme[seg] > 2]
        m["reaccel_rate_ivme_per_s_0_86"] = rate(s, "arac_ivme", fwd[ivme[fwd] <= 86])
        seg = clean(s, window(s, t3 + 1, end))
        coast = {}
        for lo, hi in [(2, 40), (40, 60)]:
            idx = seg[(ivme[seg] > lo) & (ivme[seg] <= hi)]
            if len(idx) >= 3:
                coast[f"{lo}-{hi}"] = rate(s, "arac_ivme", idx)
        m["forward_coast_rate_ivme_per_s_by_band"] = coast
        stop = interp_time(s["t"][window(s, t3, end)] - t3, ivme[window(s, t3, end)], 0.0, rising=False)
        m["forward_coast_time_to_stop_s"] = stop / 16 if stop is not None else None
    m["collisions_after_go"] = int(np.sum(np.diff((s["collision_ok"][s["t"] > go] > 0).astype(int)) == 1))
    return m


def steer_metrics(s):
    m = {}
    go = s["go_t"]
    sp, w = speed_units(s)
    yon, ivme = s["c4_leftright_yon"], s["arac_ivme"]
    slip = slip_deg(s)
    segs = []
    for key in ("key_cul", "key_cur"):
        es = edges(s, key, go)
        for a, b in zip(es[::2], es[1::2]):
            if not a["rising"]:
                continue
            seg = window(s, a["t"], b["t"])
            peak = float(np.max(np.abs(yon[seg])))
            t100 = interp_time(s["t"][seg] - a["t"], np.abs(yon[seg]), 99.9)
            after = window(s, b["t"], b["t"] + 32)
            t0 = interp_time(s["t"][after] - b["t"], np.abs(yon[after]), 0.01, rising=False)
            seg2 = window(s, a["t"], b["t"] + 8)
            segs.append({"key": key, "press_after_go_s": (a["t"] - go) / 16, "hold_s": (b["t"] - a["t"]) / 16,
                         "ivme_at_press": float(np.interp(a["t"], s["t"], ivme)),
                         "yon_peak": peak, "yon_rise_to_100_s": t100 / 16 if t100 is not None else None,
                         "yon_release_to_0_s": t0 / 16 if t0 is not None else None,
                         "heading_change_deg": float(np.degrees(np.unwrap(np.radians(s["pan"][seg2])))[-1]
                                                     - np.degrees(np.unwrap(np.radians(s["pan"][seg2])))[0]) if len(seg2) > 1 else None,
                         "peak_heading_rate_deg_s": float(np.max(np.abs(w[seg2]))) if len(seg2) else None,
                         "max_abs_slip_deg": float(np.nanmax(np.abs(slip[seg2]))) if len(seg2) and np.any(np.isfinite(slip[seg2])) else None,
                         "collision_in_segment": bool(np.any(s["collision_ok"][seg2] > 0))})
    segs.sort(key=lambda d: d["press_after_go_s"])
    m["steer_segments"] = segs
    # Steering law: heading rate per unit yon versus speed, clean samples with |yon| > 30.
    idx = clean(s, np.where((np.abs(yon) > 30) & (np.abs(ivme) > 5) & (s["key_space"] == 0))[0])
    if len(idx) > 3:
        g = w[idx] / yon[idx]  # deg/s per yon percent
        law = {}
        for lo, hi in [(5, 40), (40, 60), (60, 80), (80, 120)]:
            sel = (ivme[idx] > lo) & (ivme[idx] <= hi)
            if sel.sum() >= 2:
                law[f"{lo}-{hi}"] = float(np.median(g[sel]) * 100)
        m["heading_rate_deg_s_at_full_lock_by_ivme_band"] = law
        r = sp[idx] / np.radians(np.abs(w[idx]) + 1e-9) * (np.abs(yon[idx]) / 100.0)
        m["turn_radius_units_at_full_lock_median"] = float(np.median(r))
    hb = edges(s, "key_space", go)
    if hb:
        a = hb[0]
        b = hb[1] if len(hb) > 1 else {"t": s["t"][-1]}
        seg = window(s, a["t"], b["t"])
        m["handbrake_ivme_at_press"] = float(np.interp(a["t"], s["t"], ivme))
        m["handbrake_rate_ivme_per_s"] = rate(s, "arac_ivme", seg[ivme[seg] > 1])
        if len(seg) and np.any(np.isfinite(slip[seg])):
            m["handbrake_max_abs_slip_deg"] = float(np.nanmax(np.abs(slip[seg])))
        m["handbrake_heading_change_deg"] = float(np.degrees(np.unwrap(np.radians(s["pan"][seg])))[-1]
                                                  - np.degrees(np.unwrap(np.radians(s["pan"][seg])))[0]) if len(seg) > 1 else None
    m["collisions_after_go"] = int(np.sum(np.diff((s["collision_ok"][s["t"] > go] > 0).astype(int)) == 1))
    return m


def boost_metrics(s):
    go = s["go_t"]
    up = edges(s, "key_cuu", go)
    m = {}
    if up:
        t0 = up[0]["t"]
        seg = window(s, t0, t0 + 32)
        m["press_after_go_s"] = (t0 - go) / 16
        m["start_turbo_peak"] = float(np.nanmax(s["start_turbo"][seg])) if len(seg) else None
        tt = s["t"][seg] - t0
        m["ivme_at_s"] = {f"{k:.2f}": float(np.interp(k * 16, tt, s["arac_ivme"][seg])) for k in (0.25, 0.5, 1.0, 1.5)}
    return m


def bwr_metrics(s):
    """Plan boost_wall_robot.json: start boost + held run into the wall, robot transform, robot run."""
    m = {}
    go = s["go_t"]
    ivme = s["arac_ivme"]
    sp, w = speed_units(s)
    up = edges(s, "key_cuu", go)
    up_on = [e["t"] for e in up if e["rising"]]
    up_off = [e["t"] for e in up if not e["rising"]]
    end = s["t"][-1]
    if up_on:
        t0 = up_on[0]
        t1 = up_off[0] if up_off else end
        m["boost_press_after_go_s"] = (t0 - go) / 16
        seg = window(s, t0, t0 + 32)
        m["boost_start_turbo_peak"] = float(np.nanmax(s["start_turbo"][seg])) if len(seg) else None
        tt = s["t"][seg] - t0
        m["boost_ivme_at_s"] = {f"{k:.2f}": float(np.interp(k * 16, tt, ivme[seg])) for k in (0.25, 0.5, 1.0, 1.5)}
        hold = window(s, t0, t1)
        # Contacts are read from the speed variable itself: with Up held a contact is the only
        # thing that lowers arac_ivme. collision_ok flickers per frame and is not used here.
        drop = np.diff(ivme[hold])
        first = np.where(drop < -1.0)[0]
        if len(first):
            i = hold[first[0]]
            after = window(s, s["t"][i], s["t"][i] + 16)
            rec = window(s, s["t"][after[np.argmin(ivme[after])]], s["t"][i] + 48) if len(after) else after
            m["impact1"] = {"t_s": float((s["t"][i] - t0) / 16), "ivme_before": float(ivme[i]),
                            "ivme_min_within_1s": float(ivme[after].min()) if len(after) else None,
                            "speed_kept_ratio": float(ivme[after].min() / ivme[i]) if len(after) else None,
                            "heading_change_2s_deg": float(np.interp(s["t"][i] + 32, s["t"], s["pan"]) - s["pan"][i]),
                            "x": float(s["x"][i]), "y": float(s["y"][i]),
                            "recovery_rate_ivme_per_s": rate(s, "arac_ivme", rec[np.diff(ivme[rec], prepend=ivme[rec][0]) >= 0])
                            if len(rec) > 3 else None}
        k = int(np.argmin(drop))
        i = hold[k]
        m["final_crash"] = {"t_s": float((s["t"][i] - t0) / 16), "ivme_before": float(ivme[i]),
                            "ivme_after_0p5s": float(np.interp(s["t"][i] + 8, s["t"], ivme)),
                            "x": float(s["x"][i]), "y": float(s["y"][i])}
        m["held_run_end_ivme"] = float(np.interp(t1, s["t"], ivme))
        m["held_run_end_xy"] = [float(np.interp(t1, s["t"], s["x"])), float(np.interp(t1, s["t"], s["y"]))]
    d = edges(s, "key_d", go)
    if d:
        td = d[0]["t"]
        m["robot_press_after_go_s"] = (td - go) / 16
        rob = window(s, td, end)
        on = rob[s["model_robot_ok"][rob] > 0]
        m["robot_flag_delay_s"] = float((s["t"][on[0]] - td) / 16) if len(on) else None
        if len(up_on) > 1:
            t2 = up_on[1]
            t3 = up_off[1] if len(up_off) > 1 else end
            seg = window(s, t2, t3)
            tt = s["t"][seg] - t2
            m["robot_run_ivme_at_s"] = {f"{k:.1f}": float(np.interp(k * 16, tt, ivme[seg])) for k in (0.5, 1, 2, 3)}
            late = seg[tt > 32]
            if len(late) > 3:
                m["robot_run_world_speed_units_s_median_after_2s"] = float(np.median(sp[late]))
            a, b = max(seg[0] - 1, 0), seg[-1]
            m["robot_run_displacement_units"] = float(math.hypot(s["x"][b] - s["x"][a], s["y"][b] - s["y"][a]))
            m["robot_run_end_ivme"] = float(ivme[seg][-1])
    return m


def robot_metrics(s):
    """Plan robot.json: D (transform), Up run, Down, D (transform back)."""
    m = {}
    go = s["go_t"]
    ivme = s["arac_ivme"]
    sp, _ = speed_units(s)
    end = s["t"][-1]
    d_on = [e["t"] for e in edges(s, "key_d", go) if e["rising"]]
    up = edges(s, "key_cuu", go)
    up_on = [e["t"] for e in up if e["rising"]]
    up_off = [e["t"] for e in up if not e["rising"]]
    dn_on = [e["t"] for e in edges(s, "key_cud", go) if e["rising"]]
    if d_on:
        seg = window(s, d_on[0], end)
        on = seg[s["model_robot_ok"][seg] > 0]
        m["transform_flag_delay_s"] = float((s["t"][on[0]] - d_on[0]) / 16) if len(on) else None
    if up_on:
        t0, t1 = up_on[0], (up_off[0] if up_off else end)
        seg = window(s, t0, t1)
        tt = s["t"][seg] - t0
        m["run_ivme_at_s"] = {f"{k:.2f}": float(np.interp(k * 16, tt, ivme[seg])) for k in (0.25, 0.5, 1.0, 1.4)}
        m["run_peak_ivme"] = float(ivme[seg].max())
        a, b = max(seg[0] - 1, 0), seg[-1]
        m["run_displacement_units"] = float(math.hypot(s["x"][b] - s["x"][a], s["y"][b] - s["y"][a]))
        fast = clean(s, seg[ivme[seg] > 30])
        if len(fast) > 3:
            m["run_world_units_per_s_per_ivme"] = float(np.median(sp[fast] / ivme[fast]))
        later = window(s, t1, dn_on[0] if dn_on else end)
        m["release_coast_rate_ivme_per_s"] = rate(s, "arac_ivme", later[ivme[later] > 1])
    if dn_on:
        seg = window(s, dn_on[0], end)
        v0 = float(np.interp(dn_on[0], s["t"], ivme))
        stop = interp_time(s["t"][seg] - dn_on[0], ivme[seg], 0.5, rising=False)
        m["brake_v0_ivme"] = v0
        m["brake_time_to_stop_s"] = stop / 16 if stop is not None else None
        dec = seg[(ivme[seg] > 2) & (ivme[seg] < v0 - 2)]
        m["brake_rate_ivme_per_s"] = rate(s, "arac_ivme", dec)
        if stop is not None:
            istop = seg[np.argmax(ivme[seg] <= 0.5)]
            m["brake_distance_units"] = float(math.hypot(s["x"][istop] - s["x"][seg[0] - 1], s["y"][istop] - s["y"][seg[0] - 1]))
    if len(d_on) > 1:
        seg = window(s, d_on[1], end)
        off = seg[s["model_robot_ok"][seg] != 1]
        m["transform_back_flag_change_s"] = float((s["t"][off[0]] - d_on[1]) / 16) if len(off) else None
    m["collisions_after_go"] = int(np.sum(np.diff((s["collision_ok"][s["t"] > go] > 0).astype(int)) == 1))
    return m


def timing_summary(s):
    if s["source"] != "original":
        return {"tick_per_sample": 0.5}
    after = s["t"] > s["go_t"]
    st = s["time_step"][after]
    wall = np.diff(s["qpc_s"][after])
    gap = np.diff(s["frame"][after])
    gaps = [{"t_go_s": float((s["t"][after][i] - s["go_t"]) / 16), "frames_missed": int(gap[i] - 1)}
            for i in np.where(gap > 1)[0]]
    return {"time_step_ticks_median": float(np.median(st)), "time_step_ticks_p95": float(np.percentile(st, 95)),
            "fps_median": float(1 / np.median(wall)) if len(wall) else None,
            "sampler_gaps_after_go": gaps, "game_ticks_per_wall_s": float((s["t"][after][-1] - s["t"][after][0]) /
                                                                          (s["qpc_s"][after][-1] - s["qpc_s"][after][0]))}


def write_csv(s, path):
    names = ["frame", "t", "dt", "arac_ivme", "arac_vites_no", "c4_leftright_yon", "c4_eski_havazaman", "collision_ok",
             "crash_miktar", "start_turbo", "arac_turbo", "model_robot_ok", "x", "y", "z", "pan", "tilt", "roll"] + KEYS
    sp, w = speed_units(s)
    with open(path, "w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["t_go_s"] + names + ["world_speed_units_s", "heading_rate_deg_s"])
        for i in range(len(s["t"])):
            writer.writerow([f"{(s['t'][i] - s['go_t']) / 16:.4f}"] + [f"{s[n][i]:.6g}" for n in names]
                            + [f"{sp[i]:.4f}", f"{w[i]:.4f}"])


def analyze(s, kind):
    out = {"source": s["source"], "timing": timing_summary(s)}
    if s["source"] == "original":
        out["constants"] = s["constants"]
        out["run_status"] = s["run_status"]
    if kind == "straight":
        out["metrics"] = straight_metrics(s)
    elif kind == "steer":
        out["metrics"] = steer_metrics(s)
    elif kind == "boost":
        out["metrics"] = boost_metrics(s)
    elif kind == "bwr":
        out["metrics"] = bwr_metrics(s)
    elif kind == "robot":
        out["metrics"] = robot_metrics(s)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", choices=["original", "native"])
    parser.add_argument("inputs", nargs="+")
    parser.add_argument("--kind", choices=["straight", "steer", "boost", "bwr", "robot"], required=True)
    parser.add_argument("--out-csv")
    args = parser.parse_args()
    s = load_original(args.inputs[0]) if args.source == "original" else load_native(*args.inputs[:2])
    if args.out_csv:
        write_csv(s, args.out_csv)
    print(json.dumps(analyze(s, args.kind), indent=1, default=lambda o: None if isinstance(o, float) and math.isnan(o) else o))


if __name__ == "__main__":
    main()

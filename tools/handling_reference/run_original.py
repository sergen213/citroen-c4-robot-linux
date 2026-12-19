#!/usr/bin/env python3
"""Original C4.exe handling run: private Xvfb + Wine sandbox, race-relative key plan,
per-frame read-only memory sampling (sampler/handling_sampler.c).

Reuses the isolation proof and the launcher/menu click targets of tools/observe_original.py
(unchanged launcher C4_Robot.exe, offline-start, bundled d3dx9_30, default colour, no ghost).
Differences: WINEDEBUG=-all (no trace slowdown), Xvfb key auto-repeat off, click groups start
when the launcher / main menu is seen on screen (crop match against work/verification/
handling-001/ref), a private real-time null audio sink (PipeWire, see --no-audio), the key
plan starts when the sampler sees ghost_yaris_start become 1 (race GO), and the sampler runs
for the whole race. The original install is bound read-only and copied into the output.
Needs the sampler PE: tools/handling_reference/sampler/build.sh work/verification/handling-001/bin

Example:
  python3 tools/handling_reference/run_original.py --plan tools/handling_reference/plans/straight.json \
      --output work/verification/handling-001/original/straight-r1
"""
import argparse
import importlib.util
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2] if len(Path(__file__).resolve().parents) > 2 else Path("/")
KEYS = {"Up", "Down", "Left", "Right", "space", "s", "d", "c", "Escape"}


def load_plan(path):
    """Plan JSON: "actions" [{at, keys, hold}] and/or raw "events" [[t, key, 1|0]] in seconds after
    race GO; optional "hold_before_go" keys pressed after the race-start click (held through the
    countdown, released by a later event)."""
    plan = json.loads(Path(path).read_text())
    events = []
    for action in plan.get("actions", []):
        keys = action["keys"]
        if not keys or any(k not in KEYS for k in keys):
            raise ValueError(f"bad keys in {action}")
        at, hold = float(action["at"]), float(action["hold"])
        if at < 0 or hold <= 0:
            raise ValueError(f"bad timing in {action}")
        for k in keys:
            events.append((at, 1, k, action.get("label", "")))
            events.append((at + hold, 0, k, action.get("label", "")))
    for t, key, down in plan.get("events", []):
        if key not in KEYS or float(t) < 0 or down not in (0, 1):
            raise ValueError(f"bad event {[t, key, down]}")
        events.append((float(t), int(down), key, "event"))
    if any(k not in KEYS for k in plan.get("hold_before_go", [])):
        raise ValueError("bad hold_before_go key")
    events.sort(key=lambda e: (e[0], e[1]))  # releases before presses at equal times
    return plan, events


class Xtest:
    """Direct XTEST key injection (sub-millisecond; an xdotool exec per event took 10-15 ms)."""
    def __init__(self, display):
        import ctypes
        self.x11 = ctypes.CDLL("libX11.so.6")
        self.xtst = ctypes.CDLL("libXtst.so.6")
        self.x11.XOpenDisplay.restype = ctypes.c_void_p
        self.x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
        self.x11.XStringToKeysym.restype = ctypes.c_ulong
        self.x11.XStringToKeysym.argtypes = [ctypes.c_char_p]
        self.x11.XKeysymToKeycode.restype = ctypes.c_ubyte
        self.x11.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        self.x11.XFlush.argtypes = [ctypes.c_void_p]
        self.xtst.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
        self.dpy = self.x11.XOpenDisplay(display.encode())
        if not self.dpy:
            raise RuntimeError("XOpenDisplay failed")
        self.codes = {}

    def key(self, name, down):
        code = self.codes.get(name)
        if code is None:
            code = self.codes[name] = self.x11.XKeysymToKeycode(self.dpy, self.x11.XStringToKeysym(name.encode()))
        self.xtst.XTestFakeKeyEvent(self.dpy, code, 1 if down else 0, 0)
        self.x11.XFlush(self.dpy)


class Follower:
    """Closed-loop path follower for the original (plan "follow"): pure pursuit on the native
    reference path, speed governor on the native reference speed, and route-only keys (D, S)
    fired at the path position (arc length) where the native route pressed them.

    follow = {"waypoints": [[x, y, ivme_ref], ...], "events": [[s, key, 1|0], ...],
              "segments": [[s0, s1, "full" | "turbo"]], "end_s": s_end}
    "full" holds Up; "turbo" also holds S once ivme >= turbo_from_ivme and fuel remains.
    Every decision is logged with its inputs (follower.jsonl)."""

    def __init__(self, cfg, xtest, log):
        wp = np.array(cfg["waypoints"], dtype=float)
        self.px, self.py, self.pv = wp[:, 0], wp[:, 1], wp[:, 2]
        self.ps = np.concatenate([[0.0], np.cumsum(np.hypot(np.diff(self.px), np.diff(self.py)))])
        self.events = sorted(cfg.get("events", []))
        self.segments = cfg.get("segments", [])
        self.turbo_from = cfg.get("turbo_from_ivme", 300)
        self.end_s = cfg.get("end_s", float(self.ps[-1]))
        self.xtest, self.log = xtest, log
        self.idx = None
        self.held = set()
        self.prev = None
        self.done = False

    def key(self, name, down):
        if down and name not in self.held:
            self.xtest.key(name, True)
            self.held.add(name)
        elif not down and name in self.held:
            self.xtest.key(name, False)
            self.held.discard(name)

    def update(self, t, x, y, pan, ivme, fuel):
        lo = 0 if self.idx is None else self.idx
        hi = len(self.px) if self.idx is None else min(len(self.px), self.idx + 80)
        d = np.hypot(self.px[lo:hi] - x, self.py[lo:hi] - y)
        self.idx = lo + int(np.argmin(d))
        s_now = float(self.ps[self.idx])
        while self.events and self.events[0][0] <= s_now:
            _, key, down = self.events.pop(0)
            self.key(key, bool(down))
        if s_now >= self.end_s:
            for k in ("Up", "Left", "Right", "s"):
                self.key(k, False)
            self.key("Down", ivme > 1)
            self.done = True
            return
        speed = abs(ivme) * 11.0
        look = float(np.clip(0.45 * speed, 250.0, 1600.0))
        j = min(int(np.searchsorted(self.ps, s_now + look)), len(self.px) - 1)
        desired = math.degrees(math.atan2(self.py[j] - y, self.px[j] - x))
        reverse = self.pv[self.idx] < -5
        heading = pan + (180.0 if reverse else 0.0)
        err = (desired - heading + 180.0) % 360.0 - 180.0
        omega = 0.0
        if self.prev is not None and t > self.prev[0]:
            omega = ((pan - self.prev[1] + 180.0) % 360.0 - 180.0) / (t - self.prev[0])
        self.prev = (t, pan)
        pred = err - omega * 0.3 * (-1.0 if reverse else 1.0)
        left, right = pred > 1.5, pred < -1.5
        if reverse:
            left, right = right, left
        self.key("Left", left)
        self.key("Right", right)
        mode = next((m for a, b, m in self.segments if a <= s_now < b), None)
        target = float(self.pv[self.idx])
        if mode in ("full", "turbo"):
            up, down = True, False
        elif target >= 0:
            up, down = ivme < target - 2.0, ivme > target + 15.0
        else:
            up, down = False, ivme > target + 2.0
        self.key("Up", up)
        self.key("Down", down)
        if mode == "turbo" or "s" in self.held and mode is None:
            self.key("s", mode == "turbo" and ivme >= self.turbo_from and fuel > 0)
        self.log.write(json.dumps({"t": round(t, 4), "s": round(s_now, 1), "idx": self.idx, "x": round(x, 1),
                                   "y": round(y, 1), "pan": round(pan, 2), "ivme": round(ivme, 2),
                                   "target": round(target, 1), "err": round(err, 2), "pred": round(pred, 2),
                                   "mode": mode, "keys": sorted(self.held)}) + "\n")


def inside(args):
    spec = importlib.util.spec_from_file_location("observer", "/observer.py")
    obs = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(obs)
    os.umask(0o077)
    obs.prove_isolation(args.host_netns, args.private_path)
    plan, events = load_plan("/plan.json")
    shutil.copytree("/original", "/scratch/app")
    os.makedirs("/scratch/home")
    os.makedirs("/tmp/.X11-unix", mode=0o1777)
    env = dict(os.environ, HOME="/scratch/home", WINEPREFIX="/scratch/prefix", DISPLAY=":91",
               WINEDEBUG="-all", WINEDLLOVERRIDES="winemenubuilder.exe=d;d3dx9_30=n",
               LIBGL_ALWAYS_SOFTWARE="1", LP_NUM_THREADS=str(args.lp_threads))
    audio = []
    if not args.no_audio:
        # Private real-time null audio sink (PipeWire + pulse protocol) inside the sandbox. Without
        # an audio device every snd_playing() is 0, which latches gameplay flags the WDL clears
        # only through snd_playing()==1 (arac_pati_aktif skid flag, ingame_panels.wdl:650-654).
        runtime = "/tmp/xdg"
        os.makedirs(runtime, mode=0o700)
        env.update(XDG_RUNTIME_DIR=runtime, DBUS_SESSION_BUS_ADDRESS=f"unix:path={runtime}/bus",
                   PULSE_SERVER=f"unix:{runtime}/pulse/native")
        obs.command(["/usr/bin/dbus-daemon", "--session", f"--address=unix:path={runtime}/bus", "--fork",
                     "--nopidfile"], "/scratch/dbus.log", 10, env)
        for name, argv in (("pipewire", ["/usr/bin/pipewire", "-c", "/pipewire-null.conf"]),
                           ("wireplumber", ["/usr/bin/wireplumber"]),
                           ("pipewire-pulse", ["/usr/bin/pipewire", "-c", "pipewire-pulse.conf"])):
            audio.append(subprocess.Popen(argv, env=env, stdout=open(f"/scratch/{name}.log", "wb"),
                                          stderr=subprocess.STDOUT))
            time.sleep(1.0)
        obs.command(["/usr/bin/pactl", "info"], "/scratch/pactl-info.log", 10, env)
    report = {"status": "starting", "plan": plan, "events_sent": [], "captures": [],
              "audio": "private PipeWire null sink (real-time)" if audio else "none (no audio device)",
              "wine_debug": env["WINEDEBUG"], "lp_threads": args.lp_threads,
              "framebuffer": "1280x960x24 private Xvfb, auto-repeat off, llvmpipe"}
    obs.save("/scratch/run.json", report)
    xvfb = subprocess.Popen(["/usr/bin/Xvfb", ":91", "-screen", "0", "1280x960x24", "-nolisten", "tcp",
                             "-noreset", "-r"], stdout=open("/scratch/xvfb.log", "wb"),
                            stderr=subprocess.STDOUT, env=env)
    game = sampler = None
    captures = []
    try:
        for _ in range(50):
            if obs.command(["/usr/bin/xdpyinfo"], "/scratch/display.txt", env=env) == 0:
                break
            time.sleep(0.1)
        else:
            report["status"] = "xvfb_failed"
            return
        obs.command(["/usr/bin/wine", "--version"], "/scratch/wine-version.txt", env=env)
        # Fresh prefix per run; let wineboot's wineserver finish first-run setup before the launcher.
        report["wineboot_exit"] = obs.command(["/usr/bin/wineboot", "--init"], "/scratch/wineboot.log", 300, env)
        report["wineserver_wait_exit"] = obs.command(["/usr/bin/wineserver", "-w"], "/scratch/wineserver-wait.log", 300, env)
        started = time.monotonic()
        game = subprocess.Popen(["/usr/bin/wine", "C4_Robot.exe"], cwd="/scratch/app", env=env,
                                stdout=open("/scratch/game.log", "wb"), stderr=subprocess.STDOUT)
        # Both click groups are scheduled from the observed screen, not fixed times: Wine first-run
        # setup delayed the launcher by up to ~40 s and game loading took 40..200 s under host load.
        # Each stage compares a grey crop with a reference crop of the same original screen.
        stages = [
            {"name": "launcher", "ref": "/launcher-ref.png", "box": (700, 370, 900, 610), "threshold": 10,
             "clicks": [(1, "offline-start", 810, 400, False), (7, "blank-offline-confirm", 810, 667, False),
                        (13, "offline-scores-yes", 605, 534, False)]},
            {"name": "menu", "ref": "/menu-ref.png", "box": (520, 420, 760, 620), "threshold": 25,
             "clicks": [(3, "new-game", 640, 462, True), (11, "continue-default-silver", 640, 586, True),
                        (19, "no-ghost", 640, 555, True), (27, "start-offline-race", 640, 586, True)]}]
        for stage in stages:
            stage["ref_pixels"] = np.asarray(Image.open(stage["ref"]).convert("L"), dtype=float)
        dialog_ref = np.asarray(Image.open("/dialog-ref.png").convert("L"), dtype=float)
        dialog_retries = 0
        last_launcher_click = 0.0
        clicks = []
        next_probe = 2.0
        pre_go_hold_at = None
        xtest = None
        follower = None
        follow_t = 0.0
        qpc_start = None
        prev_qpc = None
        samples = Path("/scratch/handling-samples.csv")
        go = None
        header = None
        read_at = 0
        partial = b""
        deadline = started + args.duration
        next_event = 0
        next_capture = None
        while time.monotonic() < deadline:
            now = time.monotonic() - started
            if clicks and now >= clicks[0][0]:
                at, action, x, y, hold = clicks.pop(0)
                focus = ["search", "--onlyvisible", "--name", "^C4 ROBOT$", "windowfocus", "%@"] if action == "new-game" else []
                mouse = ["mousedown", "1", "sleep", "0.5", "mouseup", "1"] if hold else ["click", "1"]
                rc = obs.command(["/usr/bin/xdotool", *focus, "mousemove", str(x), str(y), *mouse],
                                 "/scratch/click-" + action + ".log", env=env)
                report["events_sent"].append({"click": action, "seconds": round(now, 3), "exit": rc})
                last_launcher_click = now
                if action == "start-offline-race" and plan.get("hold_before_go"):
                    pre_go_hold_at = now + 1.0
            if stages and not clicks and now >= next_probe:
                next_probe = now + 1.0
                stage = stages[0]
                probe = "/tmp/screen-probe.png"
                if obs.command(["/usr/bin/ffmpeg", "-nostdin", "-y", "-loglevel", "error", "-f", "x11grab",
                                "-video_size", "1280x960", "-i", ":91", "-frames:v", "1", probe],
                               "/scratch/screen-probe.log", 8, env) == 0:
                    crop = np.asarray(Image.open(probe).convert("L").crop(stage["box"]), dtype=float)
                    diff = float(np.abs(crop - stage["ref_pixels"]).mean())
                    report.setdefault("screen_probes", []).append(
                        {"stage": stage["name"], "seconds": round(now, 2), "mean_abs_diff": round(diff, 2)})
                    if stage["name"] == "menu" and diff >= stage["threshold"]:
                        # The offline-scores "Evet" click can land before its dialog is drawn (one
                        # run stayed on it for 480 s); while that dialog is still up, click it again.
                        dcrop = np.asarray(Image.open(probe).convert("L").crop((460, 400, 820, 560)), dtype=float)
                        # Rate-limited: retrying every second (15 clicks) left the game menu ignoring the
                        # later menu clicks in one run; a second launch is the suspected cause.
                        if (float(np.abs(dcrop - dialog_ref).mean()) < 10 and dialog_retries < 3
                                and now - last_launcher_click >= 10):
                            dialog_retries += 1
                            last_launcher_click = now
                            rc = obs.command(["/usr/bin/xdotool", "mousemove", "605", "534", "click", "1"],
                                             "/scratch/click-offline-scores-yes-retry.log", env=env)
                            report["events_sent"].append({"click": "offline-scores-yes-retry", "seconds": round(now, 3),
                                                          "exit": rc})
                    if diff < stage["threshold"]:
                        report[stage["name"] + "_ready_seconds"] = round(now, 3)
                        clicks = [(now + dt, *rest) for dt, *rest in stage["clicks"]]
                        stages.pop(0)
                        next_probe = clicks[-1][0] + 10
            if pre_go_hold_at is not None and now >= pre_go_hold_at:
                pre_go_hold_at = None
                xtest = xtest or Xtest(":91")
                obs.command(["/usr/bin/xdotool", "search", "--onlyvisible", "--name", "^C4 ROBOT$",
                             "windowfocus", "%@"], "/scratch/focus-pre-go.log", env=env)
                for key in plan["hold_before_go"]:
                    xtest.key(key, True)
                    report["events_sent"].append({"key": key, "down": 1, "pre_go": True, "seconds": round(now, 3)})
            if sampler is None and now >= 22:
                sampler = subprocess.Popen(["/usr/bin/wine", r"Z:\sampler.exe"], env=env,
                                           stdout=open("/scratch/sampler.log", "wb"), stderr=subprocess.STDOUT)
                report["sampler_started_seconds"] = round(now, 3)
            if (go is None or follower is not None) and samples.exists():
                with samples.open("rb") as stream:
                    stream.seek(read_at)
                    chunk = partial + stream.read()
                    read_at = stream.tell()
                lines = chunk.split(b"\n")
                partial = lines.pop()
                for raw in lines:
                    fields = raw.decode().split(",")
                    if follower is not None and fields[0] == "S" and len(fields) == len(header):
                        col = {n: i for i, n in enumerate(header)}
                        q10 = lambda n: float(fields[col[n]]) / 1024.0
                        follow_t += q10("time_step") / 16.0
                        if not follower.done:
                            follower.update(follow_t, q10("x"), q10("y"), q10("pan"), q10("arac_ivme"),
                                            q10("turbo_ekle_miktar"))
                        continue
                    if raw.startswith(b"# qpc_frequency="):
                        qpc_start = int(raw.split(b"qpc_start=")[1])
                    if fields[0] == "H":
                        header = fields
                    elif fields[0] == "S" and header and go is None:
                        value = fields[header.index("ghost_yaris_start")]
                        if value in ("NA", "0"):
                            prev_qpc = int(fields[1])
                        else:
                            detected = time.monotonic()
                            go = {"seconds": round(detected - started, 3), "qpc": int(fields[1]),
                                  "frame": int(fields[2])}
                            # GO acts during the flagged frame, which started when the previous row was
                            # sampled. Wine QPC (100 ns) and CLOCK_MONOTONIC share an epoch here; use
                            # that anchor when it is within 0.2 s of the detection time.
                            if qpc_start is not None and prev_qpc is not None:
                                anchor = (qpc_start + prev_qpc) / 1e7
                                go["anchor_minus_detection_s"] = round(anchor - detected, 4)
                                if -0.2 < anchor - detected <= 0:
                                    go["seconds"] = round(anchor - started, 4)
                                    go["anchor"] = "qpc previous-row"
                            report["go"] = go
                            if "follow" in plan:
                                xtest = xtest or Xtest(":91")
                                follower = Follower(plan["follow"], xtest, open("/scratch/follower.jsonl", "w"))
                                follow_t = 0.0
                            obs.command(["/usr/bin/xdotool", "search", "--onlyvisible", "--name", "^C4 ROBOT$",
                                         "windowfocus", "%@"], "/scratch/focus.log", env=env)
                            deadline = min(deadline, time.monotonic() + plan["end"] + 2)
                            next_capture = time.monotonic()
                            obs.save("/scratch/run.json", report)
            if go is not None:
                # A key injected during original frame k is first used by frame k+1, so inject half
                # an original frame (~15 ms) early to centre the delivery on the planned time.
                t = time.monotonic() - started - go["seconds"] + 0.015
                while next_event < len(events) and t >= events[next_event][0]:
                    at, down, key, label = events[next_event]
                    xtest = xtest or Xtest(":91")
                    sent = time.monotonic() - started
                    xtest.key(key, down)
                    report["events_sent"].append({"key": key, "down": down, "plan_at": at, "label": label,
                                                  "go_relative": round(sent - go["seconds"], 4)})
                    next_event += 1
                    t = time.monotonic() - started - go["seconds"] + 0.015
                if args.capture_interval and time.monotonic() >= next_capture:
                    name = f"frame-go{t:+07.2f}.png"
                    captures.append(subprocess.Popen(
                        ["/usr/bin/ffmpeg", "-nostdin", "-loglevel", "error", "-f", "x11grab", "-video_size",
                         "1280x960", "-i", ":91", "-frames:v", "1", "/scratch/" + name], env=env,
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
                    report["captures"].append({"go_relative": round(t, 3), "file": name})
                    next_capture = time.monotonic() + args.capture_interval
            elif args.capture_interval and int(now) % 20 == 0 and not any(
                    c.get("seconds") == int(now) for c in report["captures"]):
                name = f"frame-{int(now):03d}.png"
                captures.append(subprocess.Popen(
                    ["/usr/bin/ffmpeg", "-nostdin", "-loglevel", "error", "-f", "x11grab", "-video_size",
                     "1280x960", "-i", ":91", "-frames:v", "1", "/scratch/" + name], env=env,
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
                report["captures"].append({"seconds": int(now), "file": name})
            time.sleep(0.002 if go is not None else 0.05)
        if follower is not None:
            report["follower"] = {"reached_end": follower.done, "last_idx": follower.idx,
                                  "waypoints": len(follower.px), "game_seconds": round(follow_t, 3)}
        report["status"] = "plan_complete" if go is not None and next_event == len(events) else "no_race_go" if go is None else "deadline"
        report["elapsed_seconds"] = round(time.monotonic() - started, 3)
    finally:
        for key in KEYS:
            subprocess.run(["/usr/bin/xdotool", "keyup", key], env=env, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
        for c in captures:
            try:
                c.wait(timeout=5)
            except subprocess.TimeoutExpired:
                c.kill()
        report["wineserver_stop_exit"] = obs.command(["/usr/bin/wineserver", "-k"], "/scratch/stop.log", 10, env)
        for p in (game, sampler):
            if p is not None:
                try:
                    p.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.wait()
        obs.save("/scratch/run.json", report)
        for p in audio:
            p.terminate()
        xvfb.terminate()
        try:
            xvfb.wait(timeout=5)
        except subprocess.TimeoutExpired:
            xvfb.kill()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--duration", type=int, default=260)
    parser.add_argument("--menu-ref", type=Path, default=ROOT / "work/verification/handling-001/ref/main-menu-crop.png",
                        help="240x200 grey crop (520,420)-(760,620) of the original main menu")
    parser.add_argument("--launcher-ref", type=Path, default=ROOT / "work/verification/handling-001/ref/launcher-crop.png",
                        help="200x240 grey crop (700,370)-(900,610) of the original launcher main screen")
    parser.add_argument("--capture-interval", type=float, default=2.0)
    parser.add_argument("--lp-threads", type=int, default=6)
    parser.add_argument("--sampler", type=Path, default=ROOT / "work/verification/handling-001/bin/handling_sampler.exe")
    parser.add_argument("--dialog-ref", type=Path, default=ROOT / "work/verification/handling-001/ref/offline-dialog-crop.png",
                        help="360x160 grey crop (460,400)-(820,560) of the launcher offline-scores dialog")
    parser.add_argument("--no-audio", action="store_true",
                        help="no audio device (snd_playing() always 0; latches audio-coupled flags)")
    parser.add_argument("--inside", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--host-netns", default="", help=argparse.SUPPRESS)
    parser.add_argument("--private-path", default="", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.inside:
        inside(args)
        return
    load_plan(args.plan)
    original = (ROOT / "work/original/app").resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    output.chmod(0o700)
    sandbox = ["/usr/bin/bwrap", "--unshare-all", "--die-with-parent", "--new-session", "--cap-drop", "ALL",
               "--clearenv", "--ro-bind", "/usr", "/usr", "--ro-bind", "/bin", "/bin", "--ro-bind", "/lib", "/lib",
               "--ro-bind", "/lib64", "/lib64", "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp",
               "--ro-bind", str(original), "/original", "--bind", str(output), "/scratch",
               "--ro-bind", str(Path(__file__).resolve()), "/harness.py",
               "--ro-bind", str(ROOT / "tools/observe_original.py"), "/observer.py",
               "--ro-bind", str(args.sampler.resolve(strict=True)), "/sampler.exe",
               "--ro-bind", str(args.plan.resolve()), "/plan.json",
               "--ro-bind", str(args.menu_ref.resolve(strict=True)), "/menu-ref.png",
               "--ro-bind", str(args.launcher_ref.resolve(strict=True)), "/launcher-ref.png",
               "--ro-bind", str(args.dialog_ref.resolve(strict=True)), "/dialog-ref.png",
               "--ro-bind", str(Path(__file__).resolve().parent / "pipewire-null.conf"), "/pipewire-null.conf"]
    for path in ["/etc/fonts", "/etc/ld.so.cache"]:
        if Path(path).exists():
            sandbox += ["--ro-bind", path, path]
    sandbox += ["--setenv", "PATH", "/usr/bin", "--setenv", "LANG", "C.UTF-8", "--chdir", "/scratch", "--",
                "/usr/bin/python3", "/harness.py", "--inside", "--plan", "/plan.json", "--output", "/scratch",
                "--duration", str(args.duration), *(["--no-audio"] if args.no_audio else []),
                "--capture-interval", str(args.capture_interval), "--lp-threads", str(args.lp_threads),
                "--host-netns", os.readlink("/proc/self/ns/net"), "--private-path", str(Path.home())]
    (output / "invocation.json").write_text(json.dumps({"command": sandbox, "original_read_only": True,
                                                        "host_display_used": False}, indent=1) + "\n")
    with open(output / "sandbox.log", "wb") as log:
        rc = subprocess.run(sandbox, stdout=log, stderr=subprocess.STDOUT, timeout=args.duration + 200).returncode
    for name in ["prefix", "home", "app"]:
        path = output / name
        if path.exists():
            shutil.rmtree(path)
    print(json.dumps({"output": str(output), "sandbox_exit": rc}))
    sys.exit(0 if rc == 0 else 1)


if __name__ == "__main__":
    main()

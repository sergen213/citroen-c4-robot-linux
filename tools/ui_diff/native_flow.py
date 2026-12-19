#!/usr/bin/env python3
"""Timed native UI flow on a private Xvfb: launch the native runtime windowed at the
original 640x480 tier, send real XTEST clicks/keys at authored source coordinates and
grab owned-window screenshots on a schedule.

Plan (JSON list), times in seconds since the window first mapped:
  {"at": 30.0, "shot": "main"}                     one screenshot
  {"at": 30.0, "shots": [0.5, 10], "label": "x"}  every 0.5 s for 10 s
  {"at": 31.0, "click": [519, 312], "hold": 0.3, "settle": 0.15}   source (1024-space) coordinates
  {"at": 40.0, "key": "Escape", "hold": 0.15}
  {"at": 41.0, "wheel": -3, "over": [512, 400]}   wheel notches (positive up) with the pointer at "over"
  {"at": 0.0, "park": [1200, 940]}                 root coordinates (outside the window)
  {"at": 1.0, "move": [519, 312]}                  pointer motion without a click
  {"at": 90.0, "end": true}
Never touches a host display: it owns the Xvfb it starts.
"""
import argparse
import json
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

from PIL import Image


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--runtime", required=True, type=Path)
    p.add_argument("--assets", required=True, type=Path)
    p.add_argument("--out", required=True, type=Path)
    p.add_argument("--plan", required=True, type=Path)
    p.add_argument("--width", type=int, default=640)
    p.add_argument("--height", type=int, default=480)
    p.add_argument("--screen", default="1280x960", help="private Xvfb size; larger than the window so the pointer can park outside it")
    p.add_argument("--display", default=":87")
    p.add_argument("--extra", nargs="*", default=[])
    args = p.parse_args()
    plan = json.loads(args.plan.read_text())
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    xvfb = subprocess.Popen(["Xvfb", args.display, "-screen", "0", f"{args.screen}x24",
                             "-nolisten", "tcp", "-noreset"], stdout=subprocess.DEVNULL,
                            stderr=open(out / "xvfb.log", "wb"), start_new_session=True)
    time.sleep(1.0)
    env = {k: os.environ[k] for k in ("PATH", "LD_LIBRARY_PATH") if k in os.environ}
    env.update(DISPLAY=args.display, SDL_VIDEODRIVER="x11", SDL_AUDIODRIVER="dummy",
               LIBGL_ALWAYS_SOFTWARE="1", LC_ALL="C",
               DBUS_SESSION_BUS_ADDRESS="unix:path=" + str(out / "no-bus"))
    for key, name in (("HOME", "home"), ("XDG_CONFIG_HOME", "config"), ("XDG_DATA_HOME", "data"),
                      ("XDG_STATE_HOME", "state"), ("XDG_CACHE_HOME", "cache"), ("XDG_RUNTIME_DIR", "runtime")):
        (out / name).mkdir(mode=0o700)
        env[key] = str(out / name)
    argv = [str(args.runtime.resolve()), "--game-dir", str(args.assets.resolve()), "--quality", "original",
            "--renderer", "opengl", "--windowed", "--width", str(args.width), "--height", str(args.height),
            "--vsync", "off", "--frame-limit", "60", "--frames", "100000000", *args.extra]
    # Other agents create virtual uinput pads; hide every host input device so only XTEST drives the UI.
    argv = ["bwrap", "--dev-bind", "/", "/", "--tmpfs", "/dev/input", "--tmpfs", "/run/udev", "--", *argv]
    child = subprocess.Popen(argv, env=env, stdout=open(out / "stdout.log", "wb"),
                             stderr=open(out / "stderr.log", "wb"), start_new_session=True)
    receipt = {"argv": argv, "plan": plan, "shots": [], "inputs": []}
    try:
        from Xlib import X, XK, display
        from Xlib.ext import xtest
        conn = display.Display(args.display)
        root = conn.screen().root
        pid_atom = conn.intern_atom("_NET_WM_PID")

        def owned_pids():
            pids, todo = set(), [child.pid]
            while todo:
                pid = todo.pop()
                pids.add(pid)
                for task in Path(f"/proc/{pid}/task").glob("*/children"):
                    todo += [int(p) for p in task.read_text().split()]
            return pids

        def find():
            pids = owned_pids()
            pending = [root]
            while pending:
                w = pending.pop()
                prop = w.get_full_property(pid_atom, X.AnyPropertyType)
                if prop is not None and len(prop.value) and int(prop.value[0]) in pids \
                        and w.get_attributes().map_state == X.IsViewable:
                    return w
                pending.extend(w.query_tree().children)
            return None

        deadline = time.monotonic() + 120
        win = None
        while win is None:
            if child.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError("native window never mapped")
            win = find()
            time.sleep(0.05)
        t0 = time.monotonic()
        receipt["window_mapped_monotonic"] = t0
        geo = win.get_geometry()
        canvas = (640, 480)
        fit = min(geo.width / canvas[0], geo.height / canvas[1])
        left, top = (geo.width - canvas[0] * fit) / 2, (geo.height - canvas[1] * fit) / 2
        scale = 640 / 1024

        def wait_until(at):
            while True:
                if child.poll() is not None:
                    raise RuntimeError("native exited early")
                left_s = t0 + at - time.monotonic()
                if left_s <= 0:
                    return
                time.sleep(min(0.01, left_s))

        def shot(label):
            g = win.get_geometry()
            raw = win.get_image(0, 0, g.width, g.height, X.ZPixmap, 0xffffffff)
            stride = len(raw.data) // g.height
            im = Image.frombytes("RGB", (g.width, g.height), raw.data, "raw", "BGRX", stride, 1)
            t = time.monotonic() - t0
            path = out / f"{label}-{t:07.2f}.png"
            im.save(path)
            receipt["shots"].append({"label": label, "t": round(t, 3), "file": path.name})

        def press(kind, code, hold):
            win.set_input_focus(X.RevertToParent, X.CurrentTime)
            xtest.fake_input(conn, kind[0], code)
            conn.sync()
            time.sleep(hold)
            xtest.fake_input(conn, kind[1], code)
            conn.sync()

        steps = []
        for s in plan:
            if "shots" in s:
                step, span = s["shots"]
                n = int(span / step) + 1
                steps += [{"at": s["at"] + i * step, "shot": s.get("label", "seq")} for i in range(n)]
            else:
                steps.append(s)
        steps.sort(key=lambda s: s["at"])
        for s in steps:
            wait_until(s["at"])
            if "shot" in s:
                shot(s["shot"])
            elif "click" in s:
                x, y = s["click"]
                origin = root.translate_coords(win, 0, 0)
                rx = origin.x + round(left + x * scale * fit)
                ry = origin.y + round(top + y * scale * fit)
                xtest.fake_input(conn, X.MotionNotify, x=rx + 1, y=ry)
                xtest.fake_input(conn, X.MotionNotify, x=rx, y=ry)
                conn.sync()
                # xdotool "mousemove X Y click 1" (tools/observe_original.py) presses right after
                # the motion; "settle" 0 reproduces that, the default lets hover callbacks run first.
                time.sleep(s.get("settle", 0.15))
                press((X.ButtonPress, X.ButtonRelease), 1, s.get("hold", 0.3))
                receipt["inputs"].append({"t": round(time.monotonic() - t0, 3), "click": s["click"], "root_xy": [rx, ry]})
            elif "park" in s:
                xtest.fake_input(conn, X.MotionNotify, x=s["park"][0], y=s["park"][1])
                conn.sync()
            elif "move" in s:
                x, y = s["move"]
                origin = root.translate_coords(win, 0, 0)
                xtest.fake_input(conn, X.MotionNotify, x=origin.x + round(left + x * scale * fit),
                                 y=origin.y + round(top + y * scale * fit))
                conn.sync()
            elif "wheel" in s:
                x, y = s["over"]
                origin = root.translate_coords(win, 0, 0)
                xtest.fake_input(conn, X.MotionNotify, x=origin.x + round(left + x * scale * fit),
                                 y=origin.y + round(top + y * scale * fit))
                conn.sync()
                time.sleep(0.05)
                for _ in range(abs(s["wheel"])):
                    press((X.ButtonPress, X.ButtonRelease), 4 if s["wheel"] > 0 else 5, 0.02)
                    time.sleep(0.05)
                receipt["inputs"].append({"t": round(time.monotonic() - t0, 3), "wheel": s["wheel"], "over": s["over"]})
            elif "key" in s:
                code = conn.keysym_to_keycode(XK.string_to_keysym(s["key"]))
                press((X.KeyPress, X.KeyRelease), code, s.get("hold", 0.15))
                receipt["inputs"].append({"t": round(time.monotonic() - t0, 3), "key": s["key"]})
            elif s.get("end"):
                break
    finally:
        for proc in (child, xvfb):
            if proc.poll() is None:
                try:
                    os.killpg(proc.pid, signal.SIGTERM)
                    proc.wait(timeout=5)
                except (ProcessLookupError, subprocess.TimeoutExpired):
                    try:
                        os.killpg(proc.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    proc.wait()
        (out / "receipt.json").write_text(json.dumps(receipt, indent=1) + "\n")
    print(json.dumps({"shots": len(receipt["shots"]), "out": str(out)}))


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Original C4.exe handling run: private Xvfb + Wine sandbox, race-relative key plan,
per-frame read-only memory sampling (sampler/handling_sampler.c).

Reuses the isolation proof and launcher/menu click schedule of tools/observe_original.py
(unchanged launcher C4_Robot.exe, offline-start, bundled d3dx9_30, default colour, no ghost).
Differences: WINEDEBUG=-all (no trace slowdown), Xvfb key auto-repeat off, the key plan
starts when the sampler sees ghost_yaris_start become 1 (race GO), and the sampler runs
for the whole race. The original install is bound read-only and copied into the output.

Example:
  python3 tools/handling_reference/run_original.py --plan tools/handling_reference/plans/straight.json \
      --output work/verification/handling-001/original/straight-r1
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2] if len(Path(__file__).resolve().parents) > 2 else Path("/")
KEYS = {"Up", "Down", "Left", "Right", "space", "s", "d", "c", "Escape"}


def load_plan(path):
    plan = json.loads(Path(path).read_text())
    events = []
    for action in plan["actions"]:
        keys = action["keys"]
        if not keys or any(k not in KEYS for k in keys):
            raise ValueError(f"bad keys in {action}")
        at, hold = float(action["at"]), float(action["hold"])
        if at < 0 or hold <= 0:
            raise ValueError(f"bad timing in {action}")
        for k in keys:
            events.append((at, 1, k, action.get("label", "")))
            events.append((at + hold, 0, k, action.get("label", "")))
    events.sort(key=lambda e: (e[0], e[1]))  # releases before presses at equal times
    return plan, events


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
    report = {"status": "starting", "plan": plan, "events_sent": [], "captures": [],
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
        if os.path.isdir("/prefix-template"):
            shutil.copytree("/prefix-template", "/scratch/prefix", symlinks=True)
            report["prefix"] = "copied template"
        else:
            report["wineboot_exit"] = obs.command(["/usr/bin/wineboot", "--init"], "/scratch/wineboot.log", 90, env)
            report["prefix"] = "fresh wineboot"
            if args.save_prefix_template:
                obs.command(["/usr/bin/wineserver", "-w"], "/scratch/wineserver-wait.log", 60, env)
                shutil.copytree("/scratch/prefix", "/scratch/prefix-snapshot", symlinks=True)
        started = time.monotonic()
        game = subprocess.Popen(["/usr/bin/wine", "C4_Robot.exe"], cwd="/scratch/app", env=env,
                                stdout=open("/scratch/game.log", "wb"), stderr=subprocess.STDOUT)
        off = args.menu_offset
        clicks = [(8, "offline-start", 810, 400, False), (14, "blank-offline-confirm", 810, 667, False),
                  (20, "offline-scores-yes", 605, 534, False), (40 + off, "new-game", 640, 462, True),
                  (48 + off, "continue-default-silver", 640, 586, True), (56 + off, "no-ghost", 640, 555, True),
                  (64 + off, "start-offline-race", 640, 586, True)]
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
            if sampler is None and now >= 22:
                sampler = subprocess.Popen(["/usr/bin/wine", r"Z:\sampler.exe"], env=env,
                                           stdout=open("/scratch/sampler.log", "wb"), stderr=subprocess.STDOUT)
                report["sampler_started_seconds"] = round(now, 3)
            if go is None and samples.exists():
                with samples.open("rb") as stream:
                    stream.seek(read_at)
                    chunk = partial + stream.read()
                    read_at = stream.tell()
                lines = chunk.split(b"\n")
                partial = lines.pop()
                for raw in lines:
                    fields = raw.decode().split(",")
                    if fields[0] == "H":
                        header = fields
                    elif fields[0] == "S" and header and go is None:
                        value = fields[header.index("ghost_yaris_start")]
                        if value not in ("NA", "0"):
                            go = {"seconds": round(time.monotonic() - started, 3), "qpc": int(fields[1]),
                                  "frame": int(fields[2])}
                            report["go"] = go
                            obs.command(["/usr/bin/xdotool", "search", "--onlyvisible", "--name", "^C4 ROBOT$",
                                         "windowfocus", "%@"], "/scratch/focus.log", env=env)
                            deadline = min(deadline, time.monotonic() + plan["end"] + 2)
                            next_capture = time.monotonic()
                            obs.save("/scratch/run.json", report)
            if go is not None:
                t = time.monotonic() - started - go["seconds"]
                while next_event < len(events) and t >= events[next_event][0]:
                    at, down, key, label = events[next_event]
                    sent = time.monotonic() - started
                    rc = subprocess.run(["/usr/bin/xdotool", "keydown" if down else "keyup", key], env=env,
                                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
                    report["events_sent"].append({"key": key, "down": down, "plan_at": at, "label": label,
                                                  "go_relative": round(sent - go["seconds"], 4),
                                                  "done_go_relative": round(time.monotonic() - started - go["seconds"], 4),
                                                  "exit": rc})
                    next_event += 1
                    t = time.monotonic() - started - go["seconds"]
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
    parser.add_argument("--menu-offset", type=int, default=60)
    parser.add_argument("--capture-interval", type=float, default=2.0)
    parser.add_argument("--lp-threads", type=int, default=6)
    parser.add_argument("--sampler", type=Path, default=ROOT / "work/verification/handling-001/bin/handling_sampler.exe")
    parser.add_argument("--prefix-template", type=Path, default=ROOT / "work/verification/handling-001/prefix-template")
    parser.add_argument("--save-prefix-template", action="store_true")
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
               "--ro-bind", str(args.plan.resolve()), "/plan.json"]
    for path in ["/etc/fonts", "/etc/ld.so.cache"]:
        if Path(path).exists():
            sandbox += ["--ro-bind", path, path]
    if args.prefix_template.is_dir() and not args.save_prefix_template:
        sandbox += ["--ro-bind", str(args.prefix_template.resolve()), "/prefix-template"]
    sandbox += ["--setenv", "PATH", "/usr/bin", "--setenv", "LANG", "C.UTF-8", "--chdir", "/scratch", "--",
                "/usr/bin/python3", "/harness.py", "--inside", "--plan", "/plan.json", "--output", "/scratch",
                "--duration", str(args.duration), "--menu-offset", str(args.menu_offset),
                "--capture-interval", str(args.capture_interval), "--lp-threads", str(args.lp_threads),
                *(["--save-prefix-template"] if args.save_prefix_template else []),
                "--host-netns", os.readlink("/proc/self/ns/net"), "--private-path", str(Path.home())]
    (output / "invocation.json").write_text(json.dumps({"command": sandbox, "original_read_only": True,
                                                        "host_display_used": False}, indent=1) + "\n")
    with open(output / "sandbox.log", "wb") as log:
        rc = subprocess.run(sandbox, stdout=log, stderr=subprocess.STDOUT, timeout=args.duration + 200).returncode
    if args.save_prefix_template and (output / "prefix-snapshot").is_dir() and not args.prefix_template.exists():
        shutil.move(output / "prefix-snapshot", args.prefix_template)
    for name in ["prefix", "prefix-snapshot", "home", "app"]:
        path = output / name
        if path.exists():
            shutil.rmtree(path)
    print(json.dumps({"output": str(output), "sandbox_exit": rc}))
    sys.exit(0 if rc == 0 else 1)


if __name__ == "__main__":
    main()

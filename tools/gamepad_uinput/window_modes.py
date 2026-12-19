#!/usr/bin/env python3
"""Window-mode transitions through the in-game Settings panel under a real window manager.

Runs an invisible private KWin (virtual backend, rootless Xwayland), starts the
game on X11 inside it and drives everything with the uinput virtual pad:
menus -> race -> Start -> SETTINGS, then on the Display tab:
  windowed -> borderless (Apply, Keep) -> exclusive (Apply, Keep) ->
  windowed (Apply, Keep) -> borderless (Apply, let the 15 s prompt time out) ->
  borderless (Apply, B reverts) -> refused Apply (ray effects on OpenGL).
After each step it reads the real window state from the X server (xprop
_NET_WM_STATE, _NET_ACTIVE_WINDOW, xdotool geometry) and runtime.conf.

Exit 0 pass, 1 fail, 77 skipped (no uinput, evdev, kwin_wayland, xprop or assets).
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

SKIP = 77
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))


def skip(reason: str) -> None:
    print(f"SKIP: {reason}")
    sys.exit(SKIP)


try:
    from virtual_pad import VirtualX360Pad, uinput_unavailable_reason
except ImportError as error:
    skip(f"python-evdev is not installed ({error})")


def x(*command: str) -> str:
    result = subprocess.run(command, capture_output=True, text=True, timeout=10)
    return result.stdout if result.returncode == 0 else ""


def observe(pid: int) -> dict:
    """Mapped top-level windows of the game as the window manager reports them."""
    clients = re.findall(r"0x[0-9a-f]+", x("xprop", "-root", "_NET_CLIENT_LIST"))
    active = re.findall(r"0x[0-9a-f]+", x("xprop", "-root", "_NET_ACTIVE_WINDOW"))
    windows = []
    for window in clients:
        props = x("xprop", "-id", window, "_NET_WM_PID", "_NET_WM_STATE", "WM_NAME")
        match = re.search(r"_NET_WM_PID\(CARDINAL\) = (\d+)", props)
        if not match or int(match.group(1)) != pid:
            continue
        state = re.search(r"_NET_WM_STATE\(ATOM\) = (.*)", props)
        geometry = x("xdotool", "getwindowgeometry", str(int(window, 16)))
        size = re.search(r"Geometry: (\d+)x(\d+)", geometry)
        position = re.search(r"Position: (-?\d+),(-?\d+)", geometry)
        windows.append({
            "id": window,
            "state": [atom.strip() for atom in state.group(1).split(",")] if state else [],
            "size": [int(size.group(1)), int(size.group(2))] if size else None,
            "position": [int(position.group(1)), int(position.group(2))] if position else None,
            "active": bool(active) and int(active[0], 16) == int(window, 16),
        })
    return {"windows": windows}


def conf(path: Path) -> dict:
    values = {}
    if path.exists():
        for line in path.read_text(encoding="utf-8").splitlines():
            key, _, value = line.partition(" ")
            if key in ("fullscreen", "fullscreen_mode", "width", "height", "refresh_rate", "renderer", "rt_effects"):
                values[key] = value
    return values


def inside(args: argparse.Namespace) -> int:
    out = Path(args.out)
    for sub in ("home", "config", "data", "cache"):
        (out / sub).mkdir(parents=True, exist_ok=True)
    conf_path = out / "config" / "citroen-c4-robot" / "runtime.conf"
    pad = VirtualX360Pad(ff_log=str(out / "ff.jsonl"))
    env = {k: v for k, v in os.environ.items() if k != "WAYLAND_DISPLAY"}
    env.update(HOME=str(out / "home"), XDG_CONFIG_HOME=str(out / "config"), XDG_DATA_HOME=str(out / "data"),
               XDG_CACHE_HOME=str(out / "cache"), SDL_VIDEODRIVER="x11", SDL_AUDIODRIVER="dummy")
    log_path = out / "game.log"
    log = open(log_path, "w", encoding="utf-8")
    game = subprocess.Popen([args.runtime, "--game-dir", args.game_dir, "--renderer", args.renderer,
                             "--source-frames", str(args.source_frames), "--diagnostics-json", str(out / "live.json")],
                            env=env, stdout=log, stderr=subprocess.STDOUT)
    tap = pad.tap
    steps: list[dict] = []

    def record(name: str, **extra) -> dict:
        entry = {"step": name, "t": round(time.monotonic() - t0, 1), "x11": observe(game.pid),
                 "runtime_conf": conf(conf_path), **extra}
        steps.append(entry)
        print(json.dumps(entry), flush=True)
        return entry

    def display_tab() -> None:
        tap("RB"); tap("LB")                       # any tab and back: Display tab, tab focused

    def choose_next_mode() -> None:
        display_tab(); tap("DOWN"); tap("RIGHT")   # Window mode row, next mode

    def apply() -> None:
        tap("UP"); tap("UP"); tap("RIGHT"); tap("A")   # row -> tab -> CLOSE -> APPLY

    def keep() -> None:
        tap("LEFT"); tap("A")                      # prompt focus REVERT -> KEEP

    t0 = time.monotonic()
    try:
        deadline = time.monotonic() + 30
        while "Gamepad added" not in log_path.read_text(errors="replace"):
            if time.monotonic() > deadline:
                print("FAIL: the game never reported the virtual pad")
                return 1
            time.sleep(0.2)
        time.sleep(args.menu_delay)
        tap("DOWN"); tap("A", 0.3, 1.0)
        for _ in range(3): tap("DOWN")
        tap("A", 0.3, 1.0); tap("DOWN"); tap("DOWN"); tap("A"); tap("DOWN"); tap("A")
        time.sleep(args.race_delay)
        tap("START", 0.3, 1.0); tap("UP"); tap("A", 0.3, 1.0)   # pause -> SETTINGS
        record("windowed_start")

        choose_next_mode(); apply(); time.sleep(3)
        record("borderless_applied")
        keep(); time.sleep(1.5)
        record("borderless_kept")

        choose_next_mode(); apply(); time.sleep(3)
        record("exclusive_applied")
        keep(); time.sleep(1.5)
        record("exclusive_kept")

        choose_next_mode(); apply(); time.sleep(3)
        record("windowed_applied")
        keep(); time.sleep(1.5)
        record("windowed_kept")

        choose_next_mode(); apply(); time.sleep(3)
        record("borderless_unconfirmed")
        time.sleep(15)                            # 15 s prompt counts from when the display was up
        record("timeout_reverted")
        time.sleep(2)                             # let the revert's window rebuild settle

        choose_next_mode(); apply(); time.sleep(3)
        record("borderless_before_b")
        tap("B", 0.3, 2.5)
        record("b_reverted")

        # Refused Apply: pick Vulkan, turn RT reflections on, switch back to OpenGL.
        # Ray effects without Vulkan are refused by the panel before any window change.
        display_tab(); tap("RB")                          # Graphics tab
        tap("DOWN"); tap("DOWN"); tap("RIGHT")            # Renderer -> Vulkan
        tap("RB"); tap("DOWN"); tap("RIGHT")              # Effects: RT reflections on
        tap("LB"); tap("DOWN"); tap("DOWN"); tap("RIGHT") # Renderer -> OpenGL
        tap("UP"); apply(); time.sleep(1.5)               # Renderer row -> Preset row, then APPLY
        record("refused_apply")
        tap("B", 0.3, 1.0)                                # close panel
        tap("START", 0.3, 2.0)                            # resume (pad Start on the pause menu)
        record("closed_and_resumed")
        code = game.wait(timeout=900)
    finally:
        if game.poll() is None:
            game.send_signal(signal.SIGTERM)
            game.wait(timeout=30)
        pad.close()
        log.close()
    live = json.loads((out / "live.json").read_text()) if (out / "live.json").exists() else {}
    (out / "steps.json").write_text(json.dumps({"exit": code, "steps": steps, "final_window": live.get("window"),
                                                "final_focus": live.get("source_input")}, indent=2))
    return evaluate(out, code, steps, live)


def evaluate(out: Path, code: int, steps: list[dict], live: dict) -> int:
    by = {s["step"]: s for s in steps}
    checks = [("game exit 0", code == 0, f"exit {code}")]

    def win(step: str) -> dict:
        windows = by[step]["x11"]["windows"]
        return windows[0] if len(windows) == 1 else {"state": ["<%d windows>" % len(windows)], "size": None, "active": False}

    def fullscreen(step: str) -> bool:
        return "_NET_WM_STATE_FULLSCREEN" in win(step)["state"]

    def describe(step: str) -> str:
        w = win(step)
        c = by[step]["runtime_conf"]
        return (f"x11 {w['size']} fullscreen={fullscreen(step)} active={w['active']}; "
                f"runtime.conf fullscreen={c.get('fullscreen', 'off')} mode={c.get('fullscreen_mode', 'borderless')} "
                f"{c.get('width')}x{c.get('height')}")

    def conf_mode(step: str) -> str:
        c = by[step]["runtime_conf"]
        if c.get("fullscreen", "off") != "on":
            return "windowed"
        return c.get("fullscreen_mode", "borderless")

    expectations = [
        ("windowed_start", False, "windowed"),
        ("borderless_applied", True, "windowed"), ("borderless_kept", True, "borderless"),
        ("exclusive_applied", True, "borderless"), ("exclusive_kept", True, "exclusive"),
        ("windowed_applied", False, "exclusive"), ("windowed_kept", False, "windowed"),
        ("borderless_unconfirmed", True, "windowed"), ("timeout_reverted", False, "windowed"),
        ("borderless_before_b", True, "windowed"), ("b_reverted", False, "windowed"),
        ("refused_apply", False, "windowed"), ("closed_and_resumed", False, "windowed"),
    ]
    for step, want_fullscreen, want_conf in expectations:
        if step not in by:
            checks.append((step, False, "step missing"))
            continue
        ok = fullscreen(step) == want_fullscreen and conf_mode(step) == want_conf and win(step)["active"]
        checks.append((step, ok, describe(step)))
    if "refused_apply" in by:
        c = by["refused_apply"]["runtime_conf"]
        checks.append(("refused Apply changed nothing", c.get("renderer") == '"opengl"' and c.get("rt_effects") == "0",
                       f"renderer {c.get('renderer')} rt_effects {c.get('rt_effects')}"))
    text = (out / "game.log").read_text(errors="replace")
    checks.append(("no Apply failure logged", "Apply failed" not in text and "graphics Apply failure" not in text, ""))
    window = live.get("window") or {}
    checks.append(("final SDL window state windowed", window.get("fullscreen") is False, json.dumps(window)))
    focus = (live.get("source_input") or {}).get("mouse", {}).get("focused")
    checks.append(("final SDL keyboard/mouse focus", focus is True, f"focused={focus}"))
    failed = 0
    for name, passed, detail in checks:
        failed += not passed
        print(f"{'PASS' if passed else 'FAIL'}: {name}: {detail}")
    return 1 if failed else 0


def outside(args: argparse.Namespace) -> int:
    if args.require_opt_in and os.environ.get("C4_UINPUT_TESTS") != "1":
        skip("set C4_UINPUT_TESTS=1 to run; the virtual pad is a system-wide device other running games would see")
    if reason := uinput_unavailable_reason():
        skip(reason)
    for tool in ("kwin_wayland", "dbus-run-session", "xprop", "xdotool"):
        if not shutil.which(tool):
            skip(f"{tool} is not installed")
    if not (Path(args.game_dir) / "kaynak_kap.rc4").exists():
        skip(f"original assets not found in {args.game_dir}")
    out = Path(args.out).resolve() if args.out else Path(tempfile.mkdtemp(prefix="c4-window-modes-"))
    out.mkdir(parents=True, exist_ok=True)
    kwin = out / "kwin"
    for sub in ("home", "config", "data"):
        (kwin / sub).mkdir(parents=True, exist_ok=True)
    status = out / "status"
    status.unlink(missing_ok=True)
    command = [sys.executable, str(Path(__file__).resolve()), "--inside", "--runtime", str(Path(args.runtime).resolve()),
               "--game-dir", str(Path(args.game_dir).resolve()), "--out", str(out), "--renderer", args.renderer,
               "--menu-delay", str(args.menu_delay), "--race-delay", str(args.race_delay),
               "--source-frames", str(args.source_frames)]
    session = out / "session.sh"
    session.write_text("#!/bin/sh\n"
                       f"cd {shlex.quote(os.getcwd())}\n"
                       f"{shlex.join(command)} > {shlex.quote(str(out / 'inside.log'))} 2>&1\n"
                       f"echo $? > {shlex.quote(str(status))}\n")
    session.chmod(0o755)
    env = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "WAYLAND_DISPLAY")}
    env.update(HOME=str(kwin / "home"), XDG_CONFIG_HOME=str(kwin / "config"), XDG_DATA_HOME=str(kwin / "data"))
    socket = f"c4-window-modes-{os.getpid()}"
    with open(out / "kwin.log", "w") as kwin_log:
        subprocess.run(["dbus-run-session", "--", "kwin_wayland", "--virtual", "--xwayland",
                        "--width", "1920", "--height", "1080", "--scale", "1", "--socket", socket,
                        "--no-lockscreen", "--no-global-shortcuts", "--no-kactivities",
                        "--exit-with-session", str(session)], env=env, stdout=kwin_log, stderr=subprocess.STDOUT,
                       timeout=1200)
    print((out / "inside.log").read_text(errors="replace") if (out / "inside.log").exists() else "no inside.log")
    code = int(status.read_text().strip()) if status.exists() else 1
    print(f"evidence: {out}")
    if code == 0 and not args.out:
        shutil.rmtree(out, ignore_errors=True)
    return code


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--runtime", required=True)
    parser.add_argument("--game-dir", required=True)
    parser.add_argument("--out")
    parser.add_argument("--renderer", default="opengl")
    parser.add_argument("--menu-delay", type=float, default=10.0)
    parser.add_argument("--race-delay", type=float, default=16.0)
    parser.add_argument("--source-frames", type=int, default=5200)
    parser.add_argument("--inside", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--require-opt-in", action="store_true",
                        help="skip unless C4_UINPUT_TESTS=1 (ctest: the virtual pad is visible system-wide)")
    args = parser.parse_args()
    return inside(args) if args.inside else outside(args)


if __name__ == "__main__":
    sys.exit(main())

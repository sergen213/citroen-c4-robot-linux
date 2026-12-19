#!/usr/bin/env python3
"""Drive the real game with a uinput virtual Xbox 360 pad and check the result.

Flow: main menu (d-pad + A) -> New Game -> colour NEXT -> no ghost -> START ->
race (RT, stick left into the barrier with vibration off, stick right, LT,
Y robot and back, X camera, Start pause and Start resume, Back help, B closes
help) -> Settings from pause (LB/RB tabs, dead zone 30 %, vibration on) ->
DEVAM ET with A -> dead-zone stick test -> pause RESTART + confirm -> the same
barrier crash with vibration on, which must rumble the pad.

The game runs on a private Xvfb with private HOME/XDG dirs and records its
published input (--record). Every step starts with a right-stick click, an
unmapped button whose log line carries the source frame. State at each marker
comes from headless replays of the recording prefix; the full replay must match
the live run's final state, so the prefix states are the live states.

Exit 0 pass, 1 fail, 77 skipped (no /dev/uinput, python-evdev, Xvfb or assets).
"""
from __future__ import annotations

import argparse
import json
import os
import re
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
except ImportError as error:  # python-evdev missing
    skip(f"python-evdev is not installed ({error})")

STICK_MAX = 32767


def start_xvfb(width: int, height: int) -> tuple[subprocess.Popen, str]:
    xvfb = shutil.which("Xvfb")
    if not xvfb:
        skip("Xvfb is not installed")
    read_fd, write_fd = os.pipe()
    proc = subprocess.Popen([xvfb, "-displayfd", str(write_fd), "-screen", "0", f"{width}x{height}x24",
                             "-nolisten", "tcp", "-noreset"], pass_fds=(write_fd,),
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(write_fd)
    with os.fdopen(read_fd) as pipe:
        number = pipe.readline().strip()
    if not number:
        proc.kill()
        raise RuntimeError("Xvfb did not report a display")
    return proc, f":{number}"


class Flow:
    def __init__(self, pad: VirtualX360Pad, log: Path, display: str, shots: Path | None):
        self.pad, self.log, self.display, self.shots = pad, log, display, shots
        self.steps: list[str] = []
        self.t0 = time.monotonic()

    def marker(self, name: str) -> None:
        self.steps.append(name)
        self.pad.tap("RS", 0.12, 0.12)

    def shot(self, name: str) -> None:
        if self.shots and shutil.which("import"):
            subprocess.run(["import", "-display", self.display, "-window", "root",
                            str(self.shots / f"{len(self.steps):02d}-{name}.png")], check=False)

    def wait_log(self, pattern: str, timeout: float) -> bool:
        deadline = time.monotonic() + timeout
        regex = re.compile(pattern)
        while time.monotonic() < deadline:
            if regex.search(self.log.read_text(encoding="utf-8", errors="replace")):
                return True
            time.sleep(0.2)
        return False


def run_flow(flow: Flow, menu_delay: float, race_delay: float) -> None:
    pad = flow.pad
    tap = pad.tap
    time.sleep(menu_delay)
    # Main menu: focus starts nowhere; d-pad down = Tab focuses YENİ OYUN.
    flow.marker("menu")
    tap("DOWN"); tap("A", 0.3, 1.0)                      # -> colour screen
    for _ in range(3): tap("DOWN")                        # colour <, colour >, NEXT
    tap("A", 0.3, 1.0)                                    # -> ghost screen
    tap("DOWN"); tap("DOWN"); tap("A")                    # İstemiyorum (no ghost)
    tap("DOWN"); flow.shot("ghost-start"); tap("A")       # BAŞLA
    time.sleep(race_delay)
    flow.shot("race")

    flow.marker("accelerate")
    pad.axis("RT", 255); time.sleep(4.0)
    flow.marker("steer_left")                             # into the left barrier
    pad.axis("LX", -STICK_MAX); time.sleep(1.5)
    flow.marker("steer_right")
    pad.axis("LX", STICK_MAX); time.sleep(1.5)
    pad.axis("LX", 0); time.sleep(1.0); pad.axis("RT", 0)
    flow.marker("brake")
    pad.axis("LT", 255); time.sleep(1.0); pad.axis("LT", 0)
    flow.marker("robot")
    tap("Y"); time.sleep(3.0)
    flow.marker("car")
    tap("Y"); time.sleep(3.0)
    flow.marker("camera")
    tap("X"); time.sleep(1.0)
    flow.marker("camera_again")
    tap("X"); time.sleep(1.0)
    flow.marker("pause")
    tap("START", 0.3, 1.5); flow.shot("pause")
    flow.marker("start_in_pause")
    tap("START", 0.3, 0.5)
    flow.marker("after_start_in_pause")
    time.sleep(1.0)
    flow.marker("help")
    tap("BACK", 0.3, 1.5); flow.shot("help")
    flow.marker("help_closed")
    tap("B", 0.3, 1.5)

    # Settings from the pause menu: d-pad up (Shift+Tab) reaches SETTINGS.
    flow.marker("settings")
    tap("START", 0.3, 1.0); tap("UP"); tap("A", 0.3, 1.0)
    for _ in range(4): tap("RB")                          # Display -> Controls
    flow.shot("controls-tab")
    for _ in range(12): tap("DOWN", 0.15, 0.15)           # -> Stick dead zone
    tap("RIGHT")                                          # 25 % -> 30 %
    tap("DOWN"); tap("A")                                 # Vibration on
    flow.shot("controls-changed")
    tap("LB"); flow.shot("audio-tab"); tap("RB")          # Audio tab and back
    tap("B", 0.3, 1.0)                                    # close panel
    tap("DOWN"); tap("A", 0.6, 1.5)                       # DEVAM ET with A held across the resume
    flow.marker("resumed")

    # Dead zone 30 %: 27 % travel is ignored, 36 % steers.
    flow.marker("stick_27pct")
    pad.axis("LX", -int(0.27 * STICK_MAX)); time.sleep(1.5)
    flow.marker("stick_36pct")
    pad.axis("LX", -int(0.36 * STICK_MAX)); time.sleep(1.5)
    pad.axis("LX", 0)

    # Pause -> YENİDEN (restart) -> EVET, then the opening barrier crash again.
    flow.marker("restart")
    tap("START", 0.3, 1.0); tap("DOWN"); tap("DOWN"); tap("A", 0.3, 1.0)
    tap("DOWN"); tap("A")
    time.sleep(race_delay)
    flow.marker("crash_accelerate")
    pad.axis("RT", 255); time.sleep(4.0)
    flow.marker("crash_left")
    pad.axis("LX", -STICK_MAX); time.sleep(1.5)
    pad.neutral(); time.sleep(0.5)
    flow.marker("end")


def replay_state(runtime: str, game_dir: str, recording: list[str], frame: int, work: Path, env: dict) -> dict:
    script = work / f"prefix-{frame}.input"
    lines = [line for line in recording if line.strip() and int(line.split()[0]) < frame]
    script.write_text("\n".join(lines) + "\n" if lines else f"0 Up 0\n", encoding="utf-8")
    report = work / f"prefix-{frame}.json"
    report.unlink(missing_ok=True)
    subprocess.run([runtime, "--headless", "--game-dir", game_dir, "--input-script", str(script),
                    "--source-frames", str(frame), "--diagnostics-json", str(report)],
                   env=env, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=600)
    data = json.loads(report.read_text(encoding="utf-8"))
    return data.get("game", data)


def summary(game: dict) -> dict:
    raw = game["source_raw"]
    return {
        "phase": game["phase"], "paused_frames": game["paused_frames"], "hud_speed": game["hud_speed"],
        "arac_ivme": raw["arac_ivme"] / 1024, "heading": raw["arac_gidis_pan"] / 1024,
        "leftright": raw["c4_leftright_yon"] / 1024, "robot_phase": game["robot_phase"],
        "model_robot_ok": raw["model_robot_ok"] / 1024, "camera": raw["camera_tipno"] / 1024,
        "race_clock": raw["t_oyun_zaman"] / 1024,
        "help_visible": game["help_visible"],
    }


KEYS = {"Up", "Down", "Left", "Right", "D", "S", "Space", "C", "Esc", "F1", "MouseRight"}


def recorded_keys(recording: list[str], start: int, end: int) -> dict[str, int]:
    """Frames in [start, end) during which each key was held; UI commands count once."""
    held: dict[str, int] = {}
    state: dict[str, int] = {}
    events: dict[int, list[tuple[str, str]]] = {}
    for line in recording:
        parts = line.split()
        if len(parts) == 3:
            if parts[1] not in KEYS:
                if start <= int(parts[0]) < end:
                    held[parts[1]] = held.get(parts[1], 0) + 1
                continue
            events.setdefault(int(parts[0]), []).append((parts[1], parts[2]))
    for frame in range(0, end):
        for key, value in events.get(frame, []):
            state[key] = 1 if value not in ("0", "0.0") else 0
        if frame >= start:
            for key, value in state.items():
                if value:
                    held[key] = held.get(key, 0) + 1
    return held


def heading_delta(a: float, b: float) -> float:
    return (b - a + 180.0) % 360.0 - 180.0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--runtime", required=True)
    parser.add_argument("--game-dir", required=True)
    parser.add_argument("--out", help="evidence directory (default: a temporary one, removed on pass)")
    parser.add_argument("--display", help="existing X display; default starts a private Xvfb")
    parser.add_argument("--renderer", default="opengl")
    parser.add_argument("--menu-delay", type=float, default=10.0)
    parser.add_argument("--race-delay", type=float, default=16.0)
    parser.add_argument("--source-frames", type=int, default=4200)
    parser.add_argument("--require-opt-in", action="store_true",
                        help="skip unless C4_UINPUT_TESTS=1 (ctest: the virtual pad is visible system-wide)")
    args = parser.parse_args()

    if args.require_opt_in and os.environ.get("C4_UINPUT_TESTS") != "1":
        skip("set C4_UINPUT_TESTS=1 to run; the virtual pad is a system-wide device other running games would see")
    if reason := uinput_unavailable_reason():
        skip(reason)
    if not (Path(args.game_dir) / "kaynak_kap.rc4").exists():
        skip(f"original assets not found in {args.game_dir}")
    runtime = str(Path(args.runtime).resolve())
    game_dir = str(Path(args.game_dir).resolve())
    out = Path(args.out).resolve() if args.out else Path(tempfile.mkdtemp(prefix="c4-pad-flow-"))
    out.mkdir(parents=True, exist_ok=True)
    for sub in ("home", "config", "data", "cache", "shots", "replay"):
        (out / sub).mkdir(exist_ok=True)
    for stale in ("rec.input", "rec.input.state.json", "live.json", "game.log", "ff.jsonl"):
        (out / stale).unlink(missing_ok=True)

    xvfb = None
    display = args.display
    if not display:
        xvfb, display = start_xvfb(1920, 1080)
    pad = VirtualX360Pad(ff_log=str(out / "ff.jsonl"))
    env = {k: v for k, v in os.environ.items() if k != "WAYLAND_DISPLAY"}
    env.update(HOME=str(out / "home"), XDG_CONFIG_HOME=str(out / "config"), XDG_DATA_HOME=str(out / "data"),
               XDG_CACHE_HOME=str(out / "cache"), DISPLAY=display, SDL_VIDEODRIVER="x11", SDL_AUDIODRIVER="dummy")
    log_path = out / "game.log"
    game = None
    try:
        with open(log_path, "w", encoding="utf-8") as log:
            game = subprocess.Popen([runtime, "--game-dir", game_dir, "--renderer", args.renderer,
                                     "--source-frames", str(args.source_frames), "--record", str(out / "rec.input"),
                                     "--diagnostics-json", str(out / "live.json")],
                                    env=env, stdout=log, stderr=subprocess.STDOUT)
            flow = Flow(pad, log_path, display, out / "shots")
            if not flow.wait_log(r"Gamepad added: \d+", 30):
                print("FAIL: the game never reported the virtual pad")
                return 1
            run_flow(flow, args.menu_delay, args.race_delay)
            code = game.wait(timeout=600)
    finally:
        if game and game.poll() is None:
            game.send_signal(signal.SIGTERM)
            game.wait(timeout=30)
        pad.close()
        if xvfb:
            xvfb.terminate()
            xvfb.wait(timeout=10)

    text = log_path.read_text(encoding="utf-8", errors="replace")
    checks: list[tuple[str, bool, str]] = []
    checks.append(("game exit 0", code == 0, f"exit {code}"))
    marks = [int(m) for m in re.findall(r"button down: rightstick \(source frame (\d+)\)", text)]
    if len(marks) != len(flow.steps):
        print(f"FAIL: {len(marks)} marker frames for {len(flow.steps)} steps")
        return 1
    frame = dict(zip(flow.steps, marks))
    recording = (out / "rec.input").read_text(encoding="utf-8").splitlines()

    # The marker states below come from replays (same private HOME, so the same saved
    # menu settings), so the full replay must reproduce the live run exactly.
    headless_env = {k: v for k, v in env.items() if k != "DISPLAY"} | {
        "SDL_VIDEODRIVER": "c4-headless-must-not-open-video", "SDL_AUDIODRIVER": "c4-headless-must-not-open-audio"}
    verdict = subprocess.run([runtime, "--headless", "--game-dir", game_dir, "--replay", str(out / "rec.input")],
                             env=headless_env, capture_output=True, text=True, timeout=900)
    checks.append(("full replay reproduces the live final state", verdict.returncode == 0,
                   verdict.stdout.strip().splitlines()[-1] if verdict.stdout.strip() else verdict.stderr[-300:]))

    states = {name: summary(replay_state(runtime, game_dir, recording, frame[name], out / "replay", headless_env))
              for name in flow.steps}
    keys = {name: recorded_keys(recording, frame[name], frame[nxt])
            for name, nxt in zip(flow.steps, flow.steps[1:])}
    s, k = states, keys

    checks.append(("menu d-pad + A started a race", "Play" in " ".join(recording) and s["accelerate"]["phase"] == "race",
                   f"phase at race step {s['accelerate']['phase']}"))
    checks.append(("RT accelerates", k["accelerate"].get("Up", 0) > 100 and s["steer_left"]["arac_ivme"] > s["accelerate"]["arac_ivme"] + 20,
                   f"Up held {k['accelerate'].get('Up', 0)} frames, speed {s['accelerate']['arac_ivme']:.1f} -> {s['steer_left']['arac_ivme']:.1f}"))
    left = heading_delta(s["steer_left"]["heading"], s["steer_right"]["heading"])
    right = heading_delta(s["steer_right"]["heading"], s["brake"]["heading"])
    checks.append(("stick steers both ways", k["steer_left"].get("Left", 0) > 30 and k["steer_right"].get("Right", 0) > 30
                   and left * right < 0 and abs(left) > 5 and abs(right) > 5,
                   f"Left {k['steer_left'].get('Left', 0)} frames heading {left:+.1f} deg; Right {k['steer_right'].get('Right', 0)} frames heading {right:+.1f} deg"))
    checks.append(("LT brakes", k["brake"].get("Down", 0) > 30 and s["robot"]["arac_ivme"] < s["brake"]["arac_ivme"],
                   f"Down held {k['brake'].get('Down', 0)} frames, speed {s['brake']['arac_ivme']:.1f} -> {s['robot']['arac_ivme']:.1f}"))
    checks.append(("Y turns into the robot", k["robot"].get("D", 0) > 0 and s["car"]["model_robot_ok"] != s["robot"]["model_robot_ok"],
                   f"D {k['robot'].get('D', 0)} frames, model_robot_ok {s['robot']['model_robot_ok']} -> {s['car']['model_robot_ok']}, robot_phase {s['car']['robot_phase']}"))
    checks.append(("Y turns back into the car", k["car"].get("D", 0) > 0 and s["camera"]["model_robot_ok"] == s["robot"]["model_robot_ok"],
                   f"model_robot_ok {s['car']['model_robot_ok']} -> {s['camera']['model_robot_ok']}, robot_phase {s['camera']['robot_phase']}"))
    checks.append(("X changes the camera", k["camera"].get("C", 0) > 0 and s["camera_again"]["camera"] != s["camera"]["camera"]
                   and s["pause"]["camera"] != s["camera_again"]["camera"],
                   f"camera {s['camera']['camera']} -> {s['camera_again']['camera']} -> {s['pause']['camera']}"))
    paused = s["start_in_pause"]["paused_frames"] - s["pause"]["paused_frames"]
    checks.append(("Start pauses", k["pause"].get("Esc", 0) > 0 and paused > 20, f"paused {paused} of {frame['start_in_pause'] - frame['pause']} frames"))
    resumed = s["help"]["paused_frames"] - s["after_start_in_pause"]["paused_frames"]
    checks.append(("Start resumes from pause", resumed == 0 and k["start_in_pause"].get("Resume", 0) == 1
                   and s["after_start_in_pause"]["phase"] == "race",
                   f"Resume commands {k['start_in_pause'].get('Resume', 0)}, phase {s['after_start_in_pause']['phase']}, paused {resumed} frames afterwards"))
    checks.append(("Back opens help", k["help"].get("F1", 0) > 0 and s["help_closed"]["help_visible"],
                   f"help_visible {s['help_closed']['help_visible']}"))
    checks.append(("B closes help", not s["settings"]["help_visible"], f"help_visible {s['settings']['help_visible']}"))
    conf_path = out / "config" / "citroen-c4-robot" / "runtime.conf"
    conf = conf_path.read_text(encoding="utf-8").splitlines() if conf_path.exists() else []
    checks.append(("Settings via pad: dead zone 30 and vibration saved",
                   "gamepad_deadzone 30" in conf and "vibration on" in conf,
                   ", ".join(line for line in conf if "deadzone" in line or "vibration" in line) or "no runtime.conf"))
    checks.append(("A on DEVAM ET resumes without a jump", k["settings"].get("Resume", 0) == 1 and k["settings"].get("S", 0) == 0
                   and s["resumed"]["phase"] == "race",
                   f"Resume {k['settings'].get('Resume', 0)}, S (jump) {k['settings'].get('S', 0)} frames, phase {s['resumed']['phase']}"))
    checks.append(("RESTART + EVET via pad restarts the race", k["restart"].get("Restart", 0) == 1
                   and s["crash_accelerate"]["phase"] == "race" and s["crash_accelerate"]["race_clock"] < s["restart"]["race_clock"],
                   f"Restart {k['restart'].get('Restart', 0)}, race clock {s['restart']['race_clock']:.0f} -> {s['crash_accelerate']['race_clock']:.0f}"))
    checks.append(("27 % stick ignored with 30 % dead zone", k["stick_27pct"].get("Left", 0) == 0 and k["stick_27pct"].get("Right", 0) == 0,
                   f"Left {k['stick_27pct'].get('Left', 0)} frames"))
    checks.append(("36 % stick steers with 30 % dead zone", k["stick_36pct"].get("Left", 0) > 30,
                   f"Left {k['stick_36pct'].get('Left', 0)} frames"))
    shakes = [(int(f), int(a), r) for f, a, r in re.findall(r"Crash shake at source frame (\d+): amplitude (\d+), rumble (requested|off in settings)", text)]
    requested = [shake for shake in shakes if shake[2] == "requested"]
    ff = [json.loads(line) for line in (out / "ff.jsonl").read_text().splitlines()] if (out / "ff.jsonl").exists() else []
    plays = [entry for entry in ff if entry.get("kind") == "play" and entry.get("type") == 0x50]
    off = [shake for shake in shakes if shake[0] < frame["settings"]]
    checks.append(("barrier crash with vibration off: shake, no rumble",
                   bool(off) and all(r != "requested" for _, _, r in off),
                   f"shakes before Settings at frames {[f for f, _, _ in off]}: {[r for _, _, r in off]}"))
    late = [shake for shake in requested if shake[0] >= frame["crash_accelerate"]]
    checks.append(("barrier crash with vibration on rumbles the pad",
                   bool(late) and len(plays) >= len(requested) and {a for _, a, _ in requested} <= {p.get("strong") for p in plays},
                   f"{len(requested)} rumble requests (frame, amplitude) {[(f, a) for f, a, _ in requested]}; "
                   f"{len(plays)} FF_RUMBLE plays (strong, weak, ms) {[(p.get('strong'), p.get('weak'), p.get('length_ms')) for p in plays]}"))

    report = {"display": display, "steps": frame, "states": states, "keys": keys, "shakes": shakes,
              "ff": ff, "checks": [{"name": n, "pass": p, "detail": d} for n, p, d in checks]}
    (out / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    failed = 0
    for name, passed, detail in checks:
        failed += not passed
        print(f"{'PASS' if passed else 'FAIL'}: {name}: {detail}")
    print(f"evidence: {out}")
    if not failed and not args.out:
        shutil.rmtree(out, ignore_errors=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

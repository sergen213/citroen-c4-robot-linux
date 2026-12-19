#!/usr/bin/env python3
"""Run native gameplay with --headless on the imported original assets: no display,
no audio device, deterministic source state, script-driven progress, private outputs."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

MENU_PHASE = 0  # game::GamePhase::menu
COUNTDOWN_PHASE = 3  # game::GamePhase::countdown


def run(runtime, game_dir, root, name, *arguments):
    config = root / f"{name}-config"
    data = root / f"{name}-data"
    config.mkdir()
    data.mkdir()
    environment = {key: value for key, value in os.environ.items()
                   if key not in ("DISPLAY", "WAYLAND_DISPLAY")}
    # Any attempt to open a window or audio device fails loudly with these drivers.
    environment.update(XDG_CONFIG_HOME=str(config), XDG_DATA_HOME=str(data),
                       SDL_VIDEODRIVER="c4-headless-must-not-open-video",
                       SDL_AUDIODRIVER="c4-headless-must-not-open-audio")
    diagnostics = root / f"{name}.json"
    completed = subprocess.run(
        [str(runtime), "--game-dir", str(game_dir), "--headless",
         "--diagnostics-json", str(diagnostics), *arguments],
        env=environment, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=120)
    if completed.returncode != 0:
        raise AssertionError(f"{name}: exit {completed.returncode}\n{completed.stdout}\n{completed.stderr}")
    written = [path for directory in (config, data) for path in directory.rglob("*")]
    if written:
        raise AssertionError(f"{name}: headless run wrote into XDG dirs: {written}")
    return json.loads(diagnostics.read_text()), diagnostics, environment


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--game-dir", required=True, type=Path)
    parser.add_argument("--input-script", required=True, type=Path)
    args = parser.parse_args()
    script = ["--input-script", str(args.input_script.resolve()), "--source-frames", "320"]
    with tempfile.TemporaryDirectory(prefix="citroen-headless-") as directory:
        root = Path(directory)
        first, first_path, environment = run(args.runtime, args.game_dir, root, "first", *script)
        second, _, _ = run(args.runtime, args.game_dir, root, "second", *script)
        idle, _, _ = run(args.runtime, args.game_dir, root, "idle", "--source-frames", "320")

        for report in (first, idle):
            assert report["runtime_kind"] == "native-headless", report["runtime_kind"]
            assert report["target_reached"] and report["completed_source_frames"] == 320
            assert report["finite_stop_failure_reason"] is None
            assert report["game"]["audio_device_open"] is False
            assert report["game"]["source_state"]["completed_source_frames"] == 320
        assert first["input_scenario_finished"] is True
        assert first["game"] == second["game"], "identical headless runs diverged"
        assert first["game"]["source_state"]["phase"] != MENU_PHASE, "input script did not leave the menu"
        assert idle["game"]["source_state"]["phase"] == MENU_PHASE, "idle run left the menu without input"
        # 10 s after Play (intro then lights), the race has not started; the clock is 32 Hz exact.
        assert first["game"]["source_state"]["phase"] == COUNTDOWN_PHASE, first["game"]["source_state"]["phase"]
        assert first["game"]["source_raw"]["ghost_yaris_start"] == 0, "race started before the green light"
        assert first["game"]["audio_rendered_frames"] == 320 * 1500, first["game"]["audio_rendered_frames"]

        # Diagnostics are exclusively created: an existing report is never overwritten.
        before = first_path.read_bytes()
        refused = subprocess.run(
            [str(args.runtime), "--game-dir", str(args.game_dir), "--headless",
             "--diagnostics-json", str(first_path), *script],
            env=environment, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=120)
        assert refused.returncode != 0, "existing diagnostics file was accepted"
        assert first_path.read_bytes() == before, "existing diagnostics file was modified"
    print("headless: deterministic, script-driven, no display/audio device, private outputs")


if __name__ == "__main__":
    main()

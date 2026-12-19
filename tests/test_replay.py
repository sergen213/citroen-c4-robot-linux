#!/usr/bin/env python3
"""End-to-end --replay on the imported original assets: a sidecar written by the
recorder's writer from a headless run must replay to an identical final source
state, a mutated sidecar must fail on the mutated key, and a missing sidecar
must report that no comparison was possible. Nothing touches XDG dirs."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--state-tool", required=True, type=Path)
    parser.add_argument("--game-dir", required=True, type=Path)
    parser.add_argument("--input-script", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="citroen-replay-") as directory:
        root = Path(directory)
        config, data = root / "config", root / "data"
        config.mkdir()
        data.mkdir()
        environment = {key: value for key, value in os.environ.items()
                       if key not in ("DISPLAY", "WAYLAND_DISPLAY")}
        environment.update(XDG_CONFIG_HOME=str(config), XDG_DATA_HOME=str(data),
                           SDL_VIDEODRIVER="c4-headless-must-not-open-video",
                           SDL_AUDIODRIVER="c4-headless-must-not-open-audio")

        def run(*arguments):
            return subprocess.run([str(args.runtime), "--game-dir", str(args.game_dir), "--headless", *arguments],
                                  env=environment, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  text=True, timeout=120)

        recording = root / "session.input"
        shutil.copyfile(args.input_script, recording)
        report = root / "session.json"
        made = run("--input-script", str(recording), "--source-frames", "320", "--diagnostics-json", str(report))
        assert made.returncode == 0, made.stdout + made.stderr
        sidecar = root / "session.input.state.json"
        subprocess.run([str(args.state_tool), str(report), str(sidecar)], check=True, timeout=30)
        state = json.loads(sidecar.read_text())
        assert state["completed_source_frames"] == 320
        assert state["source_state"]["completed_source_frames"] == 320

        replay = run("--replay", str(recording))
        assert replay.returncode == 0, replay.stdout + replay.stderr
        assert "Replay OK" in replay.stdout and "ghost saving is disabled" in replay.stdout, replay.stdout

        mutated = root / "mutated.input"
        shutil.copyfile(recording, mutated)
        state["source_state"]["rng_calls"] += 1
        (root / "mutated.input.state.json").write_text(json.dumps(state))
        mismatch = run("--replay", str(mutated))
        assert mismatch.returncode == 1, mismatch.stdout + mismatch.stderr
        assert re.search(r"first differing key: source_state\.rng_calls: recorded \d+, replayed \d+",
                         mismatch.stdout), mismatch.stdout

        bare = root / "bare.input"
        shutil.copyfile(recording, bare)
        unverified = run("--replay", str(bare))
        assert unverified.returncode == 2, unverified.stdout + unverified.stderr
        assert "no comparison was possible" in unverified.stdout, unverified.stdout

        written = list(config.rglob("*")) + list(data.rglob("*"))
        assert not written, f"replay wrote into XDG dirs: {written}"
    print("replay: identical state passes, mutated state fails on its key, missing sidecar is reported")


if __name__ == "__main__":
    main()

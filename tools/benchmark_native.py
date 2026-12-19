#!/usr/bin/env python3
"""Benchmark actual native source320 gameplay, not inspection or synthetic scenes.

Default: masks 0..7 x off/standard/high, then untouched Original/Enhanced/Ultra
presets, each with an isolated cold/warm XDG cache pair. Run on a real SDL display.
Outputs must be outside the tracked repository (ignored work/ is allowed) and the
read-only original game directory.
No performance thresholds, hidden-state parity, input-to-photon or VRR claims.

--suite perf runs the Classic/Enhanced/Ultra presets on OpenGL and Vulkan for frame
pacing. With --present-trace (tools/perf_present_trace.c built as a shared library)
every present is timestamped, giving avg FPS, median/p95/p99 frame time and 1%/0.1%
lows. Every run is wrapped in an exec probe that records the runtime's own peak RSS,
CPU time and per-process amdgpu VRAM/GTT/GFX-busy time (drm fdinfo). --private-kwin
runs each process inside an invisible virtual KWin (tools/perf_private_kwin.sh).
"""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import signal
import statistics
import struct
import subprocess
import sys
import time
import unittest


SOURCE_FRAMES = 320
SOURCE_FIELDS = ("source_raw", "source_vector_raw", "source_array_raw", "source_state")
SOURCE_PROFILE = dict.fromkeys(("atq", "mtq", "stq", "cgm", "shq", "ano", "bloom"), 0)
REPO = Path(__file__).resolve().parents[1]
INPUT = REPO / "tests" / "source_backend_compare.input"
PRIVATE_KWIN = REPO / "tools" / "perf_private_kwin.sh"
PERF_CASES = (("original", "opengl", []), ("original", "vulkan", ["--renderer", "vulkan"]),
              ("enhanced", "opengl", ["--renderer", "opengl"]), ("enhanced", "vulkan", []),
              ("ultra", "vulkan", []))  # Ultra requests RT, which the CLI rejects on OpenGL.
TRACE_RECORD = struct.Struct("<QQQ")  # present entry ns, present return ns, acquire ns since previous present
PROBE_INTERVAL_SECONDS = 0.05
LIMITATIONS = [
    "Exact equality compares only existing reported source_raw/source_vector_raw/"
    "source_array_raw/source_state dictionaries, not hidden engine state or pixels.",
    "Source ticks, not render presents, are authoritative; a --frames safety stop "
    "before source320 is incomplete, never a successful shorter benchmark.",
    "Wall time includes process startup, scene preparation and shutdown; it is not "
    "CPU frame time. Runtime GPU/CPU distributions are retained only when measured.",
    "A fresh XDG cache is cold only for these isolated paths; OS/device/compositor "
    "caches and externally configured driver cache paths are not flushed.",
    "Warm means a second actual process uses the same cache path, not a proven "
    "pipeline-cache hit or guaranteed faster rendering.",
    "Scripted accepted-tick input and presentation intervals do not measure "
    "input-to-photon latency, scanout, physical VRR or full original parity.",
    "Capture hashes identify files; different hashes are not image-quality acceptance.",
    "Unsupported features/fallbacks are reported as observed, not counted as successful "
    "hardware effect acceptance. OpenGL GPU/upload/cache timing may be unavailable.",
]


def positive_int(value):
    number = int(value)
    if number <= 0:
        raise argparse.ArgumentTypeError("must be positive")
    return number


def positive_seconds(value):
    number = float(value)
    if not math.isfinite(number) or number <= 0:
        raise argparse.ArgumentTypeError("must be positive and finite")
    return number


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", type=Path, help="Actual executable native CLI")
    parser.add_argument("--game-dir", type=Path, help="Read-only installed original assets")
    parser.add_argument("--out-dir", type=Path, help="New external evidence directory")
    parser.add_argument("--suite", choices=("all", "masks", "presets", "perf"), default="all")
    parser.add_argument("--backends", nargs="+", choices=("opengl", "vulkan"), default=["opengl", "vulkan"],
                        help="Backends for --suite perf (default both)")
    parser.add_argument("--source-frames", type=positive_int, default=SOURCE_FRAMES,
                        help=f"Completed 32 Hz source ticks per run (default {SOURCE_FRAMES})")
    parser.add_argument("--source-profile", choices=("zero", "preset"), default="zero",
                        help="zero passes every --source-* selector as 0 (default); preset leaves "
                             "the preset's own source selectors untouched")
    parser.add_argument("--phases", nargs="+", choices=("cold", "warm"), default=["cold", "warm"],
                        help="Cache phases per repeat (default cold warm)")
    parser.add_argument("--no-capture", action="store_true",
                        help="Do not write a final frame capture (keeps the capture frame out of pacing data)")
    parser.add_argument("--present-trace", type=Path, metavar="LIB",
                        help="LD_PRELOAD present tracer built from tools/perf_present_trace.c")
    parser.add_argument("--warmup-seconds", type=float, default=3.0,
                        help="Presents in the first N trace seconds are excluded from steady stats (default 3)")
    parser.add_argument("--private-kwin", action="store_true",
                        help="Run every process inside an invisible virtual KWin of --width x --height")
    parser.add_argument("--masks", nargs="+", type=int, choices=range(8), default=list(range(8)))
    parser.add_argument("--denoising", nargs="+", choices=("off", "standard", "high"),
                        default=["off", "standard", "high"])
    parser.add_argument("--presets", nargs="+", choices=("original", "enhanced", "ultra"),
                        default=["original", "enhanced", "ultra"])
    parser.add_argument("--repeats", type=positive_int, default=1,
                        help="Independent cold/warm pairs per configuration (default 1)")
    parser.add_argument("--width", type=positive_int, default=640)
    parser.add_argument("--height", type=positive_int, default=480)
    parser.add_argument("--timeout", type=positive_seconds, default=120,
                        help="Bounded seconds per native process (default 120)")
    parser.add_argument("--frames", type=positive_int,
                        help="Optional positive present-count safety bound, NOT the source target")
    parser.add_argument("--material-override", action="append", default=[], metavar="NAME=M,R[,F]",
                        help="Repeatable exact native CLI material override; applied to every run")
    parser.add_argument("--self-check", action="store_true",
                        help="Run one stdlib parsing/source-comparison test without a runtime")
    args = parser.parse_args(argv)
    if not math.isfinite(args.warmup_seconds) or args.warmup_seconds < 0:
        parser.error("--warmup-seconds must be finite and non-negative")
    if not args.self_check:
        for name in ("runtime", "game_dir", "out_dir"):
            if getattr(args, name) is None:
                parser.error(f"--{name.replace('_', '-')} is required")
    return args


def source_tuple(data):
    game = data.get("game")
    if not isinstance(game, dict):
        return None
    values = [game.get(key) for key in SOURCE_FIELDS]
    return dict(zip(SOURCE_FIELDS, values)) if all(isinstance(v, dict) and v for v in values) else None


def source_complete(data, frames=SOURCE_FRAMES, profile=SOURCE_PROFILE):
    """profile None accepts the preset's observed source profile."""
    game = data.get("game") or {}
    state = game.get("source_state") or {}
    return (data.get("runtime_kind") == "native-game"
            and all(data.get(key) == frames for key in
                    ("source_frames", "requested_source_frames", "completed_source_frames"))
            and data.get("last_source_frame_index") == frames - 1
            and data.get("target_reached") is True
            and data.get("finite_stop_failure_reason") is None
            and data.get("input_scenario_finished") is True
            and game.get("source_callback_frames") == frames
            and state.get("completed_source_frames") == frames
            and state.get("last_source_frame_index") == frames - 1
            and (game.get("source_profile") == profile if profile is not None
                 else isinstance(game.get("source_profile"), dict))
            and source_tuple(data) is not None)


def compare_source(reference, current):
    if reference is None or current is None:
        return {"status": "unavailable", "different_fields": []}
    different = [key for key in SOURCE_FIELDS if reference[key] != current[key]]
    return {"status": "different" if different else "equal", "different_fields": different}


def distribution(values):
    """Nearest-rank p95; never manufacture samples from a reported average."""
    if not values:
        return None
    ordered = sorted(values)
    return {"samples": len(ordered), "median": statistics.median(ordered),
            "p95": ordered[math.ceil(len(ordered) * .95) - 1],
            "p95_method": "nearest_rank"}


def frame_stats(intervals_ms):
    """Present-to-present pacing. Lows are the FPS of the mean of the slowest 1%/0.1%
    intervals (at least one interval); percentiles use nearest rank."""
    if not intervals_ms:
        return None
    ordered = sorted(intervals_ms)
    count = len(ordered)
    rank = lambda q: ordered[max(math.ceil(count * q) - 1, 0)]
    slowest = lambda q: ordered[count - max(math.ceil(count * q), 1):]
    total = sum(ordered)
    return {"intervals": count, "span_seconds": total / 1000.0,
            "avg_fps": 1000.0 * count / total if total else None,
            "median_ms": statistics.median(ordered), "p95_ms": rank(.95), "p99_ms": rank(.99),
            "p999_ms": rank(.999), "max_ms": ordered[-1],
            "low_1pct_fps": 1000.0 / statistics.fmean(slowest(.01)),
            "low_0_1pct_fps": 1000.0 / statistics.fmean(slowest(.001))}


def summary_ms(values):
    if not values:
        return None
    ordered = sorted(values)
    return {"median_ms": statistics.median(ordered),
            "p95_ms": ordered[math.ceil(len(ordered) * .95) - 1], "max_ms": ordered[-1]}


def present_trace_stats(path, warmup_seconds):
    """Pacing from a perf_present_trace dump. cpu_side = interval - present call - acquire,
    i.e. frame work on the render thread including driver waits outside present/acquire."""
    data = path.read_bytes()
    records = [TRACE_RECORD.unpack_from(data, offset)
               for offset in range(0, len(data) - len(data) % TRACE_RECORD.size, TRACE_RECORD.size)]
    result = {"presents": len(records), "warmup_seconds": warmup_seconds, "windows": {}}
    if len(records) < 2:
        return result
    start = records[0][1] + int(warmup_seconds * 1e9)
    for window, first in (("all", 1), ("steady", next((i for i, r in enumerate(records) if r[1] >= start),
                                                       len(records)))):
        first = max(first, 1)
        frames = records[first:]
        intervals = [(cur[1] - prev[1]) / 1e6 for prev, cur in zip(records[first - 1:], frames)]
        present = [(r[1] - r[0]) / 1e6 for r in frames]
        acquire = [r[2] / 1e6 for r in frames]
        stats = frame_stats(intervals)
        if stats:
            stats.update(present_call=summary_ms(present), acquire=summary_ms(acquire),
                         cpu_side=summary_ms([i - p - a for i, p, a in zip(intervals, present, acquire)]))
        result["windows"][window] = stats
    return result


def drm_fdinfo(pid):
    """Per-process amdgpu usage, deduplicated by drm-client-id (KiB / ns)."""
    clients = {}
    try:
        entries = os.listdir(f"/proc/{pid}/fdinfo")
    except OSError:
        return None
    for entry in entries:
        try:
            with open(f"/proc/{pid}/fdinfo/{entry}", encoding="utf-8") as handle:
                fields = dict(line.split(":", 1) for line in handle if ":" in line)
        except OSError:
            continue
        client = fields.get("drm-client-id")
        if client is None:
            continue
        number = lambda key: int(fields.get(key, "0").split()[0] or 0)
        clients[client.strip()] = {"vram_kib": number("drm-resident-vram") or number("drm-memory-vram"),
                                   "gtt_kib": number("drm-resident-gtt") or number("drm-memory-gtt"),
                                   "gfx_ns": number("drm-engine-gfx")}
    if not clients:
        return None
    return {key: sum(client[key] for client in clients.values()) for key in ("vram_kib", "gtt_kib", "gfx_ns")}


def device_vram_kib():
    for card in sorted(Path("/sys/class/drm").glob("card[0-9]*/device/mem_info_vram_used")):
        try:
            return int(card.read_text()) // 1024
        except (OSError, ValueError):
            continue
    return None


def exec_probe(output, command):
    """Run command as a direct child; record its own peak RSS/CPU time (wait4) and
    sampled per-process GPU memory. Device VRAM is device-wide (all clients)."""
    process = subprocess.Popen(command)
    record = {"command": command, "pid": process.pid, "sample_interval_seconds": PROBE_INTERVAL_SECONDS,
              "host_loadavg_before": os.getloadavg(),
              "device_vram_kib_before": device_vram_kib(), "device_vram_kib_peak": None,
              "process_vram_kib_peak": None, "process_gtt_kib_peak": None, "process_gfx_busy_ns": None,
              "samples": 0}
    started = time.monotonic()
    while True:
        pid, status, usage = os.wait4(process.pid, os.WNOHANG)
        if pid:
            break
        sample, device = drm_fdinfo(process.pid), device_vram_kib()
        record["samples"] += 1
        if device is not None:
            record["device_vram_kib_peak"] = max(record["device_vram_kib_peak"] or 0, device)
        if sample:
            record["process_vram_kib_peak"] = max(record["process_vram_kib_peak"] or 0, sample["vram_kib"])
            record["process_gtt_kib_peak"] = max(record["process_gtt_kib_peak"] or 0, sample["gtt_kib"])
            record["process_gfx_busy_ns"] = sample["gfx_ns"]  # cumulative; last sample before exit
        time.sleep(PROBE_INTERVAL_SECONDS)
    process.returncode = os.waitstatus_to_exitcode(status)
    record.update(exit_code=process.returncode, wall_seconds=time.monotonic() - started,
                  host_loadavg_after=os.getloadavg(),
                  peak_rss_kib=usage.ru_maxrss, user_cpu_seconds=usage.ru_utime,
                  system_cpu_seconds=usage.ru_stime, major_faults=usage.ru_majflt,
                  voluntary_context_switches=usage.ru_nvcsw, involuntary_context_switches=usage.ru_nivcsw)
    write_json(Path(output), record)
    return process.returncode if process.returncode >= 0 else 128 - process.returncode


def cache_snapshot(path):
    files = []
    for item in sorted(path.rglob("*")):
        if item.is_file() and not item.is_symlink():
            files.append({"path": str(item.relative_to(path)), "bytes": item.stat().st_size})
    return {"files": files, "total_bytes": sum(item["bytes"] for item in files)}


def reported_distribution(data, count_key, median_key, p95_key):
    if not data.get(count_key, 0) or median_key not in data or p95_key not in data:
        return None
    return {key: data[key] for key in (count_key, median_key, p95_key)}


def measured_evidence(data):
    gpu = data.get("vulkan") or {}
    return {
        "timings": data.get("timings"),
        "history_epoch": data.get("history_epoch"),
        "gpu": {key: value for key, value in gpu.items()
                if key.startswith("gpu_") and key not in ("gpu_median_ns", "gpu_p95_ns")},
        "gpu_distribution_ns": reported_distribution(gpu, "gpu_distribution_samples", "gpu_median_ns", "gpu_p95_ns"),
        "uploads": {key: value for key, value in gpu.items()
                    if key.startswith(("upload_", "frame_upload_"))
                    and key not in ("upload_gpu_median_ns", "upload_gpu_p95_ns")},
        "upload_gpu_distribution_ns": reported_distribution(gpu, "upload_gpu_samples",
                                                           "upload_gpu_median_ns", "upload_gpu_p95_ns"),
        "pipeline_cache": {key: value for key, value in gpu.items() if key.startswith("pipeline_cache_")},
        "features": {key: value for key, value in gpu.items()
                     if key.startswith("rt_") or key in ("raytracing", "resolved_graphics", "pbr_draw_calls",
                         "quality_fallback_reason", "frames", "world_draw_calls", "validation_enabled", "validation_errors")},
        "graphics": data.get("graphics"), "window": data.get("window"),
        "display": data.get("display"), "backend": data.get("backend"),
        "device": {key: gpu[key] for key in ("device_name", "api_version", "driver_version", "vendor_id",
                                            "device_id", "present_mode") if key in gpu},
        "opengl": data.get("opengl"),
    }


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2, allow_nan=False) + "\n", encoding="utf-8")


def configurations(args):
    cases = []
    if args.suite in ("all", "masks"):
        cases.extend((f"mask{mask}-{mode}", ["--quality", "custom", "--renderer", "vulkan",
                      "--denoising", mode] +
                      [value for flag, bit in (("--rt-reflections", 1), ("--rt-shadows", 2), ("--rt-gi", 4))
                       for value in (flag, "on" if mask & bit else "off")])
                     for mask in dict.fromkeys(args.masks) for mode in dict.fromkeys(args.denoising))
    if args.suite in ("all", "presets"):
        # No backend, RT or denoising flags: these must exercise the actual preset.
        cases.extend((f"preset-{preset}", ["--quality", preset]) for preset in dict.fromkeys(args.presets))
    if args.suite == "perf":
        # The preset's native backend gets no --renderer flag; the other backend is explicit.
        cases.extend((f"{'gl' if backend == 'opengl' else 'vk'}-{preset}", ["--quality", preset] + extra)
                     for preset, backend, extra in PERF_CASES
                     if preset in args.presets and backend in args.backends)
    return cases


def run_native(command, directory, environment, timeout):
    record = {"command": command, "cwd": str(directory), "exit_code": None, "timed_out": False,
              "stdout": str(directory / "stdout.txt"), "stderr": str(directory / "stderr.txt")}
    write_json(directory / "command.json", {"command": command, "cwd": str(directory),
               "XDG_CACHE_HOME": environment["XDG_CACHE_HOME"],
               "XDG_CONFIG_HOME": environment["XDG_CONFIG_HOME"], "timeout_seconds": timeout})
    started = time.perf_counter()
    try:
        with (directory / "stdout.txt").open("wb") as stdout, (directory / "stderr.txt").open("wb") as stderr:
            process = subprocess.Popen(command, cwd=directory, env=environment, stdout=stdout,
                                       stderr=stderr, start_new_session=True)
            try:
                record["exit_code"] = process.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                record["timed_out"] = True
            finally:
                # Own/reap the direct child and kill its group on timeout/cancellation.
                if record["exit_code"] is None:
                    try:
                        os.killpg(process.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    record["exit_code"] = process.wait()
    except OSError as error:
        record["launch_error"] = str(error)
    record["wall_seconds"] = time.perf_counter() - started
    return record


def run_metrics(record):
    """Flat per-run numbers for the markdown table; None where not measured."""
    data = record.get("diagnostics") or {}
    probe = record.get("probe") or {}
    trace = (record.get("present_trace") or {}).get("windows", {}).get("steady") or {}
    frames = data.get("rendered_frames") or 0
    vulkan = data.get("vulkan") or {}
    timings = data.get("timings") or {}
    draws = data.get("draw_calls") or {}
    scene_draws = (data.get("scene") or {}).get("draw_calls")
    if data.get("backend") == "opengl":
        draw_calls = (scene_draws + draws.get("ui", 0)) / frames if frames and scene_draws is not None else None
    else:
        draw_calls = vulkan.get("draw_calls")
    gfx = probe.get("process_gfx_busy_ns")
    cpu = (probe.get("user_cpu_seconds") or 0) + (probe.get("system_cpu_seconds") or 0)
    get = lambda block, key: (block or {}).get(key)
    return {"presents": frames, "avg_fps": trace.get("avg_fps"), "median_ms": trace.get("median_ms"),
            "p95_ms": trace.get("p95_ms"), "p99_ms": trace.get("p99_ms"), "max_ms": trace.get("max_ms"),
            "low_1pct_fps": trace.get("low_1pct_fps"), "low_0_1pct_fps": trace.get("low_0_1pct_fps"),
            "cpu_side_median_ms": get(trace.get("cpu_side"), "median_ms"),
            "present_median_ms": get(trace.get("present_call"), "median_ms"),
            "acquire_median_ms": get(trace.get("acquire"), "median_ms"),
            "runtime_frame_cpu_median_ms": get(timings.get("frame_cpu_elapsed_until_draw_return_ms"), "median_ms"),
            "runtime_frame_cpu_p95_ms": get(timings.get("frame_cpu_elapsed_until_draw_return_ms"), "p95_ms"),
            "vk_gpu_median_ms": vulkan["gpu_median_ns"] / 1e6 if vulkan.get("gpu_median_ns") else None,
            "vk_gpu_p95_ms": vulkan["gpu_p95_ns"] / 1e6 if vulkan.get("gpu_p95_ns") else None,
            "gfx_busy_ms_per_frame": gfx / 1e6 / frames if gfx and frames else None,
            "process_cpu_ms_per_frame": 1000.0 * cpu / frames if cpu and frames else None,
            "draw_calls_per_frame": draw_calls,
            "peak_rss_mib": probe["peak_rss_kib"] / 1024 if probe.get("peak_rss_kib") else None,
            "peak_vram_mib": probe["process_vram_kib_peak"] / 1024 if probe.get("process_vram_kib_peak") else None,
            "peak_gtt_mib": probe["process_gtt_kib_peak"] / 1024 if probe.get("process_gtt_kib_peak") else None,
            "wall_seconds": record.get("wall_seconds")}


TABLE_COLUMNS = (("avg_fps", "avg FPS", 1), ("median_ms", "median ms", 2), ("p95_ms", "p95 ms", 2),
                 ("p99_ms", "p99 ms", 2), ("low_1pct_fps", "1% low", 1), ("low_0_1pct_fps", "0.1% low", 1),
                 ("cpu_side_median_ms", "CPU side ms", 2), ("present_median_ms", "present ms", 3),
                 ("acquire_median_ms", "acquire ms", 3), ("vk_gpu_p95_ms", "VK GPU p95 ms", 2),
                 ("gfx_busy_ms_per_frame", "GFX busy ms/f", 2), ("process_cpu_ms_per_frame", "proc CPU ms/f", 2),
                 ("draw_calls_per_frame", "draws/f", 0), ("peak_rss_mib", "RSS MiB", 0),
                 ("peak_vram_mib", "VRAM MiB", 0), ("peak_gtt_mib", "GTT MiB", 0))


def markdown_report(summary):
    def cell(value, digits):
        return "–" if value is None else f"{value:.{digits}f}"
    header = "| config | phase | runs | " + " | ".join(label for _, label, _ in TABLE_COLUMNS) + " |"
    lines = [f"# Native benchmark {summary['status']}", "",
             f"Runtime `{summary['runtime']}`, {summary['width']}x{summary['height']}, "
             f"{summary['source_frames_target']} source ticks, source profile {summary['source_profile_mode']}, "
             f"steady window excludes the first {summary['warmup_seconds']} s of presents.", "",
             "Medians across ok runs. Frame stats come from per-present timestamps (LD_PRELOAD tracer); "
             "lows = FPS of the mean of the slowest 1%/0.1% intervals. CPU side = interval − present call − "
             "acquire. VK GPU p95 = runtime timestamp queries over the last 2048 frames (steady frames dominate "
             "the tail). GFX busy and proc CPU are per present over the whole run (amdgpu fdinfo "
             "drm-engine-gfx; wait4 user+sys). GL draws/f = mean of cumulative counters; VK draws/f = last "
             "frame. RSS = wait4 ru_maxrss; VRAM/GTT = peak per-process drm-resident.", "", header,
             "|" + "---|" * (len(TABLE_COLUMNS) + 3)]
    per_run = ["", "## Runs", "", "| run | ok | " + " | ".join(label for _, label, _ in TABLE_COLUMNS) + " |",
               "|" + "---|" * (len(TABLE_COLUMNS) + 2)]
    for name in dict.fromkeys(r["configuration"] for r in summary["runs"]):
        for phase in dict.fromkeys(r["phase"] for r in summary["runs"]):
            runs = [r for r in summary["runs"] if r["configuration"] == name and r["phase"] == phase]
            ok = [run_metrics(r) for r in runs if r["ok"]]
            values = [statistics.median(v) if (v := [m[key] for m in ok if m[key] is not None]) else None
                      for key, _, _ in TABLE_COLUMNS]
            lines.append(f"| {name} | {phase} | {len(ok)}/{len(runs)} | "
                         + " | ".join(cell(v, d) for v, (_, _, d) in zip(values, TABLE_COLUMNS)) + " |")
            for run in runs:
                metrics = run_metrics(run)
                per_run.append(f"| {name}-{run['repeat']:03d}-{phase} | {'yes' if run['ok'] else 'NO'} | "
                               + " | ".join(cell(metrics[key], d) for key, _, d in TABLE_COLUMNS) + " |")
    return "\n".join(lines + per_run) + "\n"


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ["--exec-probe"]:
        if len(argv) < 4 or argv[2] != "--":
            raise SystemExit("usage: benchmark_native.py --exec-probe OUT.json -- command...")
        return exec_probe(argv[1], argv[3:])
    if argv[:1] == ["--report"]:
        if len(argv) != 2:
            raise SystemExit("usage: benchmark_native.py --report SUMMARY.json  (rewrites summary.md beside it)")
        path = Path(argv[1])
        summary = json.loads(path.read_text(encoding="utf-8"))
        for record in summary["runs"]:
            record["metrics"] = run_metrics(record)
        path.with_suffix(".md").write_text(markdown_report(summary), encoding="utf-8")
        return 0
    args = parse_args(argv)
    if args.self_check:
        result = unittest.TextTestRunner().run(unittest.defaultTestLoader.loadTestsFromTestCase(SelfCheck))
        return 0 if result.wasSuccessful() else 1
    runtime = args.runtime.resolve(strict=True)
    game_dir = args.game_dir.resolve(strict=True)
    root = args.out_dir.resolve()
    trace_library = args.present_trace.resolve(strict=True) if args.present_trace else None
    if not runtime.is_file() or not os.access(runtime, os.X_OK):
        raise ValueError("--runtime must be an executable file")
    if not game_dir.is_dir():
        raise ValueError("--game-dir must be an existing original asset directory")
    if (root.is_relative_to(REPO) and not root.is_relative_to(REPO / "work")) or root.is_relative_to(game_dir):
        raise ValueError("--out-dir must be outside the tracked repository (work/ allowed) and game directory")
    if not INPUT.is_file():
        raise ValueError(f"Missing original gameplay input: {INPUT}")
    root.mkdir(parents=True, exist_ok=False)
    source_frames = args.source_frames
    profile = SOURCE_PROFILE if args.source_profile == "zero" else None
    summary = {"schema_version": 2, "runtime": str(runtime),
               "runtime_sha256": hashlib.sha256(runtime.read_bytes()).hexdigest(), "game_dir": str(game_dir),
               "out_dir": str(root), "source_frames_target": source_frames, "width": args.width,
               "height": args.height, "private_kwin": args.private_kwin,
               "present_trace_library": str(trace_library) if trace_library else None,
               "warmup_seconds": args.warmup_seconds, "source_profile_mode": args.source_profile,
               "host": {"uname": " ".join(os.uname()), "cpu_governor": next((p.read_text().strip() for p in
                        Path("/sys/devices/system/cpu").glob("cpu0/cpufreq/scaling_governor")), None)},
               "input_script": str(INPUT), "input_sha256": hashlib.sha256(INPUT.read_bytes()).hexdigest(),
               "source_profile": profile, "frames_safety_bound": args.frames,
               "material_overrides": args.material_override,
               "source_comparison_fields": SOURCE_FIELDS, "limitations": LIMITATIONS,
               "inherited_cache_environment": {key: value for key, value in os.environ.items()
                    if key.startswith(("MESA_", "__GL_SHADER_DISK_CACHE", "AMD_", "VK_"))},
               "runs": [], "wall_distributions_seconds": {}, "reference_run": None,
               "status": "running"}
    references = {}  # per observed source profile; presets may legitimately differ
    common = ["--game-dir", str(game_dir), "--windowed", "--width", str(args.width),
              "--height", str(args.height), "--source-frames", str(source_frames),
              "--input-script", str(INPUT), "--vsync", "off", "--frame-limit", "0"]
    if profile is not None:
        common.extend(value for key in SOURCE_PROFILE for value in (f"--source-{key}", "0"))
    common.extend(value for override in args.material_override for value in ("--material-override", override))
    if args.frames is not None:
        common.extend(("--frames", str(args.frames)))
    write_json(root / "summary.json", summary)
    try:
        for name, options in configurations(args):
            for repeat in range(1, args.repeats + 1):
                pair = root / f"{name}-{repeat:03d}"
                cache = pair / "cache"
                cache.mkdir(parents=True)
                for phase in args.phases:
                    directory = pair / phase
                    config = directory / "config"
                    config.mkdir(parents=True)
                    environment = os.environ.copy()
                    environment.update(XDG_CACHE_HOME=str(cache), XDG_CONFIG_HOME=str(config))
                    capture, report = directory / "capture.ppm", directory / "diagnostics.json"
                    probe, trace = directory / "probe.json", directory / "present-trace.bin"
                    command = [str(runtime)] + common + options + ["--diagnostics-json", str(report)]
                    if not args.no_capture:
                        command += ["--capture", str(capture)]
                    # XDG and tracer variables go on the inner command so a private KWin
                    # neither overrides the cache pair nor gets the tracer preloaded.
                    inner = ["env", f"XDG_CACHE_HOME={cache}", f"XDG_CONFIG_HOME={config}"]
                    if trace_library:
                        inner += [f"LD_PRELOAD={trace_library}", f"C4_PERF_PRESENT_TRACE={trace}"]
                    command = [sys.executable, str(Path(__file__).resolve()), "--exec-probe", str(probe), "--",
                               *inner, *command]
                    if args.private_kwin:
                        environment["C4_PERF_SCRATCH"] = str(directory / "private-kwin")
                        command = [str(PRIVATE_KWIN), "--width", str(args.width), "--height", str(args.height),
                                   "--", *command]
                    before = cache_snapshot(cache)
                    record = run_native(command, directory, environment, args.timeout)
                    record.update(configuration=name, repeat=repeat, phase=phase,
                                  cache_before=before, cache_after=cache_snapshot(cache),
                                  XDG_CACHE_HOME=str(cache), XDG_CONFIG_HOME=str(config),
                                  diagnostics_file=str(report), capture={"path": str(capture), "exists": capture.is_file()})
                    if capture.is_file():
                        record["capture"].update(bytes=capture.stat().st_size,
                            sha256=hashlib.sha256(capture.read_bytes()).hexdigest())
                    data = None
                    try:
                        data = json.loads(report.read_text(encoding="utf-8"))
                        if not isinstance(data, dict):
                            raise ValueError("diagnostics root is not an object")
                    except (OSError, ValueError) as error:
                        record["diagnostics_error"] = str(error)
                    record["diagnostics"] = data
                    for key, path in (("probe", probe),):
                        try:
                            record[key] = json.loads(path.read_text(encoding="utf-8"))
                        except (OSError, ValueError) as error:
                            record[f"{key}_error"] = str(error)
                    if trace_library:
                        try:
                            record["present_trace"] = present_trace_stats(trace, args.warmup_seconds)
                        except OSError as error:
                            record["present_trace_error"] = str(error)
                    complete = data is not None and source_complete(data, source_frames, profile)
                    record["source_target_status"] = "complete" if complete else "incomplete"
                    record["source_comparison"] = {"status": "unavailable", "different_fields": []}
                    if data is not None:
                        record["measured"] = measured_evidence(data)
                        sources = data.get("sources") or {}
                        record["input_script_matches"] = sources.get("input_script") == str(INPUT)
                        if complete and record["exit_code"] == 0 and not record["timed_out"]:
                            current = source_tuple(data)
                            key = json.dumps((data.get("game") or {}).get("source_profile"), sort_keys=True)
                            if key not in references:
                                references[key] = current
                                summary.setdefault("reference_runs", {})[key] = str(directory)
                                if summary["reference_run"] is None:
                                    summary["reference_run"] = str(directory)
                            record["source_comparison"] = compare_source(references[key], current)
                    record["ok"] = (complete and record["exit_code"] == 0 and not record["timed_out"]
                                    and (args.no_capture or record["capture"].get("bytes", 0) > 0)
                                    and record.get("input_script_matches") is True
                                    and record["source_comparison"]["status"] == "equal"
                                    and (not trace_library or bool(record.get("present_trace", {}).get("windows"))))
                    record["metrics"] = run_metrics(record)
                    summary["runs"].append(record)
                    write_json(directory / "result.json", record)
                    write_json(root / "summary.json", summary)
                    fps = record["metrics"]["avg_fps"]
                    print(f"{name} #{repeat} {phase}: exit={record['exit_code']} "
                          f"source={record['source_target_status']} "
                          f"tuple={record['source_comparison']['status']} wall={record['wall_seconds']:.3f}s"
                          + (f" steady_fps={fps:.1f}" if fps is not None else ""), flush=True)
        for name, _ in configurations(args):
            summary["wall_distributions_seconds"][name] = {
                phase: distribution([r["wall_seconds"] for r in summary["runs"]
                                     if r["configuration"] == name and r["phase"] == phase and r["ok"]])
                for phase in args.phases}
        summary["status"] = "complete" if all(r["ok"] for r in summary["runs"]) else "failed"
    except KeyboardInterrupt:
        summary["status"] = "interrupted"
    finally:
        write_json(root / "summary.json", summary)
        (root / "summary.md").write_text(markdown_report(summary), encoding="utf-8")
    print(f"Evidence: {root / 'summary.json'}")
    return 0 if summary["status"] == "complete" else 1


class SelfCheck(unittest.TestCase):
    def test_parsing_and_observed_source_comparison(self):
        args = parse_args(["--self-check", "--suite", "masks", "--masks", "0", "7",
                           "--denoising", "high", "--frames", "600",
                           "--material-override", "body=0.2,0.8", "--material-override", "glass=0,0.1,0.9"])
        self.assertEqual(args.frames, 600)
        self.assertEqual(args.material_override, ["body=0.2,0.8", "glass=0,0.1,0.9"])
        self.assertEqual(len(configurations(args)), 2)
        with self.assertRaises(SystemExit):
            parse_args(["--self-check", "--frames", "0"])
        data = {"runtime_kind": "native-game", "source_frames": 320, "requested_source_frames": 320,
                "completed_source_frames": 320, "last_source_frame_index": 319,
                "target_reached": True, "finite_stop_failure_reason": None, "input_scenario_finished": True,
                "game": {key: {"observed": 1} for key in SOURCE_FIELDS}}
        data["game"].update(source_callback_frames=320, source_profile=SOURCE_PROFILE.copy())
        data["game"]["source_state"].update(completed_source_frames=320, last_source_frame_index=319)
        self.assertTrue(source_complete(data))
        reference = source_tuple(data)
        self.assertEqual(compare_source(reference, source_tuple(data))["status"], "equal")
        data["game"]["source_raw"] = {"observed": 2}
        self.assertEqual(compare_source(reference, source_tuple(data))["different_fields"], ["source_raw"])
        data["completed_source_frames"] = 319
        self.assertFalse(source_complete(data))
        self.assertEqual(compare_source(None, source_tuple(data))["status"], "unavailable")
        self.assertIsNone(distribution([]))
        self.assertIsNone(reported_distribution({"gpu_distribution_samples": 0}, "gpu_distribution_samples",
                                               "gpu_median_ns", "gpu_p95_ns"))
        self.assertEqual(distribution([3, 1, 2])["median"], 2)
        self.assertEqual(distribution([3, 1, 2])["p95"], 3)
        stats = frame_stats([10.0] * 999 + [100.0])
        self.assertAlmostEqual(stats["low_0_1pct_fps"], 10.0)
        self.assertAlmostEqual(stats["low_1pct_fps"], 1000.0 / 19.0)
        self.assertEqual((stats["median_ms"], stats["p99_ms"], stats["max_ms"]), (10.0, 10.0, 100.0))

    def test_present_trace_windows(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "trace.bin"
            # Presents every 4 ms for 2 s, then every 10 ms; 1 ms present call, 0.5 ms acquire.
            times, now = [], 0
            while now < 4_000_000_000:
                now += 4_000_000 if now < 2_000_000_000 else 10_000_000
                times.append(now)
            path.write_bytes(b"".join(TRACE_RECORD.pack(t - 1_000_000, t, 500_000) for t in times))
            result = present_trace_stats(path, 2.5)
        steady = result["windows"]["steady"]
        self.assertAlmostEqual(steady["avg_fps"], 100.0)
        self.assertAlmostEqual(steady["cpu_side"]["median_ms"], 8.5)
        self.assertGreater(result["windows"]["all"]["avg_fps"], 100.0)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError) as error:
        raise SystemExit(f"benchmark_native: {error}")

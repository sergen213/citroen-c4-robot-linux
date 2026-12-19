#!/usr/bin/env python3
"""Exercise the runtime's JSON asset tools against fixtures and the read-only original install."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

SKIP = 77


def run(runtime, game_dir, *arguments, expect=0):
    environment = {key: value for key, value in os.environ.items()
                   if key not in ("DISPLAY", "WAYLAND_DISPLAY")}  # Asset tools need no display.
    result = subprocess.run([runtime, "--game-dir", str(game_dir), *arguments],
                            capture_output=True, env=environment, timeout=300)
    if result.returncode != expect:
        raise AssertionError(f"{arguments} exited {result.returncode}, expected {expect}:\n"
                             f"{result.stderr.decode(errors='replace')[-2000:]}")
    text = result.stdout.decode("utf-8")  # Output must always be valid UTF-8.
    return json.loads(text)


def wrs3_members(archive):
    """Independent WRS3 header walk (XOR 0xB5 names, big-endian sizes)."""
    members = []
    data = archive.read_bytes()
    position = 4
    while position < len(data):
        header = data[position:position + 40]
        position += 40
        if header[0] == 0:
            break
        name = bytes(byte ^ 0xB5 for byte in header[:32].split(b"\0")[0]).decode("ascii")
        packed, size = struct.unpack(">II", header[32:40])
        members.append((name, size, packed))
        position += packed
    return members


def check_fixture_only(runtime, root):
    """Hashing, legacy names and text encodings; needs no original assets."""
    for size in (0, 1, 3, 55, 56, 63, 64, 65, 1000, 1 << 20):
        payload = (b"abc" * (size // 3 + 1))[:size]
        (root / "hash.txt").write_bytes(payload)
        if size == 0:
            # The shared resource reader may reject empty files; it must never report a wrong hash.
            result = subprocess.run([runtime, "--game-dir", str(root), "--inspect-asset", "hash.txt"],
                                    capture_output=True, timeout=60)
            if result.returncode != 0:
                continue
            report = json.loads(result.stdout.decode("utf-8"))
        else:
            report = run(runtime, root, "--inspect-asset", "hash.txt")
        assert report["sha256"] == hashlib.sha256(payload).hexdigest(), size
        assert report["size"] == size
    (root / "hash.txt").write_bytes(b"abc")
    assert run(runtime, root, "--inspect-asset", "hash.txt")["sha256"] == \
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"

    # Legacy CP1254 file name bytes (0xFD = U+0131, 0xFE = U+015F) and contents.
    legacy = root / os.fsdecode(b"kay\xfdt_\xfe.txt")
    legacy.write_bytes(b"ya\xfeam\r\n")
    (root / "undefined.txt").write_bytes(b"bad \x81 byte")
    listing = run(runtime, root, "--list-assets")
    paths = [item["path"] for item in listing["loose_files"]]
    assert "kayıt_ş.txt" in paths, paths
    report = run(runtime, root, "--inspect-asset", os.fsdecode(b"kay\xfdt_\xfe.txt"))
    assert report["path"] == "kayıt_ş.txt" and report["kind"] == "text"
    assert report["status"] == "loaded" and report["facts"]["encoding"] == "cp1254", report
    report = run(runtime, root, "--inspect-asset", "undefined.txt", expect=1)
    assert report["status"] == "malformed" and "0x81" in report["error"], report
    assert run(runtime, root, "--inspect-asset", "hash.txt")["facts"]["encoding"] == "ascii"
    (root / "picture.png").write_bytes(b"\x89PNG\r\n\x1a\n")
    report = run(runtime, root, "--inspect-asset", "picture.png")
    assert report["status"] == "unsupported" and not report["facts"], report

    # Validation against a tree that is not the original install must fail.
    validation = run(runtime, root, "--validate-assets", expect=1)
    assert validation["manifest"]["found"] and validation["missing"] == 73, validation["manifest"]
    assert not validation["passed"] and validation["malformed"] == 1


def check_original(runtime, assets, scratch):
    loose = sorted(path for path in assets.rglob("*") if path.is_file())
    archives = [path for path in loose if path.read_bytes()[:4] == b"WRS3"]
    expected_members = [(path.relative_to(assets).as_posix(), *member)
                        for path in archives for member in wrs3_members(path)]

    listing = run(runtime, assets, "--list-assets")
    counts = listing["counts"]
    assert counts == {"loose_files": len(loose), "archives": len(archives),
                      "archive_members": len(expected_members)}, counts
    assert [(item["path"], item["size"]) for item in listing["loose_files"]] == \
        [(path.relative_to(assets).as_posix(), path.stat().st_size) for path in loose]
    assert [(m["archive"], m["name"], m["size"], m["packed_size"]) for m in listing["archive_members"]] == \
        expected_members
    total = counts["loose_files"] + counts["archive_members"]

    validation = run(runtime, assets, "--validate-assets")
    manifest = validation["manifest"]
    assert validation["passed"] and validation["missing"] == 0 and validation["malformed"] == 0
    assert manifest["verified_files"] == manifest["expected_files"] == 73, manifest
    assert len(validation["decode"]["items"]) == validation["decode"]["totals"]["assets"] == total
    for item in validation["decode"]["items"]:
        assert item["status"] in ("loaded", "unsupported"), item
        if item["path"].lower().endswith((".png", ".exe", ".dll")):
            assert item["status"] == "unsupported", item  # No decoder may claim these.
    by_kind = validation["decode"]["by_kind"]
    assert by_kind["model"]["loaded"] > 500 and by_kind["image"]["loaded"] > 1200, by_kind

    whole = run(runtime, assets, "--inspect-asset", "C4.wrs")
    assert whole["sha256"] == hashlib.sha256((assets / "C4.wrs").read_bytes()).hexdigest()
    assert whole["kind"] == "archive" and whole["facts"]["members"] == len(wrs3_members(assets / "C4.wrs"))
    # C4.wdl:307 levelname_menu: a 64-unit #default block cube with only level INFO,
    # refused by parse_world and fully validated by the read-only block decoder.
    menu_level = run(runtime, assets, "--inspect-asset", "C4.wrs::bos.wmb")
    facts = menu_level["facts"]
    assert menu_level["status"] == "loaded", menu_level
    assert menu_level["kind"] == "world (block level, not drawn by original)", menu_level
    assert menu_level["decoder"] == "c4::assets::inspect_block_level", menu_level
    assert (facts["planes"], facts["vertices"], facts["faces"], facts["edges"], facts["face_edges"],
            facts["nodes"], facts["leafs"], facts["leaf_faces"], facts["hull_nodes"], facts["texinfo"],
            facts["models"], facts["pvs_bytes"]) == (18, 26, 24, 49, 96, 6, 7, 24, 18, 4, 1, 6), facts
    assert facts["textures"] == ["#default 128x128 type 10"] and facts["entities"] == 0, facts
    assert facts["object_count"] == 1 and facts["info_flags"] == 0x23 and facts["sun_elevation"] == 60, facts
    assert all(facts[f"bounds_min_{a}"] == -32 and facts[f"bounds_max_{a}"] == 32 for a in "xyz"), facts
    menu_items = [item for item in validation["decode"]["items"] if item["path"] == "C4.wrs::bos.wmb"]
    assert len(menu_items) == 1 and menu_items[0]["status"] == "loaded", menu_items
    model = "kaynak_kap.rc4::c4_robot_kaporta.mdl"
    inspected = run(runtime, assets, "--inspect-asset", model)
    assert inspected["status"] == "loaded" and inspected["facts"]["frames"] > 0, inspected
    skeleton = run(runtime, assets, "--dump-skeleton", model)
    assert skeleton["bone_count"] == 0 and not skeleton["skeletal"]
    assert sum(len(group["frames"]) for group in skeleton["groups"]) == inspected["facts"]["frames"]
    animations = run(runtime, assets, "--dump-animations", model)
    clips = [clip["name"] for group in animations["groups"] for clip in group["clips"]]
    assert clips == inspected["facts"]["clip_names"] and clips
    for group in animations["groups"]:
        for frame in group["frames"]:
            assert all(low <= high for low, high in zip(frame["min"], frame["max"])), frame
        for clip in group["clips"]:
            assert clip["first_frame"] + clip["frame_count"] <= group["frame_count"], clip
    audio = run(runtime, assets, "--inspect-asset", "menu_ses/buton_0.wav")["facts"]
    assert audio["sample_rate"] > 0 and audio["channels"] > 0 and audio["frames"] > 0, audio

    scene = run(runtime, assets, "--dump-scene")
    assert scene["world"] == "kaynak_kap.rc4::bogazici.wmb" and scene["entities"], scene.keys()
    for entity in scene["entities"]:
        index = entity["model_index"]
        assert index is None or 0 <= index < len(scene["models"]), entity
    materials = run(runtime, assets, "--dump-materials")
    assert any(material["binding_recovered"] for material in materials["materials"])

    # Damaged copy: one file removed and one archive truncated. The original is never written.
    fixture = scratch / "damaged"
    removed, truncated = "menu_ses/buton_0.wav", "kaynak_stq1.rc4"
    original_size = (assets / truncated).stat().st_size
    for path in loose:
        relative = path.relative_to(assets).as_posix()
        target = fixture / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        if relative == truncated:
            target.write_bytes(path.read_bytes()[:original_size // 2])
        elif relative != removed:
            target.symlink_to(path)
    damaged = run(runtime, fixture, "--validate-assets", expect=1)
    assert not damaged["passed"] and damaged["missing"] == 1 and damaged["malformed"] == 1, damaged["decode"]["totals"]
    assert damaged["manifest"]["missing"] == [removed]
    assert [item["path"] for item in damaged["manifest"]["size_mismatch"]] == [truncated]
    assert [item["path"] for item in damaged["manifest"]["hash_mismatch"]] == [truncated]
    broken = [item for item in damaged["decode"]["items"] if item["status"] == "malformed"]
    assert [item["path"] for item in broken] == [truncated] and "truncated" in broken[0]["error"], broken
    assert (assets / truncated).stat().st_size == original_size
    run(runtime, fixture, "--list-assets", expect=1)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--runtime", required=True)
    parser.add_argument("--assets", default="")
    arguments = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="c4-asset-tools-") as directory:
        scratch = Path(directory)
        (scratch / "fixture").mkdir()
        check_fixture_only(arguments.runtime, scratch / "fixture")
        assets = Path(arguments.assets) if arguments.assets else None
        if not assets or not (assets / "C4.wrs").is_file():
            print(f"original assets not found at {arguments.assets!r}; real-install checks skipped")
            return SKIP
        check_original(arguments.runtime, assets.resolve(), scratch)
    print("asset tools: fixture and original-install checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())

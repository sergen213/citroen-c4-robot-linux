#!/usr/bin/env python3
"""Convert the AI-restored Enhanced authoring packs (RLE TGA) into the bit-exact PNG release packs.

Every restored image is re-encoded losslessly as PNG and its decoded RGBA is compared with the
source TGA; any difference fails. Only files the pack manifest references are copied, and only
`restored` / `restored_sha256` change in each manifest entry. Output is deterministic.
"""
import argparse
from concurrent.futures import ProcessPoolExecutor
import hashlib
import io
import json
import os
from pathlib import Path
import re
import stat
import sys
import tarfile

ASSET_NAME = "enhanced-packs-linux.tar"
KINDS = ("ui", "world")
MAX_FILE = 128 * 1024 * 1024
MAX_PACKAGE = 1024 * 1024 * 1024
MAX_FILES = 10000
SOURCE_NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]{0,200}\.tga")
SHA256 = re.compile(r"[0-9a-f]{64}")


def _digest(data):
    return hashlib.sha256(data).hexdigest()


def _read_regular(path, limit):
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode):
        raise ValueError(f"Enhanced pack entry is not a regular file: {path}")
    if info.st_size > limit:
        raise ValueError(f"Enhanced pack file exceeds size limit: {path}")
    return path.read_bytes()


def _encode(job):
    """Decode one restored TGA, write it as PNG, prove the PNG decodes to the same RGBA."""
    from PIL import Image
    source, destination = job
    with Image.open(io.BytesIO(source.read_bytes())) as image:
        if image.format != "TGA":
            raise ValueError(f"restored file is not a TGA image: {source}")
        size = image.size
        rgba = image.convert("RGBA").tobytes()
    # A fresh image carries no source metadata into the PNG, so output depends on pixels only.
    buffer = io.BytesIO()
    Image.frombytes("RGBA", size, rgba).save(buffer, format="PNG", optimize=True, compress_level=9)
    encoded = buffer.getvalue()
    with Image.open(io.BytesIO(encoded)) as check:
        if check.format != "PNG" or check.size != size or check.convert("RGBA").tobytes() != rgba:
            raise ValueError(f"PNG pixels differ from source TGA: {source}")
    if len(encoded) > MAX_FILE:
        raise ValueError(f"converted PNG exceeds 128 MiB: {destination}")
    destination.write_bytes(encoded)
    destination.chmod(0o644)
    return _digest(encoded), size


def _integer(value, low, high):
    return isinstance(value, int) and not isinstance(value, bool) and low <= value <= high


def _validate_entry(entry, manifest_path):
    """The checks UiPack::UiPack applies when the game loads the pack: a pack it would refuse must not be signed."""
    name = entry.get("name")
    if not isinstance(name, str) or not name:
        raise ValueError(f"entry without a name in {manifest_path}")
    original = entry.get("original_sha256")
    if not isinstance(original, str) or not SHA256.fullmatch(original):
        raise ValueError(f"{name}: original_sha256 must be 64 lowercase hex digits in {manifest_path}")
    size = entry.get("original_size")
    if not isinstance(size, list) or len(size) != 2 or not all(_integer(value, 1, 16384) for value in size):
        raise ValueError(f"{name}: original_size must be [width, height] in 1..16384 in {manifest_path}")
    if not _integer(entry.get("scale"), 1, 8):
        raise ValueError(f"{name}: scale must be an integer in 1..8 in {manifest_path}")
    return name, (size[0] * entry["scale"], size[1] * entry["scale"])


def convert(source, destination, kind, jobs=None):
    """Convert one authoring pack into DESTINATION (created fresh). Returns the entry count."""
    if kind not in KINDS:
        raise ValueError(f"unknown Enhanced pack kind: {kind}")
    source = Path(source)
    manifest_path = source / "manifest.json"
    manifest = json.loads(_read_regular(manifest_path, 16 * 1024 * 1024))
    if not isinstance(manifest, dict) or manifest.get("format") != "c4-ui-pack" or manifest.get("version") != 1:
        raise ValueError(f"{manifest_path} is not a c4-ui-pack version 1 manifest")
    if kind == "world" and manifest.get("kind") != "world":
        raise ValueError(f"world pack manifest lacks kind=world: {manifest_path}")
    if kind == "ui" and "kind" in manifest:
        raise ValueError(f"UI pack manifest must not declare a kind: {manifest_path}")
    entries = manifest.get("entries")
    if not isinstance(entries, list) or not 1 <= len(entries) <= MAX_FILES:
        raise ValueError(f"{manifest_path} has no usable entries")
    referenced = {}
    scaled = {}
    names_seen = set()
    for entry in entries:
        if not isinstance(entry, dict):
            raise ValueError(f"entries must be objects in {manifest_path}")
        entry_name, expected_size = _validate_entry(entry, manifest_path)
        if entry_name in names_seen:
            raise ValueError(f"duplicate entry {entry_name} in {manifest_path}")
        names_seen.add(entry_name)
        name = entry.get("restored")
        expected = entry.get("restored_sha256") if isinstance(entry, dict) else None
        if not isinstance(name, str) or not SOURCE_NAME.fullmatch(name):
            raise ValueError(f"unsafe restored file name in {manifest_path}: {name!r}")
        if not isinstance(expected, str) or not SHA256.fullmatch(expected):
            raise ValueError(f"invalid restored_sha256 for {name} in {manifest_path}")
        if name in referenced:
            raise ValueError(f"restored file listed twice in {manifest_path}: {name}")
        referenced[name] = expected
        scaled[name] = expected_size
    present = {path.name for path in source.iterdir()} - {"manifest.json"}
    if present - set(referenced):
        raise ValueError(f"unreferenced files in {source}: " + ", ".join(sorted(present - set(referenced))))
    if set(referenced) - present:
        raise ValueError(f"restored files missing from {source}: " + ", ".join(sorted(set(referenced) - present)))
    for name, expected in referenced.items():
        if _digest(_read_regular(source / name, MAX_FILE)) != expected:
            raise ValueError(f"restored file does not match its manifest sha256: {source / name}")
    destination = Path(destination)
    destination.mkdir(mode=0o755)
    names = sorted(referenced)
    work = [(source / name, destination / (name[:-4] + ".png")) for name in names]
    # A 4096x3072 image needs about 200 MB per worker while encoding; bound the pool.
    with ProcessPoolExecutor(max_workers=jobs or min(len(work), os.cpu_count() or 1, 8)) as pool:
        encoded = dict(zip(names, pool.map(_encode, work)))
    hashes = {}
    for name, (digest, size) in encoded.items():
        # The game draws a restoration only at exactly scale x its original size.
        if size != scaled[name]:
            raise ValueError(f"{name}: restored image is {size[0]}x{size[1]}, manifest expects "
                             f"{scaled[name][0]}x{scaled[name][1]} (original_size x scale)")
        hashes[name] = digest
    for entry in entries:  # Only these two values change; key order is kept.
        name = entry["restored"]
        entry["restored"] = name[:-4] + ".png"
        entry["restored_sha256"] = hashes[name]
    target = destination / "manifest.json"
    target.write_bytes((json.dumps(manifest, indent=1, ensure_ascii=False) + "\n").encode("utf-8"))
    target.chmod(0o644)
    return len(entries)


def build(ui, world, destination, jobs=None):
    """Create DESTINATION/{ui,world}. Returns {kind: entry count}."""
    destination = Path(destination)
    destination.mkdir(mode=0o755)
    return {kind: convert(source, destination / kind, kind, jobs) for kind, source in (("ui", ui), ("world", world))}


def records(tree):
    """Signed inventory rows for the release manifest's `enhanced.files`, sorted by path."""
    tree = Path(tree)
    rows = []
    for kind in KINDS:
        for path in sorted((tree / kind).iterdir()):
            data = _read_regular(path, MAX_FILE)
            rows.append({"path": f"{kind}/{path.name}", "size": len(data), "sha256": _digest(data)})
    if len(rows) > MAX_FILES:
        raise ValueError("Enhanced packs exceed 10000 files")
    return sorted(rows, key=lambda row: row["path"])


def create_archive(tree, rows, destination, epoch):
    """Write the uncompressed, sorted, owner-neutral USTAR release asset."""
    with Path(destination).open("xb") as output:
        with tarfile.open(fileobj=output, mode="w", format=tarfile.USTAR_FORMAT) as archive:
            for row in rows:
                header = tarfile.TarInfo(row["path"])
                header.size = row["size"]
                header.mode = 0o644
                header.uid = header.gid = 0
                header.uname = header.gname = ""
                header.mtime = epoch
                with (Path(tree) / row["path"]).open("rb") as source:
                    archive.addfile(header, source)
    if Path(destination).stat().st_size > MAX_PACKAGE:
        raise ValueError("Enhanced pack asset exceeds 1 GiB")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ui", type=Path, required=True, help="UI authoring pack directory")
    parser.add_argument("--world", type=Path, required=True, help="world authoring pack directory")
    parser.add_argument("--output", type=Path, required=True, help="fresh nonexistent output directory")
    args = parser.parse_args()
    try:
        counts = build(args.ui, args.world, args.output)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Enhanced pack conversion failed: {error}\n")
    for kind, count in counts.items():
        print(f"{kind}: {count} entries converted, PNG pixels identical to source TGA")


if __name__ == "__main__":
    sys.exit(main())

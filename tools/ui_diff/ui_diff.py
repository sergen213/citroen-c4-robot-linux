#!/usr/bin/env python3
"""Original-vs-native UI screen diff helpers.

crop   : cut the 640x480 game client area out of original Wine reference frames
         using the per-frame geometry-*.txt written by tools/observe_original.py.
sheet  : labelled contact sheet of PNG/PPM files (triage / side-by-side viewing).
diff   : exact-pixel diff of one reference/native pair: totals, a per-region
         (8x6 grid) mean-abs-diff table, an amplified heatmap and a
         reference|native|heatmap side-by-side PNG, plus a JSON record.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw


def geometry(frame: Path):
    text = frame.with_name(frame.name.replace("frame-", "geometry-").replace(".png", ".txt"))
    if not text.is_file():
        return None
    values = dict(line.split("=", 1) for line in text.read_text().split() if "=" in line)
    if not all(k in values for k in ("X", "Y", "WIDTH", "HEIGHT")):
        return None
    return {k: int(values[k]) for k in ("X", "Y", "WIDTH", "HEIGHT")}


def cmd_crop(args):
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    records = []
    for name in args.frames:
        frame = Path(name).resolve()
        geo = geometry(frame)
        if args.xy:
            x, y = args.xy
        elif geo and geo["WIDTH"] == 640 and geo["HEIGHT"] == 480:
            x, y = geo["X"], geo["Y"]
        else:
            print(f"skip {frame}: no 640x480 game geometry", file=sys.stderr)
            continue
        target = out / (frame.parent.name[:24] + "__" + frame.stem + ".png")
        Image.open(frame).convert("RGB").crop((x, y, x + 640, y + 480)).save(target)
        records.append({"source": str(frame), "crop_xy": [x, y], "out": str(target)})
    print(json.dumps(records, indent=1))


def cmd_sheet(args):
    files = [Path(f) for f in args.files]
    tw, th = args.thumb
    cols = args.cols
    rows = (len(files) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * tw, rows * (th + 14)), (40, 40, 40))
    draw = ImageDraw.Draw(sheet)
    for i, f in enumerate(files):
        im = Image.open(f).convert("RGB")
        im.thumbnail((tw, th))
        x, y = (i % cols) * tw, (i // cols) * (th + 14)
        sheet.paste(im, (x, y + 14))
        draw.text((x + 2, y + 1), f.stem[-28:], fill=(255, 255, 0))
    sheet.save(args.out)


def load(path, size=None):
    im = Image.open(path).convert("RGB")
    if size and im.size != size:
        raise SystemExit(f"{path}: size {im.size} != {size}")
    return np.asarray(im, dtype=np.int16)


def original_gamma_lut(path):
    """new_color.wdl device gamma ramp (rca0/rca1.rc4), same decode as rendering/Material.cpp.
    Wine under Xvfb ignores the D3D gamma ramp, so race-time reference frames lack it."""
    data = Path(path).read_bytes()
    lut = np.zeros((3, 256), np.int16)
    for c in range(3):
        for i in range(256):
            lut[c, i] = data[data[256 + c * 256 + i]]
    return lut


def cmd_diff(args):
    ref = load(args.reference)
    if args.lut:
        lut = original_gamma_lut(args.lut)
        ref = np.stack([lut[c][ref[..., c]] for c in range(3)], axis=2)
    nat = load(args.native, (ref.shape[1], ref.shape[0]))
    if args.ignore:
        mask = np.ones(ref.shape[:2], bool)
        for box in args.ignore:
            x0, y0, x1, y1 = map(int, box.split(","))
            mask[y0:y1, x0:x1] = False
    else:
        mask = np.ones(ref.shape[:2], bool)
    delta = np.abs(ref - nat).max(axis=2)
    considered = int(mask.sum())
    exact = int(((delta == 0) & mask).sum())
    over = int(((delta > args.tolerance) & mask).sum())
    h, w = delta.shape
    gx, gy = 8, 6
    grid = []
    for j in range(gy):
        row = []
        for i in range(gx):
            cell = delta[j * h // gy:(j + 1) * h // gy, i * w // gx:(i + 1) * w // gx]
            row.append(round(float(cell.mean()), 1))
        grid.append(row)
    heat = np.clip(delta.astype(np.float32) * args.gain, 0, 255).astype(np.uint8)
    heat_rgb = np.stack([heat, np.zeros_like(heat), 255 - heat], axis=2)
    heat_rgb[~mask] = (60, 60, 60)
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    side = Image.new("RGB", (w * 3, h + 16), (0, 0, 0))
    side.paste(Image.fromarray(ref.astype(np.uint8)), (0, 16))
    side.paste(Image.fromarray(nat.astype(np.uint8)), (w, 16))
    side.paste(Image.fromarray(heat_rgb), (2 * w, 16))
    draw = ImageDraw.Draw(side)
    label = args.label or out.stem
    draw.text((2, 2), f"ORIGINAL {Path(args.reference).name}", fill=(255, 255, 0))
    draw.text((w + 2, 2), f"NATIVE {Path(args.native).name}", fill=(255, 255, 0))
    draw.text((2 * w + 2, 2), f"|diff|x{args.gain} {label}", fill=(255, 255, 0))
    side.save(out)
    record = {
        "label": label, "reference": str(args.reference), "native": str(args.native),
        "size": [w, h], "considered_pixels": considered,
        "exact_pixel_percent": round(100 * exact / considered, 3),
        "differing_percent_over_tolerance": round(100 * over / considered, 3),
        "tolerance": args.tolerance, "mean_abs_max_channel": round(float(delta[mask].mean()), 3),
        "ignored_boxes": args.ignore or [], "reference_gamma_lut": args.lut,
        "region_mean_abs_8x6": grid, "side_by_side": str(out),
    }
    out.with_suffix(".json").write_text(json.dumps(record, indent=1) + "\n")
    print(json.dumps({k: record[k] for k in ("label", "exact_pixel_percent",
                                              "differing_percent_over_tolerance",
                                              "mean_abs_max_channel")}))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("crop")
    c.add_argument("--out", required=True)
    c.add_argument("--xy", type=int, nargs=2, help="override client origin")
    c.add_argument("frames", nargs="+")
    c.set_defaults(func=cmd_crop)
    s = sub.add_parser("sheet")
    s.add_argument("--out", required=True)
    s.add_argument("--cols", type=int, default=5)
    s.add_argument("--thumb", type=int, nargs=2, default=(320, 240))
    s.add_argument("files", nargs="+")
    s.set_defaults(func=cmd_sheet)
    d = sub.add_parser("diff")
    d.add_argument("reference")
    d.add_argument("native")
    d.add_argument("--out", required=True)
    d.add_argument("--label")
    d.add_argument("--tolerance", type=int, default=24)
    d.add_argument("--gain", type=float, default=4)
    d.add_argument("--ignore", action="append", help="x0,y0,x1,y1 excluded box (cursor, video)")
    d.add_argument("--lut", help="apply the original gamma ramp (rca0.rc4) to the reference first")
    d.set_defaults(func=cmd_diff)
    args = p.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()

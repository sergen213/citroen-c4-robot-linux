#!/usr/bin/env python3
"""Build an optional Enhanced UI pack from GPT Image 2 restorations.

No game art lives in the repository. Every step reads the user's own original
images (dumped by the c4_ui_pack_dump target) and writes only into an ignored
scratch directory.

  dump:     c4_ui_pack_dump ORIGINAL_ROOT SRC      (SRC/inventory.json, SRC/original/*.tga)
  prepare:  ui_pack.py prepare  --src SRC --work WORK [names...]
            -> WORK/refs/<name>[@tile].png on a #505050 matte, one per GPT call
  generate: tools/ui_pack/generate.sh WORK [JOBS] -- one GPT Image 2 call per
            reference, saved as WORK/gpt/<ref stem>.png
  register: ui_pack.py register --src SRC --work WORK [names...]
            -> WORK/restored/<name>.png (exact 4x, alpha = 4x Lanczos of the
               original alpha, RGB = 4x Lanczos + bounded high-frequency model
               detail; letters/digits in protect boxes never take model detail)
            -> WORK/compare/<name>.png (original 4x | restored, for inspection)
  pack:     ui_pack.py pack --src SRC --work WORK --out PACK
            -> PACK/<name>.tga (32-bit RLE) + PACK/manifest.json

Element settings (prompt text, protect boxes, tiles, method) are in
tools/ui_pack/elements.json; coordinates are original-pixel boxes [x, y, w, h].
Run with: uv run --no-project --with opencv-python-headless --with pillow \
          --with numpy python tools/ui_pack/ui_pack.py ...
"""

import argparse
import hashlib
import json
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

SCALE = 4
MATTE = 80  # #505050
LANCZOS = Image.Resampling.LANCZOS
HERE = Path(__file__).resolve().parent

PROMPT = (
    "Archival restoration of this single original 2008 video game UI sprite, centered on a flat "
    "#505050 gray matte. Treat the supplied image as a fixed template: keep exactly the same "
    "framing, gray margins, silhouette, geometry, proportions, perspective, palette, lighting, "
    "low-contrast areas and composition. Only remove blur, pixelation, banding and JPEG artifacts, "
    "and recover crisp, clean, high-resolution contours and fine print detail in the original style. "
    "Keep every letter, digit and logo exactly as it is; do not add, remove or rewrite any text. "
    "No new objects, no redesign, no shadows, no perspective change; flat areas stay flat. "
    "{detail}"
)


def load_config():
    return json.loads((HERE / "elements.json").read_text())


def inventory(src):
    return {e["name"]: e for e in json.loads((src / "inventory.json").read_text())["images"]}


def original(src, name):
    """Original RGBA as the original GPU upload shows it (keying applied)."""
    return np.asarray(Image.open(src / "original" / f"{name}.gpu.tga").convert("RGBA"))


def bleed(rgba):
    """RGB with transparent texels filled from nearby opaque color (no dark fringes)."""
    rgb = rgba[..., :3].astype(np.float32)
    a = rgba[..., 3:4].astype(np.float32) / 255.0
    if a.min() >= 1.0:
        return rgb
    out = rgb.copy()
    acc, weight = rgb * a, a.copy()
    for sigma in (1, 2, 4, 8, 16, 32, 64):
        num = cv2.GaussianBlur(acc, (0, 0), sigma)
        den = cv2.GaussianBlur(weight, (0, 0), sigma)
        if den.ndim == 2:
            den = den[..., None]
        fill = num / np.maximum(den, 1e-6)
        hole = (weight[..., 0] < 1e-3) & (den[..., 0] > 1e-4)
        out[hole] = fill[hole]
        weight[hole] = 1.0
        acc = out * weight
        if weight.min() > 0:
            break
    return out


def resize(arr, size):
    """Lanczos resize of a float HxWxC (or HxW) array to (w, h)."""
    chans = arr if arr.ndim == 3 else arr[..., None]
    out = [np.asarray(Image.fromarray(chans[..., c].astype(np.float32), "F").resize(size, LANCZOS))
           for c in range(chans.shape[2])]
    out = np.stack(out, -1)
    return out if arr.ndim == 3 else out[..., 0]


def composite(rgb, a):
    return rgb * a[..., None] + MATTE * (1 - a[..., None])


def aspect_for(w, h):
    r = w / h
    if r > 1.25:
        return "3:2", (1536, 1024)
    if r < 0.8:
        return "2:3", (1024, 1536)
    return "1:1", (1024, 1024)


def tiles(name, size, cfg):
    """Tile boxes in original pixels: [(suffix, x, y, w, h)] with 8% overlap."""
    cols, rows = cfg.get("tiles", [1, 1])
    w, h = size
    if cols == rows == 1:
        return [("", 0, 0, w, h)]
    out = []
    ow, oh = int(w / cols * 0.08), int(h / rows * 0.08)
    for r in range(rows):
        for c in range(cols):
            x0 = max(0, c * w // cols - ow); x1 = min(w, (c + 1) * w // cols + ow)
            y0 = max(0, r * h // rows - oh); y1 = min(h, (r + 1) * h // rows + oh)
            out.append((f"@c{c}r{r}", x0, y0, x1 - x0, y1 - y0))
    return out


def prepare(args):
    config, inv = load_config(), inventory(args.src)
    refs = args.work / "refs"
    refs.mkdir(parents=True, exist_ok=True)
    jobs = []
    for name in args.names or [n for n, c in config["elements"].items() if c.get("method") == "gpt"]:
        cfg = config["elements"][name]
        if "gpt_from" in cfg:
            continue
        rgba = original(args.src, name)
        rgb, a = bleed(rgba), rgba[..., 3].astype(np.float32) / 255.0
        comp = composite(rgb, a)
        for suffix, x, y, w, h in tiles(name, (rgba.shape[1], rgba.shape[0]), cfg):
            ratio, canvas = aspect_for(w, h)
            fit = min(canvas[0] * 0.9 / w, canvas[1] * 0.9 / h)
            tw, th = round(w * fit), round(h * fit)
            crop = Image.fromarray(np.uint8(comp[y:y + h, x:x + w].clip(0, 255) + 0.5)).resize((tw, th), LANCZOS)
            ref = Image.new("RGB", canvas, (MATTE,) * 3)
            box = ((canvas[0] - tw) // 2, (canvas[1] - th) // 2, tw, th)
            ref.paste(crop, box[:2])
            stem = name + suffix
            ref.save(refs / f"{stem}.png")
            meta = {"name": name, "tile": [x, y, w, h], "box": box, "canvas": canvas, "aspect": ratio,
                    "prompt": PROMPT.format(detail=cfg.get("prompt", ""))}
            (refs / f"{stem}.json").write_text(json.dumps(meta, indent=1))
            jobs.append(stem)
    print("\n".join(jobs))


def align(model, template):
    """Affine ECC alignment of model (float RGB) onto template (float RGB)."""
    g = lambda x: cv2.cvtColor(np.float32(x), cv2.COLOR_RGB2GRAY) / 255.0
    small = 1.0 if max(template.shape[:2]) <= 1600 else 1600 / max(template.shape[:2])
    tg, mg = g(template), g(model)
    if small < 1:
        tg = cv2.resize(tg, None, fx=small, fy=small, interpolation=cv2.INTER_AREA)
        mg = cv2.resize(mg, None, fx=small, fy=small, interpolation=cv2.INTER_AREA)
    warp = np.eye(2, 3, dtype=np.float32)
    try:
        _, warp = cv2.findTransformECC(tg, mg, warp, cv2.MOTION_AFFINE,
                                       (cv2.TERM_CRITERIA_EPS | cv2.TERM_CRITERIA_COUNT, 200, 1e-6), None, 5)
    except cv2.error:
        return model, None
    warp[:, 2] /= small
    shift = float(np.abs(warp[:, 2]).max())
    if shift > 0.02 * max(template.shape[:2]) or abs(warp[0, 0] - 1) > 0.03 or abs(warp[1, 1] - 1) > 0.03:
        return model, None  # implausible: keep unaligned, transfer will be attenuated by drift
    out = cv2.warpAffine(np.float32(model), warp, (template.shape[1], template.shape[0]),
                         flags=cv2.INTER_LANCZOS4 | cv2.WARP_INVERSE_MAP, borderMode=cv2.BORDER_REPLICATE)
    return out, warp.tolist()


def label_mask(src, name, siblings, threshold=24):
    """Baked labels: pixels differing from the shared plate, i.e. the per-pixel
    median of same-state sibling buttons that carry different labels. Grown by
    2 px for antialiased edges. Original resolution, bool."""
    stack = np.stack([original(src, n).astype(np.int16) for n in [name, *siblings]])
    a = stack[..., 3:4] / 255.0
    pre = stack[..., :3] * a
    plate = np.median(pre, axis=0)
    diff = np.abs(pre[0] - plate).max(-1) > threshold
    return cv2.dilate(diff.astype(np.uint8), np.ones((5, 5), np.uint8)) > 0


def protect_mask(cfg, rgba, src=None, name=None):
    h, w = rgba.shape[:2]
    m = np.zeros((h, w), np.float32)
    if cfg.get("protect_all"):
        m[:] = 1
    for x, y, bw, bh in cfg.get("protect", []):
        m[y:y + bh, x:x + bw] = 1
    if "label_siblings" in cfg:
        m[label_mask(src, name, cfg["label_siblings"])] = 1
    m = cv2.resize(m, (w * SCALE, h * SCALE), interpolation=cv2.INTER_NEAREST)
    return cv2.GaussianBlur(m, (0, 0), SCALE) if m.any() and not m.all() else m


def register(args):
    config = load_config()
    out_dir, cmp_dir = args.work / "restored", args.work / "compare"
    out_dir.mkdir(parents=True, exist_ok=True); cmp_dir.mkdir(parents=True, exist_ok=True)
    report = {}
    names = args.names or list(config["elements"])
    for name in names:
        cfg = config["elements"][name]
        if cfg.get("method") == "keep":
            continue
        rgba = original(args.src, name)
        h, w = rgba.shape[:2]
        size4 = (w * SCALE, h * SCALE)
        rgb4 = resize(bleed(rgba), size4)
        a4 = resize(rgba[..., 3].astype(np.float32), size4).clip(0, 255)
        an = a4 / 255.0
        # Conventional base: Lanczos 4x plus a bounded unsharp (no overshoot beyond local range).
        k = np.ones((5, 5), np.uint8)
        sharp = rgb4 + 0.6 * (rgb4 - cv2.GaussianBlur(rgb4, (0, 0), 1.6))
        base = np.clip(sharp, cv2.erode(rgb4, k), cv2.dilate(rgb4, k))
        detail = np.zeros_like(base)
        weight = np.zeros(base.shape[:2], np.float32)
        info = {"method": cfg.get("method", "conventional"), "tiles": []}
        if cfg.get("method") == "gpt":
            comp4 = composite(rgb4, an)
            for suffix, x, y, tw, th in tiles(name, (w, h), cfg):
                # gpt_from: register against a higher authored tier's GPT result.
                stem = cfg.get("gpt_from", name) + suffix
                meta = json.loads((args.work / "refs" / f"{stem}.json").read_text())
                gpt = Image.open(args.work / "gpt" / f"{stem}.png").convert("RGB")
                gpt = gpt.resize(tuple(meta["canvas"]), LANCZOS)
                bx, by, bw, bh = meta["box"]
                region = (slice(y * SCALE, (y + th) * SCALE), slice(x * SCALE, (x + tw) * SCALE))
                model = np.asarray(gpt.crop((bx, by, bx + bw, by + bh)).resize((tw * SCALE, th * SCALE), LANCZOS),
                                   np.float32)
                model, warp = align(model, comp4[region])
                d = model - comp4[region]
                lf = cv2.GaussianBlur(d, (0, 0), 1.5 * SCALE)
                # Model saw the matte composite: a composite change of hf is a
                # straight-RGB change of hf / alpha (bounded for faint texels).
                hf = np.clip((d - lf) / np.maximum(an[region], 0.3)[..., None], -64, 64)
                drift = np.abs(lf).max(-1)
                wt = np.clip(1 - (drift - 12) / 36, 0, 1)
                # Feather tile borders so overlapping tiles blend.
                fy = np.minimum(np.arange(th * SCALE), np.arange(th * SCALE)[::-1]) + 1
                fx = np.minimum(np.arange(tw * SCALE), np.arange(tw * SCALE)[::-1]) + 1
                feather = np.clip(np.minimum.outer(fy, fx) / (6 * SCALE), 0, 1) if suffix else 1
                detail[region] += hf * (wt * feather)[..., None]
                weight[region] += feather if suffix else 1
                info["tiles"].append({"ref": stem, "warp": warp, "mean_drift": float(drift.mean())})
            detail /= np.maximum(weight, 1e-6)[..., None]
            protect = protect_mask(cfg, rgba, args.src, name)
            if "gpt_from" in cfg:
                # The source's own letters must not print into this element.
                source = cfg["gpt_from"]
                other = protect_mask(config["elements"][source], original(args.src, source), args.src, source)
                protect = np.maximum(protect, cv2.resize(other, size4, interpolation=cv2.INTER_AREA))
            gate = np.clip((a4 - 16) / 48, 0, 1) * (1 - protect)
            info["protected_fraction"] = float(protect.mean())
            Image.fromarray(np.uint8(protect * 255)).save(cmp_dir / f"{name}.protect.png")
            base = base + detail * gate[..., None]
        out_rgb = base.clip(0, 255)
        out = np.dstack([out_rgb, a4]).round().astype(np.uint8)
        Image.fromarray(out, "RGBA").save(out_dir / f"{name}.png")
        # Fidelity: alpha-weighted 4x reduction vs the original.
        red = cv2.resize(out_rgb * an[..., None], (w, h), interpolation=cv2.INTER_AREA)
        ra = cv2.resize(an, (w, h), interpolation=cv2.INTER_AREA)
        red = red / np.maximum(ra, 1e-6)[..., None]
        mask = rgba[..., 3] > 127
        info["mean_abs_rgb_vs_original"] = float(np.abs(red - rgba[..., :3])[mask].mean()) if mask.any() else 0.0
        report[name] = info
        # Side-by-side: original (Lanczos 4x, no restoration) | restored, over gray.
        left = np.dstack([rgb4, a4])
        pair = np.concatenate([left, np.zeros((size4[1], 16, 4)), out.astype(np.float32)], 1)
        pa = pair[..., 3:4] / 255.0
        view = pair[..., :3] * pa + 40 * (1 - pa)
        Image.fromarray(np.uint8(view.clip(0, 255))).save(cmp_dir / f"{name}.png")
        print(name, json.dumps(info))
    path = args.work / "register-report.json"
    old = json.loads(path.read_text()) if path.exists() else {}
    old.update(report)
    path.write_text(json.dumps(old, indent=1))


def write_tga_rle(path, rgba):
    h, w = rgba.shape[:2]
    header = bytearray(18)
    header[2] = 10
    header[12:14] = w.to_bytes(2, "little"); header[14:16] = h.to_bytes(2, "little")
    header[16] = 32; header[17] = 0x28
    bgra = rgba[..., [2, 1, 0, 3]]
    out = bytearray(header)
    for row in bgra:
        px = [bytes(p) for p in row]
        i = 0
        while i < w:
            j = i + 1
            while j < w and j - i < 128 and px[j] == px[i]:
                j += 1
            if j - i > 1:
                out.append(0x80 | (j - i - 1)); out += px[i]; i = j; continue
            j = i + 1
            while j < w and j - i < 128 and (j + 1 >= w or px[j] != px[j + 1]):
                j += 1
            out.append(j - i - 1); out += b"".join(px[i:j]); i = j
    path.write_bytes(bytes(out))


def pack(args):
    config, inv = load_config(), inventory(args.src)
    args.out.mkdir(parents=True, exist_ok=True)
    report = json.loads((args.work / "register-report.json").read_text())
    entries = []
    for name, cfg in config["elements"].items():
        restored = args.work / "restored" / f"{name}.png"
        if cfg.get("method") == "keep" or not restored.exists():
            continue
        e = inv[name]
        rgba = np.asarray(Image.open(restored).convert("RGBA"))
        assert rgba.shape[1] == e["size"][0] * SCALE and rgba.shape[0] == e["size"][1] * SCALE, name
        target = args.out / f"{name}.tga"
        write_tga_rle(target, rgba)
        archive, _, member = e["resource"].partition("::")
        entries.append({
            "name": name, "archive": archive, "member": member or archive,
            "original_sha256": e["sha256"], "original_bytes": e["bytes"], "original_size": e["size"],
            "scale": SCALE, "restored": target.name,
            "restored_sha256": hashlib.sha256(target.read_bytes()).hexdigest(),
            "restored_size": [rgba.shape[1], rgba.shape[0]],
            "method": report.get(name, {}).get("method", cfg.get("method")),
        })
    manifest = {"format": "c4-ui-pack", "version": 1, "entries": entries}
    (args.out / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
    print(f"{len(entries)} entries -> {args.out / 'manifest.json'}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    for cmd in ("prepare", "register", "pack"):
        s = sub.add_parser(cmd)
        s.add_argument("--src", type=Path, required=True)
        s.add_argument("--work", type=Path, required=True)
        if cmd == "pack":
            s.add_argument("--out", type=Path, required=True)
        else:
            s.add_argument("names", nargs="*")
    args = p.parse_args()
    {"prepare": prepare, "register": register, "pack": pack}[args.command](args)


if __name__ == "__main__":
    main()

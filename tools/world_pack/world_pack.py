#!/usr/bin/env python3
"""Build an optional Enhanced world texture pack from GPT Image 2 restorations.

No game art lives in the repository. Every step reads the user's own original
textures, dumped by the game itself, and writes only into an ignored scratch
directory (work/...). Generated packs are never committed or shipped.

  dump:      C4_WORLD_TEXTURE_DUMP=DUMP citroen-c4-robot --headless --game-dir ROOT \\
                 --quality enhanced --input-script tests/data/race_two_lap.input --source-frames N
             -> DUMP/inventory.jsonl + DUMP/textures/<sha256>.tga (decoded original uploads;
                sha256 hashes the upload texels, which the runtime verifies again)
  inventory: world_pack.py inventory --dump DUMP     (unique textures, class, size; textures.json status)
  prepare:   world_pack.py prepare --dump DUMP --work WORK [names...]
             -> WORK/refs/<stem>.png (+ .json) on a #505050 matte, one per GPT call
  generate:  tools/ui_pack/generate.sh WORK [JOBS]   (one GPT Image 2 call per reference)
             or tools/world_pack/generate_agy.sh WORK [JOBS] (Nano Banana 3 via agy)
  register:  world_pack.py register --dump DUMP --work WORK [names...]
             -> WORK/restored/<stem>.png at exactly scale x the original upload:
                alpha = Lanczos of the original alpha (colour key/cut-outs kept),
                RGB = Lanczos + bounded unsharp + bounded high-frequency model detail;
                tiling textures are resampled with wrap-around borders and model
                detail fades out at the edges, so seams stay seamless; text in
                protect boxes never takes model detail
             -> WORK/compare/<stem>.png (original Lanczos | restored)
  pack:      world_pack.py pack --dump DUMP --work WORK --out PACK
             -> PACK/<stem>.tga (32-bit RLE) + PACK/manifest.json ("c4-ui-pack" v1, kind world)
  use:       --world-texture-pack PACK (or runtime.conf world_texture_pack "PACK",
             or C4_WORLD_TEXTURE_PACK); Auto is on for Enhanced/Ultra, off for Original.

Per-texture settings (class, prompt, tile, protect boxes, method) are in
tools/world_pack/textures.json; boxes are original-pixel [x, y, w, h].
Run with: uv run --no-project --with opencv-python-headless --with pillow \\
          --with numpy python tools/world_pack/world_pack.py ...
"""

import argparse
import hashlib
import json
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "ui_pack"))
from ui_pack import LANCZOS, MATTE, align, aspect_for, bleed, composite, write_tga_rle  # noqa: E402

MAX_RESTORED = 2048  # Longest restored side; a 4x 1024 texture would cost 89 MB of VRAM.

PROMPT = (
    "Archival restoration of this single original 2008 video game {kind} texture, centered on a flat "
    "#505050 gray matte. Treat the supplied image as a fixed template: keep exactly the same framing, "
    "gray margins, geometry, proportions, perspective, palette, colours, lighting, low-contrast areas and "
    "composition. Only remove blur, pixelation, colour banding, dithering and compression artifacts, and "
    "recover crisp, clean, high-resolution detail and material texture in the original style. Keep every "
    "letter, digit, logo and marking exactly as it is; do not add, remove or rewrite any text. No new "
    "objects, no redesign, no shadows or highlights that are not there, no perspective change; flat areas "
    "stay flat. {detail}"
)
KINDS = {
    "photo": "photographic surface",
    "painted": "hand-painted",
    "sign": "printed sign",
    "vehicle": "car body paint and decal",
    "robot": "robot armour",
}


def load_config():
    return json.loads((HERE / "textures.json").read_text())


def inventory(dump):
    """Unique textures by name (last record wins) from the game's dump."""
    out = {}
    for line in (dump / "inventory.jsonl").read_text().splitlines():
        if line.strip():
            record = json.loads(line)
            out[record["name"]] = record
    return out


def original(dump, record):
    return np.asarray(Image.open(dump / "textures" / f"{record['sha256']}.tga").convert("RGBA"))


def stem_of(name):
    """Filesystem-safe stem that stays unique per texture name."""
    safe = "".join(c if c.isalnum() or c in "-_." else "_" for c in name.split("::")[-1])[:48]
    return f"{safe}-{hashlib.sha1(name.encode()).hexdigest()[:8]}"


def scale_for(record):
    w, h = record["size"]
    for scale in (4, 2):
        if max(w, h) * scale <= MAX_RESTORED:
            return scale
    return 1


def region(record):
    """Sampled rectangle: the runtime source rectangle inside a padded upload."""
    w, h = record["size"]
    sw, sh = record.get("runtime_source", [w, h])
    return min(w, sw), min(h, sh)


def classify(record, cfg):
    if cfg:
        return cfg.get("class", "?")
    w, h = record["size"]
    if not record.get("substitutable", True):
        return "never:cube"
    if max(w, h) < 32:
        return "never:tiny"
    return "unreviewed"


def cmd_inventory(args):
    inv, cfg = inventory(args.dump), load_config()["textures"]
    by_sha = {}
    for name, r in inv.items():
        by_sha.setdefault(r["sha256"], []).append(name)
    rows = sorted(inv.values(), key=lambda r: -r["size"][0] * r["size"][1])
    for r in rows:
        c = cfg.get(r["name"])
        print(f"{r['size'][0]:5}x{r['size'][1]:<5} {r['format']:8} a={int(r['alpha'])} key={int(r['color_key'])} "
              f"{classify(r, c):14} {(c or {}).get('method', '-'):12} {r['sha256'][:10]} "
              f"dup={len(by_sha[r['sha256']])} {r['name']}")
    print(f"{len(inv)} names, {len(by_sha)} unique textures, {sum(1 for n in inv if n in cfg)} configured")


def selected(args, cfg, methods):
    names = args.names or [n for n, c in cfg.items() if c.get("method") in methods]
    missing = [n for n in names if n not in cfg]
    if missing:
        raise SystemExit(f"not in textures.json: {missing}")
    return names


def cmd_prepare(args):
    inv, cfg = inventory(args.dump), load_config()["textures"]
    refs = args.work / "refs"
    refs.mkdir(parents=True, exist_ok=True)
    for name in selected(args, cfg, {"gpt"}):
        c, record = cfg[name], inv[name]
        rgba = original(args.dump, record)
        w, h = region(record)
        rgba = rgba[:h, :w]
        comp = composite(bleed(rgba), rgba[..., 3].astype(np.float32) / 255.0)
        ratio, canvas = aspect_for(w, h)
        fit = min(canvas[0] * 0.9 / w, canvas[1] * 0.9 / h)
        tw, th = round(w * fit), round(h * fit)
        crop = Image.fromarray(np.uint8(comp.clip(0, 255) + 0.5)).resize((tw, th), LANCZOS)
        ref = Image.new("RGB", canvas, (MATTE,) * 3)
        box = ((canvas[0] - tw) // 2, (canvas[1] - th) // 2, tw, th)
        ref.paste(crop, box[:2])
        stem = stem_of(name)
        ref.save(refs / f"{stem}.png")
        prompt = PROMPT.format(kind=KINDS.get(c.get("class"), "world"), detail=c.get("prompt", ""))
        if c.get("tile"):
            prompt += " It is a seamlessly repeating tile: keep the edges continuous."
        meta = {"name": name, "box": box, "canvas": canvas, "aspect": ratio, "prompt": prompt}
        (refs / f"{stem}.json").write_text(json.dumps(meta, indent=1))
        print(stem)


def lanczos(arr, size, wrap):
    """Lanczos resize of float HxWxC to (w, h); wrap-around borders for tiling textures."""
    h, w = arr.shape[:2]
    if not wrap:
        out = [np.asarray(Image.fromarray(arr[..., c].astype(np.float32), "F").resize(size, LANCZOS))
               for c in range(arr.shape[2])]
        return np.stack(out, -1)
    p = 4  # Original texels of wrap padding: the Lanczos-3 support at any scale.
    padded = np.concatenate([arr[:, -p:], arr, arr[:, :p]], 1)
    padded = np.concatenate([padded[-p:], padded, padded[:p]], 0)
    sx, sy = size[0] / w, size[1] / h
    big = (round((w + 2 * p) * sx), round((h + 2 * p) * sy))
    out = lanczos(padded, big, False)
    ox, oy = round(p * sx), round(p * sy)
    return out[oy:oy + size[1], ox:ox + size[0]]


def wrapped(op, arr, pad, wrap):
    """Apply op with wrap-around borders (OpenCV filters lack BORDER_WRAP)."""
    if not wrap:
        return op(arr)
    widths = ((pad, pad), (pad, pad)) + ((0, 0),) * (arr.ndim - 2)
    return op(np.pad(arr, widths, mode="wrap"))[pad:-pad, pad:-pad]


def blur(arr, sigma, wrap):
    return wrapped(lambda a: cv2.GaussianBlur(a, (0, 0), sigma), arr, int(np.ceil(3 * sigma)) + 1, wrap)


def protect_mask(cfg, size, scale):
    w, h = size
    m = np.zeros((h, w), np.float32)
    if cfg.get("protect_all"):
        m[:] = 1
    for x, y, bw, bh in cfg.get("protect", []):
        m[y:y + bh, x:x + bw] = 1
    m = cv2.resize(m, (w * scale, h * scale), interpolation=cv2.INTER_NEAREST)
    return cv2.GaussianBlur(m, (0, 0), scale) if m.any() and not m.all() else m


def cmd_register(args):
    inv, cfg = inventory(args.dump), load_config()["textures"]
    out_dir, cmp_dir = args.work / "restored", args.work / "compare"
    out_dir.mkdir(parents=True, exist_ok=True)
    cmp_dir.mkdir(parents=True, exist_ok=True)
    report_path = args.work / "register-report.json"
    report = json.loads(report_path.read_text()) if report_path.exists() else {}
    for name in selected(args, cfg, {"gpt", "conventional"}):
        c, record = cfg[name], inv[name]
        stem, scale, wrap = stem_of(name), scale_for(record), bool(c.get("tile"))
        rgba = original(args.dump, record)
        h, w = rgba.shape[:2]
        size = (w * scale, h * scale)
        rgb = lanczos(bleed(rgba), size, wrap)
        a = lanczos(rgba[..., 3:4].astype(np.float32), size, wrap)[..., 0].clip(0, 255)
        if rgba[..., 3].min() == 255:
            a[:] = 255
        an = a / 255.0
        # Conventional base: Lanczos plus a bounded unsharp (no overshoot beyond the local range).
        k = np.ones((5, 5), np.uint8)
        sharp = rgb + 0.6 * (rgb - blur(rgb, 0.4 * scale, wrap))
        base = np.clip(sharp, wrapped(lambda x: cv2.erode(x, k), rgb, 2, wrap),
                       wrapped(lambda x: cv2.dilate(x, k), rgb, 2, wrap))
        info = {"method": c["method"], "scale": scale, "tile": wrap}
        if c["method"] == "gpt":
            meta = json.loads((args.work / "refs" / f"{stem}.json").read_text())
            gpt = Image.open(args.work / "gpt" / f"{stem}.png").convert("RGB").resize(tuple(meta["canvas"]), LANCZOS)
            bx, by, bw, bh = meta["box"]
            sw, sh = region(record)
            model = np.asarray(gpt.crop((bx, by, bx + bw, by + bh)).resize((sw * scale, sh * scale), LANCZOS),
                               np.float32)
            reg = (slice(0, sh * scale), slice(0, sw * scale))
            comp = composite(rgb, an)
            model, warp = align(model, comp[reg])
            d = model - comp[reg]
            lf = blur(d, 1.5 * scale, wrap)
            hf = np.clip((d - lf) / np.maximum(an[reg], 0.3)[..., None], -48, 48)
            drift = np.abs(lf).max(-1)
            wt = np.clip(1 - (drift - 12) / 36, 0, 1)
            if wrap:  # Detail fades out over 2 original texels at every edge: seams stay exact.
                fy = np.minimum(np.arange(sh * scale), np.arange(sh * scale)[::-1]) + 0.5
                fx = np.minimum(np.arange(sw * scale), np.arange(sw * scale)[::-1]) + 0.5
                wt = wt * np.clip(np.minimum.outer(fy, fx) / (2 * scale), 0, 1)
            protect = protect_mask(c, (w, h), scale)[reg]
            gate = np.clip((a[reg] - 16) / 48, 0, 1) * (1 - protect) * wt
            base[reg] = base[reg] + hf * gate[..., None]
            info.update(warp=warp, mean_drift=float(drift.mean()), protected=float(protect.mean()))
        out = np.dstack([base.clip(0, 255), a]).round().astype(np.uint8)
        Image.fromarray(out, "RGBA").save(out_dir / f"{stem}.png")
        # Fidelity: alpha-weighted reduction back to the original size.
        red = cv2.resize(out[..., :3].astype(np.float32) * an[..., None], (w, h), interpolation=cv2.INTER_AREA)
        ra = cv2.resize(an, (w, h), interpolation=cv2.INTER_AREA)
        red = red / np.maximum(ra, 1e-6)[..., None]
        mask = rgba[..., 3] > 127
        info["mean_abs_rgb_vs_original"] = float(np.abs(red - rgba[..., :3])[mask].mean()) if mask.any() else 0.0
        if wrap:
            seam = max(float(np.abs(out[:, 0, :3].astype(int) - out[:, -1, :3]).mean()),
                       float(np.abs(out[0, :, :3].astype(int) - out[-1, :, :3]).mean()))
            ref = max(float(np.abs(rgba[:, 0, :3].astype(int) - rgba[:, -1, :3]).mean()),
                      float(np.abs(rgba[0, :, :3].astype(int) - rgba[-1, :, :3]).mean()))
            info["seam_step"], info["seam_step_original"] = seam, ref
        report[name] = info
        left = np.dstack([rgb, a])
        pair = np.concatenate([left, np.zeros((size[1], 16, 4)), out.astype(np.float32)], 1)
        pa = pair[..., 3:4] / 255.0
        Image.fromarray(np.uint8((pair[..., :3] * pa + 40 * (1 - pa)).clip(0, 255))).save(cmp_dir / f"{stem}.png")
        print(name, json.dumps(info))
    report_path.write_text(json.dumps(report, indent=1))


def cmd_pack(args):
    inv, cfg = inventory(args.dump), load_config()["textures"]
    args.out.mkdir(parents=True, exist_ok=True)
    entries = []
    for name, c in cfg.items():
        restored = args.work / "restored" / f"{stem_of(name)}.png"
        if c.get("method") not in ("gpt", "conventional") or not restored.exists() or name not in inv:
            continue
        record = inv[name]
        rgba = np.asarray(Image.open(restored).convert("RGBA"))
        scale = scale_for(record)
        assert rgba.shape[1] == record["size"][0] * scale and rgba.shape[0] == record["size"][1] * scale, name
        target = args.out / f"{stem_of(name)}.tga"
        write_tga_rle(target, rgba)
        # Which image model produced the detail: generate_agy.sh leaves a .method file.
        generator = args.work / "logs" / f"{stem_of(name)}.method"
        method = generator.read_text().strip() if generator.exists() else (
            "openai-codex/gpt-image-2" if c["method"] == "gpt" else c["method"])
        entries.append({
            "name": name, "original_sha256": record["sha256"], "original_size": record["size"],
            "scale": scale, "restored": target.name,
            "restored_sha256": hashlib.sha256(target.read_bytes()).hexdigest(),
            "class": c.get("class"), "method": method, "tile": bool(c.get("tile")),
        })
    manifest = {"format": "c4-ui-pack", "version": 1, "kind": "world", "entries": entries}
    (args.out / "manifest.json").write_text(json.dumps(manifest, indent=1, ensure_ascii=False) + "\n")
    print(f"{len(entries)} entries -> {args.out / 'manifest.json'}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    for cmd in ("inventory", "prepare", "register", "pack"):
        s = sub.add_parser(cmd)
        s.add_argument("--dump", type=Path, required=True)
        if cmd != "inventory":
            s.add_argument("--work", type=Path, required=True)
        if cmd == "pack":
            s.add_argument("--out", type=Path, required=True)
        elif cmd in ("prepare", "register"):
            s.add_argument("names", nargs="*")
    args = p.parse_args()
    {"inventory": cmd_inventory, "prepare": cmd_prepare, "register": cmd_register, "pack": cmd_pack}[args.command](args)


if __name__ == "__main__":
    main()

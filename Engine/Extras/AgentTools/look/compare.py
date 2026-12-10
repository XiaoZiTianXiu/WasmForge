"""The look compare core: one image comparison for every look check (web against native, size cuts, agent captures).

  python compare.py --ref <dir> --test <dir> [--ref2 <dir> ...] [--floors <floors.json>] --out <dir> [--width 960]
                    [--shots a,b] [--sheet] [--tag NAME]
  python compare.py floors --runs <dir> <dir> [<dir> ...] --out <floors.json>    (A/A floors from N runs of one build)
  python compare.py selftest [--out <dir>]

Each <dir> holds <shot>.png (or .jpg/.bmp); shots match by file stem. Images are resized to --width (keeping the reference's
aspect) before measuring, so runs at different resolutions compare. Metrics: CIEDE2000, SSIM,
3x3 regions, the A/A rule, and the SM5-against-D3D12 metrics below.

Per shot and region ("frame" and the 3x3 grid tl tc tr / ml mc mr / bl bc br):
  de_mean, de_p95   CIEDE2000 (sRGB D65 -> CIELAB; about 1 is a just-noticeable difference, over 5 a different colour)
  ssim_y            mean SSIM of luma (Rec. 709 on gamma-encoded values), Gaussian sigma 1.5 (Wang et al.)
  d_luma            test - reference mean luma (0-255)
  mad               mean |dRGB| over channels (0-255; the SM5-vs-D3D12 yardstick: <= 1 is "within 1/255")
  over16            share of pixels with any channel off by more than 16
  bright_ratio      test/reference mean luma of the reference's brightest quarter (lights, sky: auto exposure shows here)

Verdict per shot: every region must stay inside the run-to-run spread. The spread is the A/A floor: from --floors (written by
`floors` over N runs of one build: per shot and region the worst pairwise value), else from --ref2 runs (worst of
ref-vs-ref2), else the fallback de_mean <= 2.0 and ssim_y >= 0.90. Inside means de_mean <= max(floor * 1.5, floor + 0.5),
ssim_y >= min(floor - 0.02, floor * 0.98), mad <= max(floor * 1.5, floor + 0.5).
Writes <out>/look.json, <out>/look.md and with --sheet <out>/sheet.jpg (reference | test | CIEDE2000 0-10 heat map).
Needs numpy and Pillow; scipy is used when present (else a numpy Gaussian).
"""

from __future__ import annotations

import argparse
import itertools
import json
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

try:
    from scipy import ndimage
except ImportError:  # optional
    ndimage = None

EXTS = (".png", ".jpg", ".jpeg", ".bmp")
REGIONS = ["tl", "tc", "tr", "ml", "mc", "mr", "bl", "bc", "br"]
METRICS = ("de_mean", "de_p95", "ssim_y", "d_luma", "mad", "over16", "bright_ratio")


def find_shots(folder: Path) -> dict:
    return {p.stem: p for p in sorted(Path(folder).iterdir()) if p.suffix.lower() in EXTS}


def load(path: Path, size) -> np.ndarray:
    im = Image.open(path).convert("RGB")
    if im.size != tuple(size):
        im = im.resize(tuple(size), Image.LANCZOS)
    return np.asarray(im, dtype=np.float64)


def srgb_to_lab(rgb: np.ndarray) -> np.ndarray:
    c = rgb / 255.0
    lin = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    m = np.array([[0.4124564, 0.3575761, 0.1804375], [0.2126729, 0.7151522, 0.0721750], [0.0193339, 0.1191920, 0.9503041]])
    xyz = lin @ m.T / np.array([0.95047, 1.0, 1.08883])
    f = np.where(xyz > (6 / 29) ** 3, np.cbrt(xyz), xyz / (3 * (6 / 29) ** 2) + 4 / 29)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], axis=-1)


def ciede2000(lab1: np.ndarray, lab2: np.ndarray) -> np.ndarray:
    """Sharma, Wu and Dalal (2005), kL = kC = kH = 1."""
    L1, a1, b1 = lab1[..., 0], lab1[..., 1], lab1[..., 2]
    L2, a2, b2 = lab2[..., 0], lab2[..., 1], lab2[..., 2]
    c_bar = (np.hypot(a1, b1) + np.hypot(a2, b2)) / 2
    g = 0.5 * (1 - np.sqrt(c_bar ** 7 / (c_bar ** 7 + 25.0 ** 7)))
    a1p, a2p = (1 + g) * a1, (1 + g) * a2
    c1p, c2p = np.hypot(a1p, b1), np.hypot(a2p, b2)
    h1p = np.degrees(np.arctan2(b1, a1p)) % 360
    h2p = np.degrees(np.arctan2(b2, a2p)) % 360
    dLp = L2 - L1
    dCp = c2p - c1p
    dh = h2p - h1p
    dh = np.where(dh > 180, dh - 360, np.where(dh < -180, dh + 360, dh))
    dh = np.where(c1p * c2p == 0, 0, dh)
    dHp = 2 * np.sqrt(c1p * c2p) * np.sin(np.radians(dh / 2))
    Lbp = (L1 + L2) / 2
    Cbp = (c1p + c2p) / 2
    hsum = h1p + h2p
    hbp = np.where(np.abs(h1p - h2p) > 180, np.where(hsum < 360, hsum + 360, hsum - 360), hsum) / 2
    hbp = np.where(c1p * c2p == 0, hsum, hbp)
    t = (1 - 0.17 * np.cos(np.radians(hbp - 30)) + 0.24 * np.cos(np.radians(2 * hbp))
         + 0.32 * np.cos(np.radians(3 * hbp + 6)) - 0.20 * np.cos(np.radians(4 * hbp - 63)))
    dtheta = 30 * np.exp(-(((hbp - 275) / 25) ** 2))
    rc = 2 * np.sqrt(Cbp ** 7 / (Cbp ** 7 + 25.0 ** 7))
    sl = 1 + 0.015 * (Lbp - 50) ** 2 / np.sqrt(20 + (Lbp - 50) ** 2)
    sc = 1 + 0.045 * Cbp
    sh = 1 + 0.015 * Cbp * t
    rt = -np.sin(np.radians(2 * dtheta)) * rc
    return np.sqrt((dLp / sl) ** 2 + (dCp / sc) ** 2 + (dHp / sh) ** 2 + rt * (dCp / sc) * (dHp / sh))


def luma(rgb: np.ndarray) -> np.ndarray:
    return 0.2126 * rgb[..., 0] + 0.7152 * rgb[..., 1] + 0.0722 * rgb[..., 2]


def _gaussian(a: np.ndarray, sigma: float = 1.5) -> np.ndarray:
    if ndimage is not None:
        return ndimage.gaussian_filter(a, sigma, truncate=3.5)
    radius = int(3.5 * sigma + 0.5)
    x = np.arange(-radius, radius + 1)
    k = np.exp(-x * x / (2 * sigma * sigma))
    k /= k.sum()
    pad = np.pad(a, radius, mode="reflect")
    rows = np.apply_along_axis(lambda r: np.convolve(r, k, mode="valid"), 1, pad)
    return np.apply_along_axis(lambda c: np.convolve(c, k, mode="valid"), 0, rows)


def ssim_map(x: np.ndarray, y: np.ndarray) -> np.ndarray:
    c1, c2 = (0.01 * 255) ** 2, (0.03 * 255) ** 2
    mx, my = _gaussian(x), _gaussian(y)
    sxx, syy, sxy = _gaussian(x * x) - mx * mx, _gaussian(y * y) - my * my, _gaussian(x * y) - mx * my
    return ((2 * mx * my + c1) * (2 * sxy + c2)) / ((mx * mx + my * my + c1) * (sxx + syy + c2))


def region_slices(h: int, w: int) -> dict:
    out = {"frame": (slice(0, h), slice(0, w))}
    for i, name in enumerate(REGIONS):
        r, c = divmod(i, 3)
        out[name] = (slice(r * h // 3, (r + 1) * h // 3), slice(c * w // 3, (c + 1) * w // 3))
    return out


def measure(ref: np.ndarray, test: np.ndarray):
    de = ciede2000(srgb_to_lab(ref), srgb_to_lab(test))
    yr, yt = luma(ref), luma(test)
    sm = ssim_map(yr, yt)
    diff = np.abs(test - ref)
    rows = {}
    for name, sl in region_slices(*ref.shape[:2]).items():
        d = de[sl]
        ry, ty = yr[sl], yt[sl]
        bright = ry >= np.percentile(ry, 75)
        ref_bright = float(ry[bright].mean()) if bright.any() else 0.0
        rows[name] = {"de_mean": round(float(d.mean()), 3), "de_p95": round(float(np.percentile(d, 95)), 3),
                      "ssim_y": round(float(sm[sl].mean()), 4), "d_luma": round(float(ty.mean() - ry.mean()), 2),
                      "mad": round(float(diff[sl].mean()), 3),
                      "over16": round(float((diff[sl].max(axis=-1) > 16).mean()), 4),
                      "bright_ratio": round(float(ty[bright].mean()) / ref_bright, 4) if ref_bright > 0 else None}
    return rows, de


def limits(floor: dict | None) -> dict:
    if not floor:
        return {"de_mean": 2.0, "ssim_y": 0.90, "mad": None}
    return {"de_mean": max(floor["de_mean"] * 1.5, floor["de_mean"] + 0.5),
            "ssim_y": min(floor["ssim_y"] - 0.02, floor["ssim_y"] * 0.98),
            "mad": max(floor["mad"] * 1.5, floor["mad"] + 0.5) if floor.get("mad") is not None else None}


def passes(rows: dict, spread: dict | None) -> tuple[bool, list]:
    fails = []
    for name, m in rows.items():
        lim = limits((spread or {}).get(name))
        if m["de_mean"] > lim["de_mean"]:
            fails.append(f"{name} de_mean {m['de_mean']} > {lim['de_mean']:.2f}")
        if m["ssim_y"] < lim["ssim_y"]:
            fails.append(f"{name} ssim_y {m['ssim_y']} < {lim['ssim_y']:.3f}")
        if lim["mad"] is not None and m["mad"] > lim["mad"]:
            fails.append(f"{name} mad {m['mad']} > {lim['mad']:.2f}")
    return not fails, fails


def worst(a: dict | None, b: dict) -> dict:
    """Region rows combined into a floor: the larger difference, the lower SSIM."""
    if a is None:
        return {k: dict(v) for k, v in b.items()}
    out = {}
    for name in b:
        x, y = a[name], b[name]
        out[name] = {"de_mean": max(x["de_mean"], y["de_mean"]), "de_p95": max(x["de_p95"], y["de_p95"]),
                     "ssim_y": min(x["ssim_y"], y["ssim_y"]), "mad": max(x["mad"], y["mad"]),
                     "over16": max(x["over16"], y["over16"]), "d_luma": max(abs(x["d_luma"]), abs(y["d_luma"])),
                     "bright_ratio": None}
    return out


def heat(de: np.ndarray) -> Image.Image:
    v = np.clip(de / 10.0, 0, 1)
    rgb = np.stack([np.clip(3 * v, 0, 1), np.clip(3 * v - 1, 0, 1), np.clip(3 * v - 2, 0, 1)], axis=-1)
    return Image.fromarray((rgb * 255).astype(np.uint8))


def size_of(path: Path, width: int):
    w0, h0 = Image.open(path).size
    return (width, max(1, round(width * h0 / w0)))


def cmd_floors(args) -> int:
    runs = [find_shots(Path(r)) for r in args.runs]
    names = sorted(set.intersection(*(set(r) for r in runs)))
    if len(runs) < 2 or not names:
        raise SystemExit("compare floors: at least two runs with shots in common")
    floors = {}
    for name in names:
        size = size_of(runs[0][name], args.width)
        images = [load(r[name], size) for r in runs]
        floor = None
        for a, b in itertools.combinations(range(len(images)), 2):
            floor = worst(floor, measure(images[a], images[b])[0])
        floors[name] = floor
    out = {"runs": [str(r) for r in args.runs], "width": args.width, "pairs": len(runs) * (len(runs) - 1) // 2,
           "floors": floors}
    Path(args.out).write_text(json.dumps(out, indent=1), encoding="utf-8")
    print(f"compare floors: {len(names)} shots from {len(runs)} runs -> {args.out}")
    return 0


def compare(ref: Path, test: Path, out: Path, ref2: list[Path], floors_file: Path | None, width: int, shots: str,
            sheet: bool, tag: str) -> dict:
    ref_shots, test_shots = find_shots(ref), find_shots(test)
    ref2_shots = [find_shots(r) for r in ref2]
    floors = json.loads(Path(floors_file).read_text(encoding="utf-8"))["floors"] if floors_file else {}
    names = [s for s in (shots.split(",") if shots else sorted(ref_shots)) if s in ref_shots and s in test_shots]
    if not names:
        raise SystemExit(f"compare: no shot in both {ref} and {test}")
    out.mkdir(parents=True, exist_ok=True)
    result = {"tag": tag, "ref": str(ref), "test": str(test), "ref2": [str(r) for r in ref2],
              "floors": str(floors_file or ""), "width": width, "missing": sorted(set(ref_shots) ^ set(test_shots)),
              "shots": {}}
    tiles = []
    for name in names:
        size = size_of(ref_shots[name], width)
        a, b = load(ref_shots[name], size), load(test_shots[name], size)
        rows, de = measure(a, b)
        spread = floors.get(name)
        for extra in ref2_shots:
            if name in extra:
                spread = worst(spread, measure(a, load(extra[name], size))[0])
        ok, fails = passes(rows, spread)
        result["shots"][name] = {"pass": ok, "fails": fails, "regions": rows, "spread": spread,
                                 "rule": "A/A floor" if spread else "fallback (de_mean <= 2.0, ssim_y >= 0.90)"}
        if sheet:
            tiles.append((name, Image.fromarray(a.astype(np.uint8)), Image.fromarray(b.astype(np.uint8)), heat(de), ok))
    result["pass"] = all(s["pass"] for s in result["shots"].values())
    (out / "look.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
    lines = [f"# Look compare {tag}".rstrip(), "", f"- ref `{ref}`", f"- test `{test}`"]
    if ref2 or floors_file:
        lines.append(f"- A/A floor: {floors_file or ''} {' '.join(map(str, ref2))}".rstrip())
    lines += [f"- result: **{'PASS' if result['pass'] else 'FAIL'}**; missing in one run: {result['missing'] or 'none'}", "",
              "| Shot | Pass | dE00 mean | dE00 p95 | SSIM-Y | mean dRGB | over 16 | bright ratio | worst region (dE00) | floor dE00, SSIM |",
              "|---|---|---:|---:|---:|---:|---:|---:|---|---|"]
    for name, s in result["shots"].items():
        f = s["regions"]["frame"]
        w = max(REGIONS, key=lambda r: s["regions"][r]["de_mean"])
        sp = (s["spread"] or {}).get("frame")
        floor_text = f"{sp['de_mean']:.2f}, {sp['ssim_y']:.3f}" if sp else "-"
        lines.append(f"| {name} | {'yes' if s['pass'] else 'no'} | {f['de_mean']:.2f} | {f['de_p95']:.2f} | {f['ssim_y']:.3f} | "
                     f"{f['mad']:.2f} | {f['over16']:.2%} | {f['bright_ratio']} | {w} ({s['regions'][w]['de_mean']:.2f}) | "
                     f"{floor_text} |")
    (out / "look.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    if tiles:
        tw = 400
        th = round(tw * tiles[0][1].height / tiles[0][1].width)
        board = Image.new("RGB", (tw * 3, (th + 18) * len(tiles)), (24, 24, 24))
        draw = ImageDraw.Draw(board)
        for i, (name, a, b, h, ok) in enumerate(tiles):
            y = i * (th + 18)
            draw.text((4, y + 3), f"{name}  ref | test | dE00 0-10   {'pass' if ok else 'FAIL'}", fill=(230, 230, 230))
            for j, im in enumerate((a, b, h)):
                board.paste(im.resize((tw, th), Image.LANCZOS), (j * tw, y + 18))
        board.save(out / "sheet.jpg", quality=80)
    return result


def cmd_compare(args) -> int:
    result = compare(Path(args.ref), Path(args.test), Path(args.out), [Path(r) for r in args.ref2],
                     Path(args.floors) if args.floors else None, args.width, args.shots, args.sheet, args.tag)
    print(f"compare: {'PASS' if result['pass'] else 'FAIL'} {len(result['shots'])} shots -> {Path(args.out) / 'look.md'}")
    return 0 if result["pass"] else 1


def _scene(rng: np.random.Generator, gamma: float = 1.0, noise: float = 0.0, w: int = 320, h: int = 180) -> Image.Image:
    """A synthetic view: sky gradient, a lit ground, a box with a shadow; `gamma` stands in for r.TonemapperGamma."""
    y, x = np.mgrid[0:h, 0:w].astype(np.float64)
    img = np.zeros((h, w, 3))
    sky = y < h * 0.45
    img[sky] = np.stack([90 + 60 * (1 - y / h), 140 + 60 * (1 - y / h), 220 + 0 * y], axis=-1)[sky]
    ground = ~sky
    img[ground] = np.stack([100 + 40 * (x / w), 110 + 30 * (x / w), 90 + 10 * (x / w)], axis=-1)[ground]
    box = (x > w * 0.4) & (x < w * 0.6) & (y > h * 0.35) & (y < h * 0.7)
    img[box] = (200, 180, 150)
    shadow = (x > w * 0.6) & (x < w * 0.75) & (y > h * 0.6) & (y < h * 0.7)
    img[shadow] *= 0.5
    if noise:
        img += rng.normal(0, noise, img.shape)
    img = np.clip(img, 0, 255) / 255.0
    img = img ** (1.0 / gamma)
    return Image.fromarray((img * 255 + 0.5).astype(np.uint8))


def cmd_selftest(args) -> int:
    root = Path(args.out) if args.out else Path(tempfile.mkdtemp(prefix="ue59-look-selftest-"))
    rng = np.random.default_rng(7)
    runs = {}
    for name, gamma, noise in (("aa1", 1.0, 1.0), ("aa2", 1.0, 1.0), ("aa3", 1.0, 1.0), ("same", 1.0, 1.0),
                               ("gamma", 1.15, 1.0)):
        folder = root / name
        folder.mkdir(parents=True, exist_ok=True)
        for shot in ("view0", "view1"):
            _scene(rng, gamma, noise).save(folder / f"{shot}.png")
        runs[name] = folder
    floors_file = root / "floors.json"
    cmd_floors(argparse.Namespace(runs=[str(runs["aa1"]), str(runs["aa2"]), str(runs["aa3"])], width=320, out=str(floors_file)))
    same = compare(runs["aa1"], runs["same"], root / "cmp-same", [], floors_file, 320, "", True, "selftest same")
    regress = compare(runs["aa1"], runs["gamma"], root / "cmp-gamma", [], floors_file, 320, "", True, "selftest gamma 1.15")
    ident = measure(np.asarray(_scene(np.random.default_rng(1)), dtype=np.float64),
                    np.asarray(_scene(np.random.default_rng(1)), dtype=np.float64))[0]["frame"]
    bad = []
    if not same["pass"]:
        bad.append(f"an A/A-like run failed: {same['shots']['view0']['fails'][:2]}")
    if regress["pass"]:
        bad.append("the gamma 1.15 regression passed")
    if ident["de_mean"] != 0 or ident["mad"] != 0 or ident["ssim_y"] < 0.9999:
        bad.append(f"identical images differ: {ident}")
    print(f"look selftest: {'PASS' if not bad else 'FAIL ' + '; '.join(bad)} ({root}; gamma run frame dE00 "
          f"{regress['shots']['view0']['regions']['frame']['de_mean']}, mad {regress['shots']['view0']['regions']['frame']['mad']})")
    return 1 if bad else 0


def main(argv=None) -> int:
    argv = list(sys.argv[1:] if argv is None else argv)
    if argv and argv[0] in ("floors", "selftest"):
        parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
        sub = parser.add_subparsers(dest="command", required=True)
        f = sub.add_parser("floors")
        f.add_argument("--runs", nargs="+", required=True)
        f.add_argument("--out", required=True)
        f.add_argument("--width", type=int, default=960)
        s = sub.add_parser("selftest")
        s.add_argument("--out", default="")
        args = parser.parse_args(argv)
        return cmd_floors(args) if args.command == "floors" else cmd_selftest(args)
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--ref", required=True)
    parser.add_argument("--test", required=True)
    parser.add_argument("--ref2", action="append", default=[], help="another reference run of the same build (repeatable)")
    parser.add_argument("--floors", default="", help="A/A floors from `compare.py floors`")
    parser.add_argument("--out", required=True)
    parser.add_argument("--width", type=int, default=960)
    parser.add_argument("--shots", default="")
    parser.add_argument("--sheet", action="store_true")
    parser.add_argument("--tag", default="")
    return cmd_compare(parser.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""The shots of a host run side by side: OUTDIR/*.bmp into OUTDIR/sheet.png, four a row, each named under it.

  sheet.py OUTDIR [--cols 4] [--scale 1]
"""
import argparse
import pathlib

from PIL import Image, ImageDraw


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dir")
    ap.add_argument("--cols", type=int, default=4)
    ap.add_argument("--scale", type=int, default=1)
    a = ap.parse_args()
    d = pathlib.Path(a.dir)
    shots = sorted(d.glob("*.bmp"), key=lambda p: p.stat().st_mtime)
    if not shots:
        raise SystemExit(f"no shots in {d}")
    ims = [Image.open(p).convert("RGB") for p in shots]
    w, h = ims[0].size[0] * a.scale, ims[0].size[1] * a.scale
    cols = min(a.cols, len(ims))
    rows = (len(ims) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (w + 8) + 8, rows * (h + 22) + 8), (40, 40, 48))
    dr = ImageDraw.Draw(sheet)
    for i, (p, im) in enumerate(zip(shots, ims)):
        x, y = 8 + (i % cols) * (w + 8), 8 + (i // cols) * (h + 22)
        sheet.paste(im.resize((w, h), Image.NEAREST), (x, y))
        dr.text((x, y + h + 3), p.stem, fill=(230, 230, 230))
    out = d / "sheet.png"
    sheet.save(out)
    print(out)


if __name__ == "__main__":
    main()

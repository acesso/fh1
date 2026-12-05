#!/usr/bin/env python3
"""Test videos for host/host.c: every frame shows its number, and every sound sample of frame k is 1000 + k, so the
host can tell which frame is on the screen and which is in the speaker.

  synth.py OUT.fhv [--seconds 60] [--fps 24] [--size 320x180] [--silent] [--beeps] [--title T]

--beeps: for eyes and ears on the FH1 instead: every second starts with a white flash and a 1 kHz beep (60 ms), so
picture and sound can be seen to keep in step (the host cannot time these: their samples carry no frame number).

Written as firmware/tools/fh1video.py writes .fhv files (see its docstring); the JPEGs come from Pillow (baseline, 4:2:0).
"""
import argparse
import io
import math
import struct

from PIL import Image, ImageDraw, ImageFont

RATE = 44100


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--seconds", type=float, default=60)
    ap.add_argument("--fps", default="24")
    ap.add_argument("--size", default="320x180")
    ap.add_argument("--silent", action="store_true")
    ap.add_argument("--beeps", action="store_true")
    ap.add_argument("--title", default="Teste de sincronia")
    a = ap.parse_args()
    num, den = (int(x) for x in a.fps.split("/")) if "/" in a.fps else (int(a.fps), 1)
    w, h = (int(x) for x in a.size.split("x"))
    frames = int(a.seconds * num / den)
    rate = 0 if a.silent else RATE
    step = max(1, round(num / den))
    try:
        font = ImageFont.truetype("DejaVuSans-Bold.ttf", h // 3)
    except OSError:
        font = ImageFont.load_default()
    offsets, largest = [], 0
    with open(a.out, "wb") as f:
        f.write(b"\0" * 128)
        for k in range(frames):
            if k % step == 0:
                offsets.append(f.tell())
            flash = a.beeps and k % step == 0
            im = Image.new("RGB", (w, h), (255, 255, 255) if flash else (20 + k * 7 % 200, 40, 90 + k * 3 % 120))
            d = ImageDraw.Draw(im)
            d.rectangle([0, h - 12, (k % step + 1) * w // step, h - 1], fill=(240, 200, 40))   # where in its second
            d.text((w // 2, h // 2), str(k), fill=(0, 0, 0) if flash else (255, 255, 255), font=font, anchor="mm")
            d.text((4, 2), f"{k // step // 60}:{k // step % 60:02d}", fill=(255, 255, 255))
            buf = io.BytesIO()
            im.save(buf, "JPEG", quality=80, subsampling=2)
            j = buf.getvalue()
            n = ((k + 1) * rate * den // num - k * rate * den // num) if rate else 0
            f.write(struct.pack("<II", n, len(j)))
            if a.beeps:                                          # a beep for 60 ms from each second's start
                first = k * rate * den // num
                f.write(b"".join(struct.pack("<h", int(12000 * math.sin(2 * math.pi * 1000 * i / rate))
                                             if (i % rate) < rate * 60 // 1000 else 0) for i in range(first, first + n)))
            else:
                f.write(struct.pack("<h", 1000 + k) * n)
            f.write(j)
            largest = max(largest, len(j))
        index_at = f.tell()
        for o in offsets:
            f.write(struct.pack("<Q", o))
        f.seek(0)
        t = a.title.encode()[:80]
        f.write(struct.pack("<4sHHHHHHIIIIQII", b"FHV1", 128, w, h, num, den, 0, rate, frames, step, len(offsets),
                            index_at, largest, 0) + t + b"\0" * (80 - len(t)))
    print(f"{a.out}: {frames} frames {w} x {h} at {num}/{den}, sound {rate}, largest {largest}")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Videos for the FH1's Vídeos app: any file ffmpeg reads into an .fhv for the SD card's videos/ folder.

  fh1video.py convert <input> [-o out.fhv] [--title T] [--fps 24] [--quality 5] [--start S] [--duration S]
  fh1video.py show <file.fhv>
  fh1video.py play <file.fhv> [--start S]          watch it on the PC (ffplay), as the FH1 will show it
  fh1video.py export <file.fhv> [-o out.mkv]       back to a file any player opens (VLC...): .mkv or .avi keep the
                                                   FH1's frames as they are (fast); .mp4 re-encodes to H.264 + AAC

The picture: Motion JPEG (every frame a baseline JPEG, 4:2:0), scaled to fit 320 x 240 keeping its shape
(16:9 is 320 x 180, shown with black bars), its width a multiple of 16 (the decoder's blocks). The sound: mono, 16-bit PCM at 44.1 kHz, the rate the FH1 plays at.
--quality is ffmpeg's -q:v (2 best ... 31 worst): 5 is about 10 KB a frame, 1.1 GB an hour with the sound.
Needs ffmpeg on the PATH, or its path in FH1_FFMPEG (play: ffplay, or FH1_FFPLAY).

The file (little-endian):
  header, 128 bytes: "FHV1", u16 header size, u16 width, u16 height, u16 fps numerator, u16 fps denominator,
    u16 0, u32 sound rate (0: none), u32 frames, u32 index step (frames between entries), u32 index entries,
    u64 index offset, u32 largest JPEG, u32 0, then the title (UTF-8, up to 80 bytes, zero-padded)
  per frame: u32 sound samples, u32 JPEG bytes, the samples (int16), the JPEG. Frame k carries the sound from
    sample floor(k * rate * den / num) to floor((k + 1) * rate * den / num): the picture and its sound together.
  the index: u64 file offset of frame i * step, for every entry.
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

RATE = 44100
MAX_W, MAX_H = 320, 240
HEADER = 128


def ffmpeg():
    exe = os.environ.get("FH1_FFMPEG") or shutil.which("ffmpeg")
    if not exe:
        sys.exit("fh1video.py needs ffmpeg: install it (Fedora: dnf install ffmpeg-free, or RPM Fusion's ffmpeg), "
                 "or set FH1_FFMPEG to its path")
    return exe


def jpeg_size(j):
    """Width and height from a JPEG's SOF marker."""
    i = 2
    while i + 9 < len(j):
        if j[i] != 0xFF:
            i += 1
            continue
        m = j[i + 1]
        if m in (0xC0, 0xC1, 0xC2):
            h, w = struct.unpack(">HH", j[i + 5:i + 9])
            return w, h
        if m in (0xD8, 0x01) or 0xD0 <= m <= 0xD7:
            i += 2
            continue
        i += 2 + struct.unpack(">H", j[i + 2:i + 4])[0]
    raise ValueError("no SOF in the first frame")


def jpeg_frames(stream):
    """The JPEGs of an MJPEG stream, one by one (an EOI marker cannot appear inside a JPEG's coded data)."""
    buf = b""
    while True:
        chunk = stream.read(1 << 16)
        if not chunk:
            break
        buf += chunk
        while True:
            end = buf.find(b"\xff\xd9")
            if end < 0:
                break
            yield buf[:end + 2]
            buf = buf[end + 2:]
            start = buf.find(b"\xff\xd8")
            buf = buf[start:] if start >= 0 else b""


def convert(a):
    exe = ffmpeg()
    out = a.output or os.path.splitext(os.path.basename(a.input))[0] + ".fhv"
    title = a.title or os.path.splitext(os.path.basename(a.input))[0]
    fps_num, fps_den = (int(a.fps * 1000), 1000) if a.fps != int(a.fps) else (int(a.fps), 1)
    cut = []
    if a.start:
        cut += ["-ss", str(a.start)]
    if a.duration:
        cut += ["-t", str(a.duration)]
    with tempfile.TemporaryDirectory() as tmp:
        pcm_path = os.path.join(tmp, "sound.pcm")
        r = subprocess.run([exe, "-hide_banner", "-loglevel", "error", "-y", *cut, "-i", a.input, "-vn", "-ac", "1",
                            "-ar", str(RATE), "-c:a", "pcm_s16le", "-f", "s16le", pcm_path],
                           stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        has_sound = r.returncode == 0 and os.path.exists(pcm_path) and os.path.getsize(pcm_path) > 0
        if not has_sound:
            print("no sound found: the video plays silent")
        vf = (f"scale={MAX_W}:{MAX_H}:force_original_aspect_ratio=decrease:flags=lanczos,"
              f"scale=trunc(iw/16)*16:trunc(ih/2)*2,setsar=1,fps={fps_num}/{fps_den}")
        video = subprocess.Popen([exe, "-hide_banner", "-loglevel", "error", *cut, "-i", a.input, "-an", "-vf", vf,
                                  "-c:v", "mjpeg", "-q:v", str(a.quality), "-pix_fmt", "yuvj420p", "-f", "mjpeg", "-"],
                                 stdout=subprocess.PIPE)
        pcm = open(pcm_path, "rb") if has_sound else None
        rate = RATE if has_sound else 0
        offsets, largest, w, h, k = [], 0, 0, 0, 0
        step = max(1, round(fps_num / fps_den))                  # an index entry a second
        with open(out + ".part", "wb") as f:
            f.write(b"\0" * HEADER)
            for j in jpeg_frames(video.stdout):
                if k == 0:
                    w, h = jpeg_size(j)
                if k % step == 0:
                    offsets.append(f.tell())
                n = 0
                samples = b""
                if rate:
                    lo = k * rate * fps_den // fps_num
                    hi = (k + 1) * rate * fps_den // fps_num
                    n = hi - lo
                    samples = pcm.read(n * 2)
                    samples += b"\0" * (n * 2 - len(samples))      # the sound ended first: silence
                f.write(struct.pack("<II", n, len(j)))
                f.write(samples)
                f.write(j)
                largest = max(largest, len(j))
                k += 1
                if k % (step * 60) == 0:
                    print(f"\r{k // step // 60} min", end="", flush=True)
            if video.wait() != 0 or k == 0:
                sys.exit(f"ffmpeg could not read the picture of {a.input}")
            index_at = f.tell()
            for o in offsets:
                f.write(struct.pack("<Q", o))
            f.seek(0)
            t = title.encode("utf-8")[:80]
            f.write(struct.pack("<4sHHHHHHIIIIQII", b"FHV1", HEADER, w, h, fps_num, fps_den, 0, rate, k, step,
                                len(offsets), index_at, largest, 0) + t + b"\0" * (80 - len(t)))
        if pcm:
            pcm.close()
    os.replace(out + ".part", out)
    if os.path.getsize(out) >= 2 ** 31:
        print(f"warning: {out} is over 2 GB: the FH1 may not seek in it past 2 GB; "
              "a higher --quality number (smaller frames) or a shorter part keeps it under")
    secs = k * fps_den / fps_num
    print(f"\r{out}: {title}, {w} x {h}, {k} frames at {fps_num / fps_den:g} fps ({int(secs) // 60}:{int(secs) % 60:02d}), "
          f"sound {'%d Hz' % rate if rate else 'none'}, {os.path.getsize(out) / 1e6:.1f} MB, largest frame {largest} B")


def header(path):
    with open(path, "rb") as f:
        hd = f.read(HEADER)
    if len(hd) < HEADER or hd[:4] != b"FHV1":
        sys.exit(f"{path}: not an .fhv file")
    (_, size, w, h, num, den, _, rate, frames, step, entries, index_at, largest, _) = struct.unpack(
        "<4sHHHHHHIIIIQII", hd[:48])
    title = hd[48:128].split(b"\0")[0].decode("utf-8", "replace")
    return dict(size=size, w=w, h=h, num=num, den=den, rate=rate, frames=frames, step=step, entries=entries,
                largest=largest, title=title)


def export(a, out=None):
    """The .fhv's frames (JPEGs, copied or re-encoded) and sound into a file ffmpeg writes; returns its path."""
    exe = ffmpeg()
    hd = header(a.file)
    out = out or a.output or os.path.splitext(a.file)[0] + ".mkv"
    with tempfile.TemporaryDirectory() as tmp:
        vpath, apath = os.path.join(tmp, "video.mjpeg"), os.path.join(tmp, "sound.pcm")
        with open(a.file, "rb") as f, open(vpath, "wb") as v, open(apath, "wb") as s:
            f.seek(hd["size"])
            for _ in range(hd["frames"]):
                r = f.read(8)
                if len(r) < 8:
                    break
                n, j = struct.unpack("<II", r)
                s.write(f.read(n * 2))
                v.write(f.read(j))
        cmd = [exe, "-hide_banner", "-loglevel", "error", "-y",
               "-f", "mjpeg", "-framerate", f"{hd['num']}/{hd['den']}", "-i", vpath]
        if hd["rate"]:
            cmd += ["-f", "s16le", "-ar", str(hd["rate"]), "-ac", "1", "-i", apath, "-map", "0:v", "-map", "1:a"]
        if out.lower().endswith(".mp4"):
            cmd += ["-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18", "-c:a", "aac", "-b:a", "160k"]
        else:
            cmd += ["-c:v", "copy", "-c:a", "pcm_s16le"]
        cmd += ["-metadata", f"title={hd['title']}", out]
        if subprocess.run(cmd).returncode != 0:
            sys.exit(f"ffmpeg could not write {out}")
    return out


def play(a):
    player = os.environ.get("FH1_FFPLAY") or shutil.which("ffplay")
    if not player:
        sys.exit("fh1video.py play needs ffplay (it comes with ffmpeg), or FH1_FFPLAY; "
                 "else export the file and open it in any player")
    with tempfile.TemporaryDirectory() as tmp:
        path = export(a, os.path.join(tmp, "video.mkv"))
        hd = header(a.file)
        cmd = [player, "-hide_banner", "-loglevel", "error", "-autoexit", "-window_title", hd["title"] or a.file]
        if a.start:
            cmd += ["-ss", str(a.start)]
        subprocess.run(cmd + [path])


def show(a):
    hd = header(a.file)
    w, h, num, den, rate, frames, step, entries, largest, title = (
        hd[k] for k in ("w", "h", "num", "den", "rate", "frames", "step", "entries", "largest", "title"))
    secs = frames * den / num
    print(f"{title}: {w} x {h}, {frames} frames at {num / den:g} fps ({int(secs) // 60}:{int(secs) % 60:02d}), "
          f"sound {rate} Hz, index {entries} entries every {step} frames, largest frame {largest} B")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("convert")
    c.add_argument("input")
    c.add_argument("-o", "--output")
    c.add_argument("--title")
    c.add_argument("--fps", type=float, default=24)
    c.add_argument("--quality", type=int, default=5)
    c.add_argument("--start", type=float)
    c.add_argument("--duration", type=float)
    s = sub.add_parser("show")
    s.add_argument("file")
    p = sub.add_parser("play")
    p.add_argument("file")
    p.add_argument("--start", type=float)
    e = sub.add_parser("export")
    e.add_argument("file")
    e.add_argument("-o", "--output")
    a = ap.parse_args()
    if a.cmd == "export":
        print(export(a))
    else:
        {"convert": convert, "show": show, "play": play}[a.cmd](a)


if __name__ == "__main__":
    main()

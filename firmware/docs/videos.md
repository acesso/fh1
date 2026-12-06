# Vídeos

The video player (`firmware/apps/packages/videos`, SDK 0.14). It plays `.fhv` files from the SD card's `videos/`
folder (or `/int/videos`), full screen, with their sound at 44.1 kHz.

## Making videos

On a computer with ffmpeg (Fedora: `ffmpeg-free`, or RPM Fusion's `ffmpeg`):

```
firmware/tools/fh1video.py convert film.mp4 --title "O filme"     # film.fhv
firmware/tools/fh1video.py show film.fhv
firmware/tools/fh1video.py play film.fhv                          # on the PC (ffplay), as the FH1 shows it
firmware/tools/fh1video.py export film.fhv -o film.mkv            # for any player (VLC...)
```

An `.fhv` is the FH1's own file: PC players do not open it. `play` shows one on the PC; `export` writes a file
any player opens: `.mkv` or `.avi` keep the FH1's frames as they are (seconds), `.mp4` re-encodes them to H.264
and AAC.

Any file ffmpeg reads works. Options: `--fps` (24), `--quality` (ffmpeg's `-q:v`, 2 best to 31 worst; 5 is about
10 KB a frame), `--start` and `--duration` (seconds, for a part), `-o`. The picture is scaled to fit 320 x 240
keeping its shape (16:9 becomes 320 x 180, shown with black bars). The sound is mixed to mono. At the default
quality an hour takes about 1.1 GB. FAT32 keeps files under 4 GB, and the FH1 jumps reliably only within the
first 2 GB: the tool warns about bigger files (a higher `--quality` number, or a part at a time).

A source of about 480p is plenty: the FH1 shows 320 x 180 of it.

Copy the `.fhv` files to the card's `videos/` folder, or send them over Wi-Fi: the web console's Upload (a
phone's browser works) puts `.fhv` files in the card's `videos/` (it makes the folder), as big as its free space
(under 4 GB a file). The page checks each file with the FH1 before sending it and shows why one is refused (no card,
not enough room). Keep the phone's screen on meanwhile: a browser stops uploading in the background.

## Playing

- **The list:** up and down choose; red or Start play from where the video was left, blue from the start; yellow
  leaves. A bar under a title shows where it was left.
- **Playing:** red or Start pause; left and right jump 10 s (held: on every 0.3 s), L1 and R1 a minute; up and down
  the volume (kept); blue shows or hides the bar; yellow goes back to the list.
- Where each video was left is kept per user (`posicoes.txt` in the app's data folder): at a pause, at a stop, and
  every minute while playing. A video played to its end starts again from the start.

## The .fhv file

Described in full at the top of `firmware/tools/fh1video.py`. A 128-byte header (size, frame rate, sound rate,
frame count, index, the largest frame, the title), then one record per frame: the sound heard while it shows (16-bit
mono samples) and its picture (a baseline JPEG, 4:2:0, its width a multiple of 16). An index at the end gives where
every second starts, for jumps.

Motion JPEG is decoded by [JPEGDEC](../apps/packages/videos/main/jpegdec/README.md), its colour conversion in the
S3's vector instructions. Every frame stands alone, so a jump needs no keyframe and a slow frame costs that frame only.

## Picture and sound in step

The sound goes ahead into the firmware's sound stream (1.5 s of it); the pictures wait in a queue (48 frames). The
clock is the stream's count of samples played, less the 40 ms from the mixer to the speaker. Each frame is decoded
when its time comes, picked ahead by the time decoding takes (a running average) and the 20 ms the screen takes on
average, so it shows as its sound is heard. A frame that comes too late is dropped; the sound never waits for the
picture. Without sound, the clock is the millisecond count.

Reading ahead stops after 8 ms a frame, so a slow card delays the sound, not the picture.

## Development

Console commands (`fh1dev.py op dev "TEXT"`): `play N` (the list's Nth, from 0), `stats` (frames shown and dropped, decoding
time, the sound's gaps; also logged every 10 s while playing), `simd 0` / `simd 1` (the vector colour conversion off
and on, to compare colours with the plain C).

**On the PC:** `host/` builds the player with the SDK stubbed: a simulated sound mixer, reading time as on the card
(10 MB/s, on the player's own core), the screen task's timing, guard bytes around every allocation, screenshots as
BMP files. `host/synth.py` makes test videos whose frames carry their number in the picture and in every sound
sample, so the host times each picture against its sound. `synth.py --beeps` makes one to watch on the FH1 instead: a
white flash and a beep at the start of every second.

```
cd firmware/apps/packages/videos
host/suite.sh OUTDIR        # every script in host/tests; exits non-zero when one fails
```

The scripts check the lag between picture and sound (`sync MAX`), what is on screen (`expect`), and save screenshots
(`shot`). The plain C decoder runs on the PC; the S3's colour conversion only on the FH1.

#!/bin/sh
# The player on the PC: synth.py's test videos, every script in host/tests, each from a clean data folder.
#   host/suite.sh [OUTDIR]      (from the package's folder; needs Pillow: /usr/bin/python3 has it)
set -e
cd "$(dirname "$0")"
make -s
out=${1:-$(mktemp -d)}
mkdir -p "$out/sd/videos"
py=${FH1_PYTHON:-/usr/bin/python3}
[ -f "$out/sd/videos/sync24.fhv" ] || "$py" synth.py "$out/sd/videos/sync24.fhv" --seconds 120
[ -f "$out/sd/videos/ntsc.fhv" ] || "$py" synth.py "$out/sd/videos/ntsc.fhv" --seconds 20 --fps 30000/1001 --size 320x240 --title "NTSC 4:3"
[ -f "$out/sd/videos/mudo.fhv" ] || "$py" synth.py "$out/sd/videos/mudo.fhv" --seconds 15 --silent --size 160x120 --title "Sem som, pequeno"
fail=0
for t in tests/*.script; do
    name=$(basename "$t" .script)
    rm -rf "$out/$name" && mkdir -p "$out/$name"
    echo "== $name"
    if ./host "$t" "$out/sd" "$out/$name"; then :; else echo "!! $name failed"; fail=1; fi
done
echo "screenshots in $out"
exit $fail

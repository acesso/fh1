#!/bin/sh
# Builds the demo, runs demo.script into out/ and puts the shots side by side (out/sheet.png).
set -e
cd "$(dirname "$0")"
make -s
rm -rf out && mkdir out
./host demo.script out
python3 ../sheet.py out

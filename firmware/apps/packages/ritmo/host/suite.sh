#!/bin/sh
# Ritmo's checks on the PC: builds host/host, runs each script into host/out/NAME, checks what the logs say, and
# puts every shot side by side (host/out/NAME/sheet.png). From anywhere: host/suite.sh.
set -e
cd "$(dirname "$0")"
make -s
fail=0
run() {                                    # run NAME: host/out/NAME, its output in log.txt
  rm -rf "out/$1" && mkdir -p "out/$1"
  if ./host "$1.script" "out/$1" > "out/$1/log.txt" 2>&1; then echo "ok   $1"; else echo "FAIL $1"; cat "out/$1/log.txt"; fail=1; fi
  python3 ../../../engine/host/sheet.py "out/$1" > /dev/null
}
expect() {                                 # expect NAME TEXT: TEXT in its log
  if grep -q -- "$2" "out/$1/log.txt"; then echo "ok   $1: $2"; else echo "FAIL $1: no \"$2\""; fail=1; fi
}
for s in menu play miss pause; do run $s; done
expect play "perfect 1 good 0 ok 0 miss 0"            # the hand-timed first note: perfect
expect play "miss 0"                                   # and by itself, every note
expect miss "health 0"
exit $fail

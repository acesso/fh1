#!/bin/sh
# Ataque Galáctico's checks on the PC: builds host/host, runs each script into host/out/NAME, checks what the logs
# say, and puts every shot side by side (host/out/NAME/sheet.png). From anywhere: host/suite.sh.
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
for s in title play boss over; do run $s; done
expect play "wave [3-9]"                               # flying itself, it clears waves
expect play "state 0 score 725 .* best 725"           # left half way: kept in the records
expect boss "wave 5 hp 5 enemies [1-9]"                # the boss and its wave
expect over "state 2 score"                            # one life, under fire: game over
expect over "state 1 score 0 wave 1 hp 5"              # again: a new game
exit $fail

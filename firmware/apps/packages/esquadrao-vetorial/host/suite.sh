#!/bin/sh
# Esquadrão Vetorial's checks on the PC: builds host/host, runs each script into host/out/NAME, checks what the logs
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
for s in title play over; do run $s; done
expect play "state 1 score [1-9][0-9]* kills [1-9]"          # aiming by itself, it shoots shapes down
expect play "wave 2 "                                        # ten down: wave 2
expect play "state 0 .* best [1-9]"                          # left half way: kept in the records
expect over "state 2 .* hp 0"                                # one life, shapes let in: game over
expect over "state 1 score 0 kills 0 wave 1 hp 5"            # again: a new game
exit $fail

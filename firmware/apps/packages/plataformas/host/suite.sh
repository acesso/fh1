#!/bin/sh
# Plataformas's checks on the PC: builds host/host, runs each script into host/out/NAME, checks what the logs say,
# and puts every shot side by side (host/out/NAME/sheet.png). From anywhere: host/suite.sh.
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
for s in title level1 level3 lose; do run $s; done
expect level1 "state 1 level 1 score 30 coins 3 lives 3"     # three coins on the way
expect level1 "state 2 level 1 .* lives 2"                   # into the pit: a life lost
expect level1 "state 3 level 1"                              # the flag
expect level1 "state 1 level 2"                              # level 2 next
expect level3 "state 1 level 3 score 50 "                    # landed on the enemy: 50
expect level3 "state 5 level 3 score 150 "                   # the last flag: won (100 more)
expect lose "state 4 "                                       # the last life: game over
exit $fail

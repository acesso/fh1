#!/bin/sh
# Masmorra's checks on the PC: builds host/host, runs each script into host/out/NAME, checks what the logs say,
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
for s in title play auto lands over; do run $s; done
expect title "state 0 floor 1 .* save 0 best 0 ach 0"                         # nothing yet
expect play "state 1 floor 1 hp 20/20 lvl 1 .* bag 0 .* save 1 "               # floor 1, saved at its start
expect play "state 1 floor 1 .* bag 1 "                                        # the chest's item
expect play "state 9 floor 1 .* lvl 3 .* gold 35 .* bag 2 "                    # a potion bought for 15
expect play "state 0 floor 1 .* save 1 "                                       # left: the run waits
expect play "state 1 floor 1 hp 20/20 lvl 1 .* gold 0 .* bag 0 "               # gone on with: the floor's start
expect auto "state [1-3] floor [4-9] .* lvl [3-9] "                            # the dragon beaten, further down
expect auto "state 0 floor [4-9] .* save [4-9] "                               # left: saved there
expect auto "state [12] floor [4-9] .* lvl [3-9] "                             # gone on with, the level kept
expect lands "state 1 floor 6 .* boss [0-9]"                                   # the lich
expect lands "state 1 floor 9 .* boss [0-9]"                                   # the golem
expect lands "state [1-3] floor 1[6-9] "                                       # hell
expect over "state 4 floor 3 hp 0/.* save 0 best 3 "                           # dead: no save, floor 3 kept
expect over "state [12] floor 1 hp 20/20 "                                     # again
expect over "state 0 floor 1 .* best 3 "                                       # the title
exit $fail

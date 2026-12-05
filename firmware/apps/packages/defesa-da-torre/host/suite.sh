#!/bin/sh
# Defesa da Torre's checks on the PC: builds host/host, runs each script into host/out/NAME, checks what the logs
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
for s in title play auto final over; do run $s; done
expect play "state 2 level 1 wave 0 running 0 money 30 hp 20 towers 1"         # an archer for 15
expect play "state 5 level 1 wave 1 running 0 .* hp 20 towers 1 kills 5"       # five runners down, none through
expect play "state 0 level 1 wave 1 .* best 1"                                  # left half way: wave 1 kept
expect auto "state [2-6] level [2-9] "                                          # a map held: the next
expect auto "level 5 wave 2[2-5] .* hp [1-9]"                                   # the ice crowd held
expect final "state 8 level 9 wave 45 .* enemies 0"                             # the bosses down: victory
expect over "state 7 level 1 wave 1 .* hp 0"                                    # the castle fell
expect over "state 2 level 1 wave 0 running 0 money 45 hp 20 towers 0"          # again: a new game
expect over "state 2 level 4 wave 15 running 0 money 225 "                      # map 4: wave 16 next, more money
expect over "state 0 level 4 wave 15 .* best 1$"                                # from map 4: no record
exit $fail

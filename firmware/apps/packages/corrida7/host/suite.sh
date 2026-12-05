#!/bin/sh
# Corrida 7's checks on the PC: builds host/host, runs each script into host/out/NAME, checks what the logs say, and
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
for s in title race drive records; do run $s; done
expect race "state 3 lap 3"                            # three laps by itself: the finish
expect drive "speed 2[56] "                         # a second coasting on the road: drag (4/s)
expect drive "speed 1[345] "                        # on the grass: drag and grass (16/s)
# the table: four laps, the shortest first
if grep "records" out/records/log.txt | tail -1 | sed 's/.*records//' | tr ' ' '\n' | grep . |
   awk 'NR > 1 && $1 < prev { bad = 1 } { prev = $1; n++ } END { exit bad || n != 4 }'; then
  echo "ok   records: four laps, shortest first"; else echo "FAIL records: $(grep records out/records/log.txt | tail -1)"; fail=1; fi
exit $fail

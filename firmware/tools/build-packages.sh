#!/bin/sh
# Builds the packages that ship with the firmware and copies the .fpk files to OUT_DIR:
#   tools/build-packages.sh OUT_DIR [PACKAGE...]
# PACKAGE names a folder in apps/packages (default: taticas-da-ilha construcao-legal duel doom videos ritmo corrida7 ataque-galactico plataformas esquadrao-vetorial defesa-da-torre masmorra). Every asset pool in assets/pools with a
# sound recipe (sfx.json) is built and packed too. Needs ESP-IDF's environment (export.sh), and Pillow and
# numpy for /usr/bin/python3 (tools/fh1art.py, tools/fh1sfx.py), or for the Python FH1_PYTHON names.
set -e
out=$(mkdir -p "$1" && cd "$1" && pwd); shift
fw=$(cd "$(dirname "$0")/.." && pwd); repo=$(dirname "$fw")
[ $# -gt 0 ] || set -- taticas-da-ilha construcao-legal duel doom videos ritmo corrida7 ataque-galactico plataformas esquadrao-vetorial defesa-da-torre masmorra
# tools/elfcheck.py checks each app against the firmware's own elf_loader (firmware/managed_components): fetch the
# firmware's managed components first when this checkout has not built the firmware.
if [ ! -d "$fw/managed_components/espressif__elf_loader" ]; then
  idf.py -C "$fw" -B "$fw/build-deps" -D SDKCONFIG="$fw/build-deps/sdkconfig" reconfigure >/dev/null
fi
for p in "$@"; do
  "$fw/tools/pkgbuild.sh" "$fw/apps/packages/$p"
  cp "$fw/apps/packages/$p"/*.fpk "$out/"
done
# A recipe's "variants" ({"22k": 22050}) are packed too, as version <version>-<name> (rpg-sfx_3-22k.fpk); the bank at
# the recipe's own rate is built last, so the pool's folder ends with it.
py=${FH1_PYTHON:-/usr/bin/python3}
for recipe in "$repo"/assets/pools/*/sfx.json; do
  pool=$(dirname "$recipe")
  (cd "$pool" && rm -f ./*.fpk
   version=$("$py" -c 'import json; print(json.load(open("manifest.json"))["version"])')
   "$py" -c 'import json; [print(k, v) for k, v in json.load(open("sfx.json")).get("variants", {}).items()]' |
   while read -r name rate; do
     "$py" "$fw/tools/fh1sfx.py" build sfx.json --rate "$rate" && python "$fw/tools/fpk.py" pack . --version "$version-$name"
   done
   "$py" "$fw/tools/fh1sfx.py" build sfx.json && python "$fw/tools/fpk.py" pack .)
  cp "$pool"/*.fpk "$out/"
done
ls -l "$out"

#!/bin/sh
# Flashes the board check onto a board in download mode (or one already running it) and follows its report:
#   tools/boardcheck/run.sh [PORT] [80m]     80m: the 80 MHz baseline (sdkconfig.defaults.80m) instead of 120 MHz
# PORT: default the first Espressif USB-Serial-JTAG in /dev/serial/by-id (the ttyACM number moves at every reset).
# Stops at "BOARDCHECK PASS/FAIL", or as soon as the board goes quiet for 30 s or its port disappears (a reboot
# loop, a hang). Needs ESP-IDF's environment (export.sh). The whole report: boardcheck.log here.
set -e
port=${1:-$(ls /dev/serial/by-id/usb-Espressif_USB_JTAG* 2>/dev/null | head -1)}
[ -n "$port" ] || { echo "no Espressif USB-Serial-JTAG port: put the board in download mode (hold BOOT, tap RESET)"; exit 1; }
cd "$(dirname "$0")"
if [ "$2" = 80m ]; then
  b=build-80m
  idf.py -B $b -D SDKCONFIG=$b/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.80m" build >/dev/null 2>&1
else
  b=build
  idf.py build >/dev/null 2>&1
fi
idf.py -B $b -p "$port" flash >/dev/null 2>&1      # (ends with a watchdog reset: the board boots the check)
python - "$port" <<'PY'
import sys, time, serial
port = sys.argv[1]
log = open("boardcheck.log", "w")
import subprocess
time.sleep(1.0)                               # the board leaves USB at the flash's reset, and comes back
for _ in range(50):
    try:
        # Opening a port raises DTR and RTS (the kernel's CDC driver), which resets an S3's USB-Serial-JTAG into
        # download mode; at speed 0 the driver leaves them alone. Then 115200 with both released.
        subprocess.run(["stty", "-F", port, "0"], check=True, capture_output=True)
        s = serial.Serial()
        s.port, s.baudrate, s.timeout = port, 115200, 1
        s.dtr = s.rts = False
        s.open()
        break
    except Exception:
        time.sleep(0.2)
else:
    sys.exit(f"{port} did not come back after flashing")
last, buf = time.time(), b""
while True:
    try:
        chunk = s.read(4096)
    except Exception as e:
        sys.exit(f"FAILED: the port went away ({e}): a reboot or a crash; see boardcheck.log")
    if chunk:
        last = time.time()
        buf += chunk
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            text = line.decode(errors="replace").rstrip()
            log.write(text + "\n"); log.flush()
            if text.startswith(("check:", "chip:", "efuse:", "flash:", "psram:", "temperature:", "BOARDCHECK", "stress:",
                                "E (", "Guru", "abort", "rst:")):
                print(text, flush=True)
            if text.startswith("BOARDCHECK PASS"):
                sys.exit(0)
            if text.startswith("BOARDCHECK FAIL") or "Guru Meditation" in text or "rst:0x" in text and "POWERON" not in text:
                sys.exit(1 if "BOARDCHECK FAIL" in text else f"FAILED: {text}")
    elif time.time() - last > 30:
        sys.exit("FAILED: no output for 30 s (hung?); see boardcheck.log")
PY

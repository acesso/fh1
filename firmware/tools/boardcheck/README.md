# Board check

A small ESP-IDF app that checks a new ESP32-S3 board at the FH1 firmware's settings, before anything is wired to it:
- CPU 240 MHz;
- QIO flash at 120 MHz, with the flash's high-performance mode;
- octal PSRAM at 120 MHz;
- code and read-only data running from PSRAM.

It reports:
- **The chip:** revision, package, MAC, the eFuses' flash and PSRAM fields, the flash's JEDEC id and size.
- **The CPU clock:** its cycle counter against the system timer.
- **Flash:** 1 MB of its own `test` partition written with a pattern, then read back 8 times directly and 16 times
  through the cache, every word checked. That partition is the only thing it writes.
- **PSRAM:** every free block written and checked with three patterns, then memset and memcpy speed.
- **Both at once:** 20 s of PSRAM on core 1 and flash on core 0, with progress every 5 s.
- **The die's temperature,** before and after.

Its last line is `BOARDCHECK PASS` or `BOARDCHECK FAIL (n)`.

```
. ~/esp/esp-idf-v6.1/export.sh
tools/boardcheck/run.sh [PORT] [80m]
```

- **PORT** defaults to the first Espressif USB-Serial-JTAG in `/dev/serial/by-id`; the `ttyACM` number moves at every reset.
- **`80m`** runs the 80 MHz baseline (`sdkconfig.defaults.80m`) instead, for comparison.
- **Download mode:** a board still on other firmware may have to be put in it by hand first (hold BOOT, tap RESET).

The script flashes the check and follows the report until PASS or FAIL. It also stops if the board goes quiet for 30 s, or its port disappears. The whole log goes to `boardcheck.log`.

The port is opened at speed 0 and then set to 115200, with DTR and RTS released. Opened the usual way, the kernel
raises both, and the S3's USB-Serial-JTAG takes that as a reset into download mode.

The first FH1 unit's results are in `hardware/modules/esp32-s3-mini.md`.

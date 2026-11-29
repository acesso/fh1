# Architecture

## Block diagram

```
      USB-C on the S3 mini board (flash, console)     USB-C on the charger board (charge)
                                                             │ 5 V
                                                             ▼ charger IN+
 18650 ──► charger + protection (TP4056 + DW01) ──► power path ──► VSYS (3.0–4.2 V)
                                                                     │
               ┌──── off switch (P-FET on VSYS) ─────────────────────┤
               ▼                                                     │
        buck-boost 3.3 V (TPS63802 module, ~11 µA Iq in power-save)              │
               │ 3V3                                                 │
               ▼                                                     └──► speaker amp (NS4150B on the audio module, from VSYS for more volume)
   ┌──────────────────── ESP32-S3 N16R8 ───────────────────────┐
   │ SPI2 ─────────► IPS display 320×240 (ST7789 / ILI9341)    │
   │ LEDC PWM ─────► backlight                                 │
   │ SDMMC ────────► micro-SD                                  │
   │ I2S0 ─ BCLK/WS shared ─► amp (DOUT) + MEMS mic (DIN)      │
   │ ADC1 ─────────► thumbstick X / Y                          │
   │ I2C ──────────► MCP23017 #1 (buttons, status, enables)     │
   │            └──► MCP23017 #2 (amp, charger, radio, L1/R1)   │
   │            └──► RTC (optional)                            │
   │ ADC1 ─────────► battery voltage (divider from B+)          │
   │ RTC GPIO ─────► expander INT (any button wakes)           │
   │ SPI3 ─────────► E28 2.4 GHz LoRa radio (V1)               │
   │ SPI3 ─────────► camera coprocessor (deferred, reserved)   │
   └───────────────────────────────────────────────────────────┘
```

## Buses

- **Display on SPI2 (FSPI), its own bus.** MOSI, SCK, CS, DC; reset from the expander or tied to the S3's EN through an RC. No MISO.
  - **Pins:** SCK and MOSI on SPI2's IO_MUX pins (GPIO12, GPIO11), which take the bus past the GPIO matrix's 40 MHz; CS (GPIO38), DC and RST through the matrix, where timing is not the limit.
  - **Speed:** the firmware runs 40 MHz, 5 MB/s: a full 320 × 240 RGB565 screen (1.23 Mbit) in about 31 ms, so the driver sends up to 30 changed screens a second; measured on the FH1 board, full-screen motion about 30 fps (`firmware/docs/display-bench.md`). 80 MHz reaches 60 but shows artifacts on the built board (open question 22).
  - **Colours:** the chosen module shows true colours without INVON (the firmware leaves inversion off), RGB order.
  - **What the panel's own memory buys:** the ST7789 refreshes itself from its frame memory, so only changed rectangles go over the bus and static screens cost nothing. The dev board's RGB panel (16-bit at 10 MHz, 20 MB/s) has no frame memory and must be streamed every frame, about 38 times a second.
  - **No tearing sync:** the module has no TE line out (not on the 9-pin header nor the 8080 sockets; only on the
    panel's own 40-pin flex), so fast motion tears, and its SDA-O does not answer reads in its serial mode. A module
    with TE out is the fix (open question 25).
  - **Faster options:** 80 MHz on these pins once the lanes are clean (open question 22), and an 8-bit 8080 parallel bus (open question 23). The 8080 bus takes 11 pins and does not fit the current GPIO budget.
- **micro-SD on SDMMC, 4-bit.** CLK, CMD and D0–D3 on the SPI/SDIO breakout (`modules/micro-sd-sdio-board.md`), CLK on the strapping pin 45 and D1 and D3 on UART0's pins. It runs alongside the display without sharing a bus.
  - **Card detect (DET):** an input on MCP #1 (GPB5).
- **I2S0 full duplex.** One BCLK and WS feed both the amp and the mic, so audio in and out run at one sample rate (16–32 kHz). 4 pins in total.
- **I2C, 400 kHz.** The control plane: the GPIO expanders, the codec, an optional RTC, the camera's SCCB.
- **Battery voltage (no fuel-gauge chip):** a 220 kΩ / 220 kΩ divider from the cell's B+ (after the reverse FET), with 100 nF across the lower resistor, into an ADC1 pin.
  - **Drain:** about 10 µA, always, which is negligible for an 18650.
  - **Reading:** the S3's calibrated ADC reads it to about ±1–2 %. The firmware turns it into a percentage with a Li-ion discharge curve, read when the load is light (sag under load lowers it), and averaged.
  - **Uses:** the battery icon and low-battery shutdown.
  - **Possible upgrade:** an INA219 module on I2C, with a 0.01–0.02 Ω shunt in the battery line, measures current as well. That allows charge counting and power profiling, and frees the ADC pin. Not in phase 1.
- **GPIO expanders: two MCP23017 modules** (26 × 21 mm, chip pre-soldered; 16 I/O each, internal 100 kΩ pull-ups, ~1 µA standby; `modules/mcp23017-module.md`).
  - **Why two:** the bus could take many more devices; the limit is pins. The plan needs about 22, and one chip has 16.
  - **Shared interrupt:** both chips' INTA/INTB are mirrored and set open-drain, then tied together to one RTC GPIO with a pull-up.
  - **Output-only pins:** on current silicon, **GPA7 and GPB7 are output-only**, so they carry enables.
  - **Expander #1 (address 0x21), on the main board next to the buttons:** it lies chip down, so its lower row (GPA) takes the lines coming up from the buttons below (red, yellow, green, Start, Select and the red, yellow and green LED cathodes); its upper row (GPB) blue and its LED cathode, the SD card detect, the stick's power and the radio's RX_EN, TX_EN and NRESET.
  - **Expander #2 (address 0x20), on the second board:** the amp enable, the gyro's INT, L, the RTC's INT and R on GPB (GPB5, GPB4, GPB3, GPB1, GPB0); the charger's CHRG and STDBY on GPA (GPA4, GPA5). GPB7 is spare on both, GPA7 on #2. The full table is in `wiring.md`.
  - **Parts around each chip:** already on the module (decoupling, RESET and address resistors). Only the first module's A0 is tied to 3V3, for 0x21; the second keeps 0x20.
  - **Latency:** reading 2 bytes at 400 kHz takes about 60 µs, so polling every frame is free. INT on an RTC GPIO lets any button wake the S3 from light or deep sleep.

## Power tree

- **Cell:** one 18650, 3.0–4.2 V, 2500–3500 mAh. A protected cell, or a charger module with DW01 + 8205 protection.
- **Charging:** the **charger board's own USB-C is the only charging port** (power only), on the second board. The S3 mini board's USB-C is for flashing and the console; without the second board, it runs the main board through the S3 board's own regulator.
- **Power path:** a P-MOSFET (AO3401) plus Schottky (1N5819) load-sharing circuit. With USB in, the system runs from USB and the cell only charges, so the TP4056 terminates properly.
- **3.3 V:** a buck-boost (TPS63802 or similar, about 2 A).
  - It holds 3.3 V down to a 3.0 V cell, so the whole capacity is usable.
  - An LDO would drop out near 3.5 V and leave about 15 % of the cell unused.
  - It feeds the S3 mini board's 3V3 pins directly. With USB in, the board's own regulator also drives 3V3 from VIN; measure that the two share the rail peacefully, or lift that regulator's output pin.
- **Off switch:** a slide switch driving an AO3401 P-MOSFET in the VSYS line, after the charger and the power path. The chosen buck-boost module has no EN pad. When off, only the charger, the protection and the FET's leakage remain; charging still works, and the amp and (through the buck-boost) everything on 3V3 are cut too.
- **Speaker amp from VSYS:** the audio module's NS4150B (its VCC pin) takes about 3.0–5.5 V, and a higher rail gives more volume.
- **Radio from 3V3 (V1):** the E28 takes 1.8–3.6 V, so never VSYS. Its 580 mA TX bursts come from the TPS63802, with a 470 µF polymer at the module. The firmware never transmits on it while Wi-Fi is busy.

## GPIO budget (ESP32-S3 mini board, ESP32-S3R8)

**Off-limits:**
- 26–32: flash and the octal PSRAM's chip select. Only 26 reaches the headers; leave it unconnected.
- 33–37: octal PSRAM. They reach the headers too; leave them unconnected.
- 19/20: native USB, wired to the board's USB-C (not on the headers).

**Usable:**
- **Clean (26):** 1–18, 21, 38–42, 47, 48. On this board 48 probably drives the RGB LED: remove the LED before using it.
- **More after giving up UART0 (2):** 43/44, the micro-SD's D1 and D3. The console goes over native USB instead.
- **Strapping:** 0, 3, 45, 46. 0 is the S3 mini's BOOT button, not wired out (the firmware reads it as Menu too). Menu itself is on MCP #1.

| Function | Pins | Notes |
|---|---|---|
| Display SPI (MOSI, SCK, CS, DC) + RST | 5 | SCK and MOSI on SPI2's IO_MUX pins (12, 11) for 80 MHz; CS (38), DC (47), RST (48) through the GPIO matrix |
| Backlight PWM | 1 | Drives a small N-MOSFET (BS170 on hand, or AO3400) |
| SDMMC 4-bit | 6 | 43, 44 (UART0) and 45 (strapping, CLK) among them |
| I2S (BCLK, WS, DOUT, DIN) | 4 | |
| I2C (SDA, SCL) | 2 | |
| Expander INT | 1 | RTC GPIO (0–21) |
| Thumbstick X, Y | 2 | ADC1 only (1–10); ADC2 is unusable with Wi-Fi on |
| Menu | — | On MCP #1 (GPA3), like the other buttons; any press can wake the S3 through the expander INT |
| Codec MCLK (ES8311) | 1 | Unused: the ES8311 clocks itself from BCLK (MCLK over the cable was too ragged); the pin, held low, shields SCL in the cable. Its amp enable (PA_EN) goes on the second expander, on the second board with the codec |
| Battery voltage | 1 | ADC1 only (1–10), from the divider on B+ |
| **Core total** | **23** | 5 clean pins left |
| E28 radio (SPI3: NSS 13, SCK 15, MOSI 17, MISO 21; BUSY 7; DIO1 9), V1 | 6 | The camera coprocessor later shares the SPI3 bus with its own CS. RX_EN, TX_EN, NRESET on MCP #1 |
| Reserved: camera coprocessor link (SPI: SCK, MOSI, MISO, CS) | 4 | Goes to the second-board header |
| **Core + reservations** | **31** | Only the strapping pin 46 is left, for a line with no pull-up. GPIO18 (MCK) is held low as a shield; it could be freed by rewiring the cable |

The camera is not part of the first build. The reservation above fits a camera coprocessor; a direct DVP camera (12 pins) would not fit next to the radio:

- **Camera coprocessor.** A tiny ESP32-S3 camera board, such as the Seeed XIAO ESP32S3 Sense (21 × 17.5 mm, camera + mic + SD), on the second board.
  - It talks to the main S3 over SPI or UART: 2–4 pins.
  - It is power-gated from the expander, so it costs nothing when the camera app is closed.

## Power budget (estimates, to be measured)

| Block | Gaming, Wi-Fi off | Wi-Fi on | Pet idle (deep sleep) |
|---|---|---|---|
| S3 @ 240 MHz | 50–70 mA | 100–130 mA avg, 350–500 mA peaks | ~8 µA |
| Display logic + backlight (mid) | 25–40 mA | 25–40 mA | 0 (backlight off, panel in sleep: ~10 µA) |
| Amp + speaker (moderate) | 10–60 mA | — | ~2 µA (shutdown) |
| Mic | 1.4 mA (only when recording) | — | 0 (BCLK stopped) |
| SD | 1–30 mA | — | 0 (power-gated) |
| Thumbstick (2 × 10 kΩ) | 0.7 mA | — | 0 (gated) |
| Button LEDs (4 white, from 3V3 through MCP #1) | 0–17 mA (as lit) | — | 0 (off) |
| Expanders, battery divider, buck-boost Iq | <0.1 mA | — | ~20–30 µA |
| **Total at 3.3 V** | **~110–200 mA** | **~250 mA avg** | **~40–60 µA** |

- **Gaming:** a 3000 mAh cell at 90 % converter efficiency gives roughly **12–20 h**.
- **Wi-Fi on:** about **10 h**.
- **Standby:** the bare-chip figure gives months. With a bare module there are no dev-board extras (LEDs, regulator, USB-UART chip) to subtract; measure the real figure on the built board.

### Virtual pet timekeeping

The S3's internal RC slow clock drifts by several percent, which is minutes per day.

- **Phase 1:** NTP over Wi-Fi at each wake that already uses Wi-Fi, plus drift correction.
- **Phase 2:** a PCF8563 RTC (~0.25 µA, alarm output to an RTC GPIO or to the expander INT line). It keeps time with the S3 fully off and wakes it on schedule.

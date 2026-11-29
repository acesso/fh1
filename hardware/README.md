# Hardware

The FH1's hardware plan:

| File | What |
|---|---|
| `requirements.md` | Features turned into hardware requirements |
| `architecture.md` | The block diagram, buses, power tree, GPIO budget and power budget |
| `parts.md` | **The parts list**, with the checks to make on arrival |
| `bench-tests.md` | The checklist for testing each module on the bench before wiring |
| `wiring.md` | The GPIO map, the MCP23017 pins, the power rails and routing rules |
| `layout.md` | The mechanical plan: the two boards, and what goes on each face |
| `modules/` | Module notes: dimensions and pinouts |
| `open-questions.md` | Decisions, and the questions still open |

## What has arrived

The items are `parts.md`'s, under the same names. ✅ arrived · ⬜ not yet.

### Modules

| | Part | Planned | Note |
|---|---|---|---|
| ✅ | ESP32-S3 mini board, N16R8 | 2 | For the first FH1 unit. Checked over USB: S3R8 (8 MB PSRAM), 16 MB flash, everything passing at 240 MHz and 120 MHz flash and PSRAM (`modules/esp32-s3-mini.md`) |
| ⬜ | Wi-Fi/BT flex antenna, U.FL | 2 | Until it comes: the IPEX antenna that came with the S3 mini board |
| ✅ | Display, 2.8" ST7789V | 2 | In use on the FH1 board (80 MHz, inversion off) |
| ✅ | Thumbstick, PSP-style analog | 3 | The "directional controller" |
| ✅ | Buttons A/B/X/Y, TS-G010 illuminated | 3 of each colour | |
| ⬜ | Buttons L/R, PB86 | 2 per device | |
| ✅ | Buttons Start/Select/Menu, 7.8 mm tactile | 20 | The small grey buttons |
| ✅ | GPIO expanders, MCP23017 breakout | 5 | |
| ✅ | Audio, ES8311 + NS4150B module | 2 | |
| ✅ | Speaker, 36 × 25 mm 8 Ω 2 W | 5 | |
| ✅ | micro-SD breakout | 3 | Checks to make: its pull-ups, which way DET switches |
| ⬜ | LoRa radio, E28-2G4M27S + antenna | 2 | |
| ✅ | RTC, PCF8563 module | 5 | Its coin cell is still to get |
| ✅ | Motion sensor, QMI8658A | 2 | The gyroscope board |
| ✅ | Charger, mini TP4056 + protection | 5 | Checks to make: read RPROG (the charge current), find the CHRG and STDBY LED cathodes |
| ✅ | 3.3 V converter, TPS63802 buck-boost | 3 | Move its jumper to 3V3 and measure 3.30 V before connecting anything |
| ✅ | Battery holder, single 18650 | 5 | |
| ✅ | Battery, 18650 cells | 4 | Labelled 1500 mAh: measure the real capacity before planning on it |

### Power and small parts

| | Part | Planned | Note |
|---|---|---|---|
| ✅ | AO3401 P-MOSFET, SOT-23 | 50 | The bag marked "TG-102" |
| ✅ | SOT-23 to SIP3 adapters | 50 | Pins S, D, G: the drain in the middle (`modules/sot23-adapter-ao3401.md`) |
| ✅ | 1N5819 Schottky | 100 | The only diode the design needs (the power path) |
| ✅ | SS12D00 slide switch | 40 | The on/off switch |
| ✅ | Polymer capacitor 10 V 470 µF | 1 pack | |
| ✅ | Polymer capacitor 16 V 100 µF | 1 pack | |
| ✅ | BS170, 1/4 W resistors, 100 µH chokes, ceramic 104, LP5907 | stock | Shared stock with Signal-Decoder (below) |

### Board, wire and mechanics

| | Part | Planned | Note |
|---|---|---|---|
| ✅ | Double-sided perfboard, 8 × 12 cm | 10 | |
| ✅ | 2.54 mm round-pin headers, male and female | stock | Shared stock |
| ✅ | 2.54 mm right-angle male headers | stock | For the standing codec and gyro |
| ✅ | 28 AWG stranded wire | 2 boxes | The nine colours `wiring.md` maps |
| ✅ | 22 AWG solid wire | stock | |
| ✅ | M3 hex standoffs | stock | |
| ✅ | Dupont jumper kits, 10 and 15 cm | 2 | |

### Shared stock with Signal-Decoder

The FH1 counts on parts already on the bench. They are listed in Signal-Decoder's
`hardware/bridge-s3/current-hardware-setup.md` ("Components on hand"):
- BS170 (TO-92)
- LP5907MFX (SOT-23-5)
- 100 µH chokes
- ceramic 104
- 1/4 W metal-film resistors
- 2.54 mm round-pin headers
- 8 × 12 cm double-sided perfboard

Parts bought for the FH1 are in `parts.md` only.

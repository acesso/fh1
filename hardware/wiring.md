# Wiring

The pin map and the module-to-module connections. The routed wires are drawn in `layout/board-render.html` ("Main board · back · wiring" and "Second board · inner face · wiring"), on the perfboard's 30 × 42 hole grid.

## The hole grid

- **The perfboard is 30 × 42 holes**, the same type as the bridge's board. Columns run 1–30 and rows 1–42, seen from the back, with column 1 at the left. A hole is written col.row: 8.20 is column 8, row 20; ½ marks a wire running between two holes (6½.18 lies between 6.18 and 7.18).
- **The front view mirrors it:** back column *c* is front column 31 − *c*. The second board is described seen from the front (its inner face), so its columns are the front view's.
- **Every pinned part sits on these holes.** Wires run along columns and rows, or half a step between them (between two pins) where they have to pass a pin row. The top margin, above row 1, holds wire lanes, named by how far above row 1 they run (½ to 2 rows).
- **Faces:** each wire is soldered on the face where its pins' tails come out, opposite the part's body (a socketed module can only be wired from its tails). A wire that reaches a pin from the other face ends in a via: a free hole beside the pin, its bare end through it and soldered to the pin's tail.
  - **Main board:** the modules on the back face (the S3, MCP #1, the micro-SD board, the board-to-board header) are wired on the front face, under the display (drawn dashed); the display header and the controls on the front face are wired on the back face. The E28, glued flat on the back, is wired at its left pads on the back face and through short leads into holes for its right pads.
  - **Second board:** every wire of the parts on its inner face runs on the outer face (dashed); L1 and R1, on the outer face, are wired on the inner face.

## Where each part's pins sit

Main board, back view:

| Part | Columns | Rows | Notes |
|---|---|---|---|
| S3 mini board | 3–13 | 2, 3 (top) and 9, 10 (bottom) | Two columns in from the edge. Assumes its two sides are 20.32 mm (8 rows) apart: check it |
| Display header | 1 | 4–12 | 9 pins, through from the front (front column 30): GND, VCC, SCL, SDA, RST, DC, CS, BL, SDA-O (unconnected). The display overhangs the board's left edge (front view) by 2.15 mm |
| Board-to-board header, two 1 × 6 halves, pins bent 45° | 15 (data), 15–20 (power) | 4–9 (data), 3 (power) | Each half joined to the second board's by a six-wire cable. Data half: a column right of the S3, top down: DO, WS, DI, BCK, MCK, SCL, its pins leaning right; nothing soldered in column 16 beside it, no module board over columns 17–19 there. Power half: row 3, left to right: SDA, battery, INT, GND, VSYS, 3V3, its pins leaning toward the top edge |
| micro-SD header (the board turned 180°) | 8 | 12–20 | DET, DAT2, D1, D3, CMD, D0, CLK, GND, 3V top down. The board lies on the left edge below the S3 (1.2 mm gap), its card slot at the edge |
| MCP23017 #1, chip down | 11–20 | 13 (single), 19 (GPB), 20 (GPA) | Its header soldered so the pins leave the chip side: from the back you see its labels side, the square pads at the column-20 end. Single row left to right: VCC, GND, SCL, SDA, –, –, RESET, A0, A1, A2. GPB row: GPB7 … GPB0, INTB, VCC; GPA row (the edge): GPA7 … GPA0, INTA, GND |
| E28 radio, upright, glued flat | 23 (left pads), 30 (right leads) | 3–6½, 3–7 | x 59.1–74.1 mm, y 10.3–36.8 mm, the IPEX end down. Pads 1–8 down its left edge on column 23: VCC, GND, MISO, MOSI, SCK, NSS, GND, RX_EN at rows 3–6½ (1.27 mm pitch). Pads 16, 13, 12, 11 and 9 by short leads into 30.3–30.7: GND, DIO1, BUSY, NRESET, TX_EN |
| Radio bulk cap (470 µF + 100 nF) | 23, 24 | 14 | Below the E28: + 23.14 on 3V3, − 24.14 on GND |
| LED resistors (270 Ω) | Red 2, blue 4–7, yellow 7–10, green 12 | Red 30–33, blue 25, yellow 35, green 30–33 | One per lit switch, in its LED's anode line: from the anode tab (the switch's lower tab) to where the LED feed reaches it, below the switch |
| 100 µF cap (3V3) | 1 | 1, 2 | + 1.1, − 1.2. Stands on the back, wired from its tails on the front |
| Stick header | 22–25 | 23 | Through from the front: VCC, Y, X, GND (left to right, seen from the back) |
| Vias | — | — | Drawn as rings in the render (hover one for its signal) |

Second board, inner face, seen from the front:

| Part | Columns | Rows | Notes |
|---|---|---|---|
| Board-to-board header (mating half), data half | 13 | 4–9 | Top down: DO, WS, DI, BCK, MCK, SCL, each beside the codec pin of the same signal and bridged to it. A six-wire cable to the main board's data half |
| Board-to-board header (mating half), power half | 12–17 | 12 | Left to right: 3V3, VSYS, GND, INT, battery, SDA. A six-wire cable to the main board's power half |
| ES8311 + NS4150B, standing upright | 14 | 1–10 | Top down: GND, VCC, 3V3, DO, WS, DI, BCK, MCK, SCL, SDA. DO–SCL straight across from the header's data half; SDA diagonally to the power half's SDA 17.12 |
| Codec PA_EN lead hole | 15 | 7 | Beside its BCK pin |
| MCP23017 #2, chip side up | 20–29 | 3 (A side), 4 (B side), 10 (single) | Top-right corner, read off the module's underside: its A2 / VCC-GND end (the square pads) at column 29. Left to right. Row 3: A7 … A0, ITA, GND. Row 4: B7 … B0, ITB, VCC. Single row: VCC, GND, SCL, SDA, –, –, RESET, A0, A1, A2 |
| I2C pull-ups, 4.7 kΩ ×2, standing | — | — | On the inner face by the buck-boost's VOUT, as soldered: one to the board-to-board header, one to the codec's pin (not drawn yet) |
| Gyro (QMI8658A), standing | 13 | 15–22 | INT, AD0, XCL, XDA, SDA, SCL, GND, VCC top down, beside the RTC's header |
| RTC (PCF8563), lying flat | 14 | 17–22 | Header on its left short edge, top down: INT, COT, SCL, SDA, GND, VCC; the body to the right, to the edge (x 34.6–77.6 mm) |
| Charger (TP4056 + protection) | — | — | Top-left, x 0–20 mm, y 5.6–20 mm, pushed up over the top margin just under the corner spacer, its USB-C at the left edge. Short leads straight down into column 7: OUT+ 7.1, B+ 7.2, B− 7.5, OUT− 7.6; CHRG and STDBY, thin leads from the TP4056's pins 7 and 6, to 7.3 and 7.4. IN+ by a wire from its pad down into 2.1, under the module. IN− stays free (the same GND as OUT− on the module) |
| Buck-boost (TPS63802), lying sideways | 1, 10 | 8–12 | Under the charger, two pins on each pad: VIN 1.8 1.9, GND 1.11 1.12, VOUT 10.8 10.9, GND 10.11 10.12. A solder bridge down column 10 joins its right GND to the 470 µF's − 10.14 |
| Q2, Q1, Q3 (AO3401 adapters), standing, FET side up | 3–5 (G, D, S) | 15, 18, 21 | Q2 (power path) with its 1N5819 on its back, Q1 (off switch) with its 100 kΩ G–S on its back, Q3 (reverse FET). Q2's and Q1's sources joined down column 5 |
| Off slide switch | 2 | 17–19 | Glued on the left edge below the buck-boost, its pins lying flat to the right, soldered into 2.17, 2.18, 2.19: common 2.18 bridged to Q1's gate 3.18, the lower throw 2.19 to GND, 2.17 free |
| 470 µF cap (VSYS), standing | 9, 10 | 14 | + 9.14, − 10.14, just below the buck-boost's right end; its − at the foot of the GND bridge |
| Battery divider and gate resistors | 1–10 | 13–22 | Divider: 220 kΩ 10.16–8.19, its 10.16 lead bent down column 10 onto the GND bridge at 10.14; 220 kΩ 7.20–5.22 at 45°, its 5.22 lead bent onto Q3's source 5.21, B+; the tap 8.19, 8.20, 7.20 joined by an L-shaped solder bridge, the battery wire on 8.20; 100 nF across the GND one. Q2's 100 kΩ gate pull-down 1.13–4.13, its 4.13 lead bent onto 3.14 and Q2's gate 3.15. Q3's 100 kΩ gate resistor at 45° in 1.20 and 3.22, its leads bent onto the off switch's GND pin 2.19 and Q3's gate 3.21 |
| L1 and R1 buttons (PB86, on the outer face) | 3–6 and 25–28 | 27–31 | Turned so the LED row is on top: pins 7, 6 (LED −), 5 (LED +), 4 on row 27, left to right; the two pins 1 (common) on row 29; pin 3 (normally open) on the left of row 31, pin 2 on its right |
| Vias | — | — | Drawn as rings in the render |

## S3 mini board pins on the back face

The mini board lies across the top-left corner, its USB-C towards the left edge (about 5 mm in from it) and its antenna end towards the right. Position 0 is column 3 (the USB end), position 10 is column 13 (the antenna end).

| Row (board row) | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Top outer (2) | VIN | GND | 3V3 | 21 | 17 | 15 | 13 | 11 | 9 | 7 | 0 |
| Top inner (3) | VIN | GND | 3V3 | 26 ✗ | 18 | 16 | 14 | 12 | 10 | 8 | EN |
| Bottom inner (9) | 48 | 33 ✗ | 35 ✗ | 36 ✗ | 39 | 46 | 44 (RX) | 43 (TX) | 6 | 4 | 1 |
| Bottom outer (10) | 47 | 34 ✗ | 37 ✗ | 38 | 40 | 41 | 42 | 45 | 5 | 2 | 3 |

✗ = used by the in-package PSRAM (GPIO26, 33–37): leave unconnected. Rows 4–8 under the board are free holes: on the front face they carry the I2S lanes, on the back face the display's SCK and MOSI and the 3V3 and GND lanes to the radio's side.

## GPIO map

The map follows the geometry. Every wire from the S3 starts on the front face, at its pin's tail.
- **The display's SCK and MOSI are on SPI2's IO_MUX pins** (GPIO12, GPIO11), the only pins that carry SPI past 40 MHz (`architecture.md`, open question 22). They go through to the back face right under the S3, at holes 10.4 and 10.5, and reach the display header from behind.
- **Top inner row:** the I2S pins drop into the free rows 4–8 under the S3 and run straight right onto the header's data half: no crossings.
- **Top outer row:** the radio's SPI goes through to the back face one hole up (row 1) and runs over the back's top margin to the E28's left pads, its four lanes nested (MISO, MOSI, SCK and NSS take the S3's pins in the pads' order). DIO1 and BUSY run over the front's top margin to the E28's right leads.
- **Bottom left pins:** the display's RES, DC, CS and backlight reach vias in column 2, one row above each display pin. The micro-SD's three lines drop straight down either side of its header.
- **Bottom right pins:** SCL steps right onto the data half's foot, and SDA drops to MCP #1's single row. SDA, the interrupt and the battery reading go up half-columns 15½, 16½ and 17½ right of the data half to the power half on row 3. The interrupt also drops into MCP #1's middle. The stick's lines go through to the back face at row 12.

| GPIO | Signal | To | Route |
|---|---|---|---|
| 12 | Display SCK (IO_MUX FSPICLK) | display SCL | Through at 10.4; back face under the S3 to the header |
| 11 | Display MOSI (IO_MUX FSPID) | display SDA | Through at 10.5; back face under the S3 to the header |
| 48 | Display RES | display RES | Via 2.8 |
| 47 | Display DC | display DC | Via 2.9 |
| 38 | Display CS | display CS | Half-row 10½ to via 2.10. Through the GPIO matrix: chip select is not the speed limit |
| 40 | Display backlight PWM | display BLK | Row 11 to via 2.11 |
| 8 | I2S data out (DAC) | codec DO | Down to row 4, straight right onto the header's data half 15.4. The module's DI/DO labels are the MCU's side: its DO is the DAC's input |
| 10 | I2S WS | codec WS | Row 5, to 15.5 |
| 14 | I2S data in (ADC/mic) | codec DI | Row 6, to 15.6. The module's DI is the codec's ADC output |
| 16 | I2S BCK | codec BCK | Row 7, to 15.7 |
| 18 | Codec MCK (unused: held low) | codec MCK | Row 8, to 15.8. The codec clocks itself from BCK; the wire, held low, shields SCL from BCK in the cable |
| 1 | I2C SCL | the header, MCP #1 | Row 9 onto the data half's foot 15.9; MCP #1's SCL down half-column 12½ |
| 3 | I2C SDA | the header, MCP #1 | Diagonally to 14.11, then up half-column 15½ beside the data half to the header 15.3; MCP #1's SDA straight down column 14. Strapping pin, held high by the I2C pull-up: harmless with the default eFuse |
| 39 | SD D0 | SD D0 | Hand-wired |
| 41 | SD CMD | SD CMD | Hand-wired |
| 42 | SD DAT2 | SD DAT2 | Hand-wired |
| 43 | SD D1 | SD D1 | UART0 TX: the console runs on the USB port. Hand-wired |
| 44 | SD D3 | SD D3 | UART0 RX. Hand-wired |
| 45 | SD CLK | SD CLK | Strapping pin: fine for CLK, which has no pull-up. Hand-wired |
| 6 | Expander INT (shared) | MCP #1 INTB, the header (MCP #2 INTB) | RTC GPIO (deep-sleep wake). Down half-column 10½ into MCP #1's middle, along row 17 to INTB 19.19; up half-column 16½, between MCP #1's single-row pins, and on up half-column 17½ to the header 17.3 |
| 4 | Battery voltage | the header (the divider on the second board) | ADC1. Down half-column 11½, along row 15, up half-column 15½ and on up half-column 16½ to the header 16.3 |
| 2 | Stick X | stick X | ADC1. Through at 12.12; on the back along row 12 above MCP #1, down half-column 21½ past its right end to the stick header |
| 5 | Stick Y | stick Y | ADC1. Through at 11.12; on the back along half-row 12½, down column 21 to the stick header |
| 0 | Spare (strapping): the S3 mini's BOOT button | | Not wired out. The firmware reads it as Menu too, so the board's own BOOT button works as Menu |
| 21 | E28 MISO | pad 3 | Through at 6.1; the back's top margin (2 rows above row 1), down half-column 22½ |
| 17 | E28 MOSI | pad 4 | Through at 7.1; the top margin 1½ rows above row 1, half-column 22 |
| 15 | E28 SCK | pad 5 | Through at 8.1; the top margin 1 row above row 1, half-column 21½. SPI3 (camera coprocessor later), 4–8 MHz |
| 13 | E28 NSS | pad 6 | Through at 9.1; the top margin ½ row above row 1, column 21 |
| 9 | E28 DIO1 | pad 13's lead hole 30.4 | Front top margin, 1 row above row 1, down column 29. RTC GPIO: a packet can wake the S3 |
| 7 | E28 BUSY | pad 12's lead hole 30.5 | Front top margin, ½ row above row 1, down half-column 28½ |
| 46 | Spare (strapping) | | Never with a pull-up at boot: held high it blocks download mode |

## MCP23017 pin allocation

Each expander serves the parts on its own board.
- **MCP #1 (main board, chip down, its GPB and GPA rows facing the buttons below)** takes the buttons, their LEDs, the SD card detect, the stick's power and the radio's control lines. It lies chip down: its header is soldered so the pins leave the chip side, and from the back you see its labels side (the square pads, A2 and GND, at the column-20 end). Read as MCP #2 is, that puts every line on the hole drawn for it. Its pin tails are on the front, so every wire reaches it through a via: GPA (row 20, the module's edge row, 0.6 mm past the display's edge) through a via right below each pin, the wires coming up from the buttons on the back, each via's bare end bent onto the pin's tail; GPB (row 19) through a via right above each pin, inside MCP #1's footprint, reached on the back from the gap left of it (blue, the card detect, RX_EN) or from its right end (the stick's power, TX_EN, NRESET).
- **MCP #2 (second board)** takes the charger's status, the gyro's and the RTC's interrupts, the amp enable and the L1 and R1 buttons. Only I2C, its interrupt, 3V3 and GND cross over.
- **Power:** each module joins its two VCC pins and its two GND pins on its own board. MCP #1 is fed at its double rows' right end only (VCC 20.19, GND 20.20). MCP #2 is fed at its single row's VCC 20.10 and its A side's GND 29.3; its single row's VCC and GND also take the gyro's and the RTC's lanes.
- **Addresses:** MCP #2's A0–A2 are free (pulled low on the module): 0x20. MCP #1 takes 0x21: its A0 18.13 is tied to 3V3 on the front, along half-row 13½ to the 3V3 lane on half-column 20½. If the module pulls A0 low through its resistor array, that tie draws about 0.33 mA: lift that resistor.
- GPA7 and GPB7 are output-only.

| Pin | MCP #1 (0x21) | MCP #2 (0x20) |
|---|---|---|
| GPA0 | spare | R1 button |
| GPA1 | spare | R1 LED anode, out |
| GPA2 | Start | L1 button |
| GPA3 | Menu button | L1 LED anode, out |
| GPA4 | Yellow LED anode, out | Charger CHRG |
| GPA5 | Yellow button | Charger STDBY |
| GPA6 | Red button | spare |
| GPA7 (out) | Red LED anode | spare (output only) |
| GPB0 | spare | spare |
| GPB1 | Stick power (VCC), out | RTC INT |
| GPB2 | Select | spare |
| GPB3 | Green button | spare |
| GPB4 | Blue LED anode, out | Gyro INT |
| GPB5 | SD card detect | Amp enable (PA_EN), out |
| GPB6 | Blue button | spare |
| GPB7 (out) | Green LED anode | spare (output only) |
| Interrupt | INTB → GPIO6 | INTB → GPIO6 (through the header) |

- **Inputs:** the internal pull-ups are on, and the switches and open-drain status lines pull to GND. MCP #1's spare pins are set as inputs too, so a switch soldered to one is safe before the firmware knows it.
- **LED outputs:** each face LED has its anode on its MCP #1 pin and a resistor from its cathode to GND (the switch's own GND leg is beside it): the pin sources it from 3V3, high = lit. The four LEDs are the same white part, the colour comes from the cap, and each takes 270 Ω (green's cap looks a little dimmer). MCP #2 sources L1's LED (GPA3) and R1's (GPA1) the same way, high = lit, each through its own resistor to GND. The firmware's `!ledhi` sets which face LEDs are lit by a high pin (one wired the other way, cathode on the pin and its resistor to VSYS, is lit by a low one), until the next boot. The built-in controls' window (Inputs and outputs) has **Test lights**: each light alone, then all. At start, once the lights are up, they run a short sequence: blue, red, yellow, green one at a time, four rounds, L1 and R1 taking turns with them (L1 first), 200 ms a step; then all six blink three times. No dimming: every LED is on or off.
- **The radio's lines:** NRESET rests high, RX_EN and TX_EN low; never both high. Switching them through the expander takes about 0.1 ms, fine for packet radio.
- **Lit switches:** each is turned so its LED's cathode tab is at the top (toward MCP #1) and the anode tab at the bottom. Its signal is on a top leg and GND on the diagonally opposite bottom leg: on a 4-leg tactile switch the diagonal pair is always across the switch, whichever way its internal pairs run. Back view: red signal 1.27, GND 4.29; Blue 9.22, 6.24; Yellow 9.32, 6.34; Green 11.27, 14.29. Cathode tabs: red 3.26, blue 8.21, yellow 8.31, green 13.26; anode tabs: red 2.30, blue 7.25, yellow 7.35, green 12.30.
- **Menu:** its signal on the lower right leg 17.24 to MCP #1 GPA3, GND on the diagonally opposite upper left leg 14.22. The S3 mini's own BOOT button (GPIO0, not wired out) also works as Menu.

## Board-to-board header (2 × 6, in two halves)

- **A wire cable on 45° pin headers:** each half on the main board is a 1 × 6 pin header with its pins bent 45°, joined to the second board's half by a six-wire cable, so the halves need not line up.
- **Power half:** main board row 3, columns 15–20, its pins leaning toward the top edge; second board row 12, columns 12–17.
- **Data half:** main board column 15, rows 4–9, its pins leaning right, toward the second board's half; second board column 13, rows 4–9. Keep-out for the leaning plugs: nothing soldered in the main board's column 16, rows 4–9, and no module board over its columns 17–19 there.

| Main board | Data half (column 15) | Power half (row 3) |
|---|---|---|
| row 4 / column 15 | DO (GPIO8 → codec) | SDA (GPIO3) |
| row 5 / column 16 | WS (GPIO10) | Battery (GPIO4) |
| row 6 / column 17 | DI (codec → GPIO14) | INT (GPIO6, MCP #2's INTB) |
| row 7 / column 18 | BCK (GPIO16) | GND |
| row 8 / column 19 | MCK (GPIO18) | VSYS (not connected on the main board) |
| row 9 / column 20 | SCL (GPIO1) | 3V3 (from the second board) |

- **Main board:** each I2S lane comes straight across from its row under the S3 onto the data half; SCL steps across from the S3's bottom pin. SDA, the battery and INT come up beside the data half, GND through a via at 18.4, 3V3 from the lane on column 21. The VSYS pin stays in the header, unconnected: nothing on the main board needs VSYS.
- **Second board:** the codec stands as a column right beside the data half, each data pin bridged to the codec pin of the same signal. The codec's SDA goes diagonally to the power half's SDA 17.12.

## Main board wiring

Below the display (row 20 down) every wire runs on the back: the buttons, the stick and the front of the case sit on the front face there. The only front-face metal there is the via bridges under MCP #1's GPB row.

- **Power from the header (front face):** 3V3 comes from the header 20.3 onto the lane on column 21, up it to a via at 23.2, the E28's VCC pad on the back, and down it to 21.7, where a via takes it on the back round the data half's foot (half-row 10½, down half-column 17½, clear of column 16), up column 14 and along half-row 6½ under the S3, to a via at 5.6 and the S3's 3V3; down half-column 20½ to MCP #1's VCC 20.19, with a branch along row 13 to the radio's 470 µF and MCP #1's A0 tie along half-row 13½. GND goes through a via at 18.4 onto the back GND lane from the E28's GND to the S3's, which runs down column 17 and along row 10 round the data half's foot.
- **3V3 on the left:** the 100 µF's 3V3 to the S3's; from the display's 3V3 via at 2.5 down half-column 1½, and along half-row 19½ to the micro-SD's 3V.
- **GND:** the S3's GND up into the top margin, ½ row above row 1, and onto the top of the GND trunk (front, half-column 6½); the trunk's foot, the junction at 6.12, up from the micro-SD's GND (column 7). The radio cap's GND runs on the front to MCP #1's GND, and on along row 18 to a via at 24.19. On the back: from that via to the stick's GND, and round to the right edge, down it (column 28) and along half-row 35½ to the Start, Select, Menu, green, yellow and red switches' GND legs; blue's GND leg under the micro-SD board's edge to a via beside the SD's GND pin 7.19.
- **The radio's GND:** pad 7 on the back down column 16, round the data half's foot (half-row 9½), up half-column 14½ and along row 6 under the S3, to a via at 6.6 on the GND trunk. The module joins its four GND pads; pad 16's lead hole is only a mechanical anchor.
- **The radio's control lines:** RX_EN from pad 8 on the back, down column 18 and below the 3V3 lane round the data half's foot (row 11), down column 10 left of MCP #1 and along row 17 to a via at 15.18 and GPB3. TX_EN and NRESET from their lead holes through vias at 30.8 and 30.9, down the right edge and along rows 17 and 17½ below the 470 µF, to vias at 17.18 and 18.18: GPB1 and GPB0.
- **The card detect:** from the SD header's top pin to MCP #1's GPB5, hand-wired. High with a card in, low with the slot empty.
- **The buttons and LEDs:** hand-wired to the MCP #1 pins in the table above. The drawing shows only blue's switch line (up the gap left of MCP #1 to GPB6); the other switch lines and the LED lines are not drawn. MCP #1's free pins (GPA1, GPA0, GPB0) are ringed.
- **The LED resistors:** each LED's 270 Ω from its cathode to GND, next to its switch (not drawn).
- **The stick:** its power from GPB1, hand-wired (not drawn); its X and Y down past MCP #1's right end. As mounted the module is turned a quarter: its X pin (GPIO2) reads the device's up/down and its Y pin (GPIO5) left/right, both rising towards up and left; the firmware swaps and reverses them (`!stick` shows the reading, and through the stick filter).

## Second board wiring

Each wire is soldered on the face where its pin's tail comes out, opposite the part's body: the parts here sit on the inner face, so their wires run on the outer face. L1 and R1 sit on the outer face, so theirs run on the inner face. A wire that reaches a pin from the other face ends in a via: a free hole beside the pin, its bare end through it and soldered to the pin's tail.

Tall parts stand only where the main board opposite is low: the gap is 25 mm. The codec (~19.5 mm, upright) faces the free strip right of the S3, ~6 mm clear of it, and the main board's data half 3 mm away; MCP #2 (~10 mm) faces the S3 (12 mm). The gyro (~18.5 mm, upright) faces MCP #1 (12–14 mm): over the gap together, open question 26. The RTC (lying flat) faces MCP #1 and the micro-SD board.

- **Codec (ES8311 + NS4150B), standing upright** as a column, column 14, rows 1–10, its pins top down: GND, VCC, 3V3, DO, WS, DI, BCK, MCK, SCL, SDA. DO–SCL are bridged straight across to the header's data half (column 13). SDA goes diagonally to the power half's SDA 17.12, and down half-column 14½, right of the gyro INT's via, then half-column 13½ between the gyro and the RTC, to the gyro's SDA. SCL runs along row 9 to 21.9 and drops onto MCP #2's SCL 22.10. 3V3 runs along row 3 to a via at 18.3 (on to MCP #2's VCC), and from 13.3 on the inner face round to 11.8 beside the buck-boost's VOUT, which goes on diagonally to the header's 3V3 12.12. VCC (VSYS, for the amplifier) comes up column 12 from the header's VSYS 13.12. GND, from 13.1 on the inner face, goes diagonally to 8.6 and through 8.7 onto the charger's OUT− 7.6. PA_EN: a thin lead from its pad by R8 to hole 15.7, then along row 7 and up to MCP #2's B5. The mic on its lead; the speaker plugs into SPK.
- **MCP #2, chip side up,** in the top-right corner, its pins read off the module's underside: the A2 / VCC-GND end (the square pads) at column 29. Row 3, the A side: A7 … A0, ITA, GND (columns 20–29); row 4, the B side: B7 … B0, ITB, VCC; single row 10: VCC, GND, SCL, SDA, –, –, RESET, A0, A1, A2. The module joins its VCC pins and its GND pins (if they don't beep pin to pin, reflow them on the module). **3V3:** from the codec's 3V3 along row 3 to a via at 18.3, down column 18 on the inner face and round 19.9 to a via at 19.10, onto VCC 20.10. **GND:** from the codec's GND 14.1 along row 2 to a via at 19.2, along row 2 on the inner face just above the module to a via at 29.2, onto GND 29.3. **SCL:** the codec's lane along row 9, down onto 22.10. **SDA:** a jumper lifted off the board, from the codec's SDA tail 14.10 straight to SDA 23.10; with the gyro and the RTC fitted it only closes a loop on the same signal. A0–A2 free: address 0x20. RESET free, held high on the module. **INT:** ITB (mirrored) takes the header's INT: through a via at 15.11 above the header, along row 11 and up half-column 19½ on the inner face to a via at 21.5, then on the outer face along row 6 to ITB 28.4, over R's line. CHRG and STDBY come from the charger's right edge over the codec's top end, along the top margin, CHRG to A4 23.3, STDBY to A5 22.3. **The bus's pull-ups:** two 4.7 kΩ, standing on the inner face by the buck-boost's VOUT, one to the board-to-board header and one to the codec's pin, as soldered. With the gyro's 4.7 kΩ, about 2.35 kΩ on each line. Without them only the S3's internal pull-ups hold the bus, too weak beside the I2S clocks in the data cable.
- **RTC, lying flat** above the speaker, its header on its left short edge (column 14, rows 17–22, top down: INT, COT, SCL, SDA, GND, VCC), the body to the right, to the board's edge. Its lanes run on the outer face under its body: SCL along row 19 and up column 18 onto the codec's SCL lane at 18.9; GND along row 21 (on to R's GND via 27.21), and from 21.21 up column 21 to MCP #2's GND 21.10; VCC along row 22 and up column 20, over the GND lane, to MCP #2's VCC 20.10. SDA needs no lane: the gyro's SDA joins it to the codec's. INT through a via at 15.17, along row 17 under its body and up the right edge on the inner face, to a via at 26.5 and B1 26.4.
- **Gyro, standing** beside the RTC's header: its pins on column 13, rows 15–22 (INT, AD0, XCL, XDA, SDA, SCL, GND, VCC top down), its GND and VCC level with the RTC's and joined straight across. SDA diagonally to the RTC's SDA. SCL through a via at 12.20, on the inner face under both headers' feet, to a via at 15.19 on the RTC's SCL lane. INT through a via at 14.15, the hole on its right, on the inner face along half-row 14½ below the header and up half-column 20½ under MCP #2, to a via at 23.5 and B4 23.4. AD0 is left free: the module holds it high (address 0x6B).
- **The battery reading:** from the header 16.12 through a via at 16.13, on the inner face along row 13, down half-column 11½ and along row 20 to the divider's tap, the solder blob on 8.20.
- **GND:** the header's GND 14.12 through 14.11 on the inner face to the buck-boost's GND 10.11; the codec's GND to the charger's OUT− 7.6; the charger's IN− and OUT− are one net on the charger board. Still to solder: OUT− 7.6 down column 7 to the buck-boost's GND 10.11, the return for everything the charger feeds. Q2's pull-down and the off switch's GND pin 2.19 down column 1 to the buck-boost's GND 1.12; Q3's gate resistor ends on 2.19. MCP #2's, the gyro's and the RTC's GND (the lane along row 21, up column 21 to MCP #2's 21.10) reach the power GND through MCP #2: its other GND pin 29.3 goes through vias at 29.2 and 19.2 and along row 2 to the codec's GND 14.1. R's GND pin 28.29 goes on the inner face to a via at 27.21 on that lane; L's GND pin 3.29 up half-column 2½ and column 1 to 1.20, Q3's gate resistor lead on the off switch's GND pin. Each button has one GND pin wired; nothing on the board's GND runs through a button.
- **The power group:** USB 5 V from the IN+ wire's hole 2.1 up column 3 to the bridge on Q2's gate; the charger's OUT+ along half-column 3½ to Q2's drain; Q2's source and Q1's source join down column 5 (the power path); Q1's drain is VSYS, down column 2 to the buck-boost's VIN 1.9; the 470 µF's + is fed from the other VIN pin 1.8 by a wire lying flat on the board under the buck-boost, on the parts' face (1.7 to 8.14), and goes on along row 14 to the header's VSYS 13.12; the slide switch pulls Q1's gate to GND (on); B+ down column 6 to Q3's source, where the divider's top resistor is soldered; Q3 between the holder's red lead and B+. The holder's black lead goes up the left edge and across between the charger and the buck-boost to B−.
- **L1 and R1:** hand-wired to MCP #2 (not drawn): L1's pin 3 (3.31) to A2, R1's pin 3 (25.31) to A0. Seen from the back, where they are soldered, L1 is on the right. L1's GND (pin 1 3.29) to the power group's GND; R1's (pin 1 28.29) up half-column 27½, between its LED pins, to the GND via at 27.21 on the lane under the RTC.
- **L1's and R1's LEDs** (red, in the caps): each anode (pin 5) on its own MCP #2 pin, L1's on A3 and R1's on A1, the cathode (pin 6) through its own resistor to GND; high = lit, hand-wired (not drawn). Check the LED's pins with the meter's diode test first: red probe on pin 5, black on pin 6, and it glows.
- **Antennas:** placed wherever they fit at assembly. The Wi-Fi one's U.FL cable runs from the S3's IPEX socket (main board back); the LoRa one's pigtail from the E28's IPEX socket at its lower end. Cables, not board wires.

## Power

| Rail | From | To |
|---|---|---|
| USB 5 V | the charger board's USB-C (charging port) | charger IN+, Q2's gate (the power path's USB detect, 100 kΩ to GND) |
| VSYS | Q1's drain (after the off switch), second board | buck-boost VIN, the 470 µF, the codec's amplifier (through the second board's header pin 13.12). Not on the main board: its header pin is unconnected |
| 3V3 | buck-boost VOUT, second board | the board-to-board header → S3 mini 3V3, display VCC, SD 3V, MCP #1, the E28 and its 470 µF; on the second board the codec, MCP #2, the gyro and the RTC; stick VCC (through MCP #1 GPB1); the button LEDs (through their MCP #1 pins) |
| GND | the buck-boost's GND pads | everything; on the main board the GND trunk down half-column 6½ and the junction at 6.12, the switches' GND legs on the back face |

Without the second board, the main board runs from the S3's USB-C through the S3 board's own regulator (bench bring-up).

## Wire

The two 28 AWG boxes give nine colours: white, red, grey, orange, purple, black, yellow, blue, green.

| Use | Wire | Colour |
|---|---|---|
| Display SPI | 28 AWG | blue |
| I2S and MCK | 28 AWG | purple |
| I2C | 28 AWG | yellow |
| micro-SD | 28 AWG | green |
| Radio SPI and control | 28 AWG | green, marked with tape |
| Expander INT, Menu | 28 AWG | orange |
| Analog (stick, battery) | 28 AWG | grey |
| LED PWM, button LEDs | 28 AWG | red (thin, so it can't be mistaken for the 22 AWG 3V3 red) |
| Button lines to the expanders | 28 AWG | white |
| Signal grounds that need a thin wire | 28 AWG | black |
| 3V3 | 22 AWG solid (in stock) | red |
| VSYS, the power path, battery + | 22 AWG solid (in stock) | white (drawn orange and brown in the render, so it isn't confused with the buttons' white) |
| 5 V (USB: the charger's IN+, Q2's gate) | 22 AWG solid, marked with purple tape | purple |
| GND | 22 AWG solid (in stock) | black |

The render colours every wire by its signal (its key lists them): solid on the face shown, dashed on the other face, dotted for a flying lead. On the two wiring views, a click on a part (even under its wires) lights it, a second click lights its wires (through vias), a third goes back; a click on a wire lights that wire. While lit, its pins (or the wire's ends on holes) carry cyan rings: a click on one draws |–n–| lines giving the number of holes between that pin and the nearest other part (or the board's edge) on each side. Resistors are drawn to size with their five colour bands (1 % metal film: three digits, the multiplier, brown for 1 %): a ¼ W body covers 2 holes, so one takes 1 × 4 holes in line or 1 × 3 on a diagonal, its leads in the end holes.


## Routing rules

- **Faces:** see "The hole grid". A wire passes between pins (half a step), never through another part's hole or pad.
- **Crossings:** insulated wire may cross insulated wire, at right angles, never at another wire's end or bend. As routed: 1 on the main board's front face (the display's backlight and the GND trunk) and none drawn on its back; 3 on the second board's outer face (the charger's OUT+ over Q2's pull-down lead, VSYS over the divider's GND lead, the RTC's VCC lane over its GND lane) and none drawn on its inner face (L1's and R1's lines are hand-wired). The render's hover tips name each one.
- **Lanes:** parallel wires keep at least half a step (1.27 mm) apart. The 28 AWG wire is about 0.9 mm across.
- **Grouping:** each bus leaves the S3 as a ribbon of parallel wires: the display to the left, I2S down onto the header, the radio up over the top margin, the rest down between the bottom pins.
- **Height:** where parts on the two boards face each other, their heights add up to less than the 25 mm gap (see "Second board wiring").

### What runs where on the main board

- **Front face (under the display only):** everything from the S3, MCP #1, the micro-SD board, the board-to-board header: the I2S, I2C, interrupt, battery, SD, DIO1, BUSY and display lines, the power (3V3, GND), and the hops from MCP #1's vias to its pins.
- **Back face (between the modules, and everything below the display):** the display's SCK and MOSI (under the S3), the radio's SPI over the top margin and its left pads, 3V3 and the radio's GND under the S3 (round the data half's foot), the stick's lines, the card detect, the radio's control lines, GND, and the button, Menu and LED lines (with the LED resistors) to MCP #1.
- **Hand-placed:** the S3's fan-out (the display vias in column 2, the I2S, I2C, interrupt, battery and SD lanes), the radio's SPI, DIO1, BUSY and control lines, the power from the header, the stick's X and Y, the GND trunks, and blue's line. The router placed the rest.

### Modules soldered without sockets

The S3 and the display can be soldered straight onto pin headers instead of sockets. The header's plastic strip leaves a gap of about 2.5 mm between the module and the perfboard.
- **Under the S3 (back face):** the display's SCK and MOSI and the 3V3 and GND lanes run there, side by side with no crossings, so single wires fit the gap.
- **Under the display (front face):** a few crossings. Two 28 AWG wires stacked are about 1.8 mm, still inside the gap.

### The S3's USB-C and the display's header pins

- **The problem:** a USB-C plug in the S3's socket lies over the display header's pins. The display's pins come through the main board on the back at column 1, rows 4–12, and the plug's moulding covers about rows 4–8 (five of them).
- **With the S3 on a 2.54 mm header** (2.5 mm plastic), the socket's centre sits about 5.7 mm above the board, and a typical plug moulding (about 6.5 mm thick) bottoms out about 2.4 mm above it.
  - **Trim the display's pins flush on the back,** to about 1 mm with the solder, and it clears.
  - **Untrimmed pins (2–3 mm) would hit the plug.**
- **With the S3 on a socket** (about 8 mm), there is plenty of room either way.
- **The charging port** (the charger board's USB-C) is on the second board, clear of all this.


## Still to check against the real parts

- The S3's row spacing, the lit switches' LED pins, the charger's pads (read off its photo: OUT−, B−, B+, OUT+ down the inner edge, IN+ by the USB-C) and its chip's CHRG and STDBY pins (7 and 6).
- The codec's PA_EN pad position (its lead goes to hole 16.7) and its board's width: its right end (front view) is about 2.4 mm clear of the S3's antenna end, opposite. Dry-fit the two boards.
- The E28's pad 1: VCC, next to pad 16 at the end away from the antenna (check with a meter before wiring).
- Each MCP23017 module's two VCC pins and two GND pins are joined on the module (check with a meter, pin to pin: a pin without solder on the module breaks the join).

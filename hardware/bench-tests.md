# Bench tests

Each module checked on its own before it goes on the perfboard. Tick as you go; write readings after the →.

**Tools:** multimeter, the LED tester (step 0), the 18650 cells and the charger, Dupont wires, a spare ESP32-S3 board running the FH1 firmware for the I2C modules (I2C on
**SDA GPIO3, SCL GPIO13**, 3V3 and GND from its header). Unplug the board's USB before moving any wire.

**Power without a bench supply:** the charger's OUT+/OUT− (a cell behind its protection) is the supply for steps 2–4.
Bench only, never in the device. The charger's protection cuts a dead short. Before a module's first power-on, check
its input isn't shorted (VIN to GND, unpowered: no beep) and the polarity (the LED tester lights on OUT with red on
the lead going to VIN). A 10 Ω in series with OUT+ for that first power-on is optional extra safety: it limits a
reversed or half-shorted module to a few hundred mA, below what trips the protection.

## 0. Setup

**The LED tester:** an LED with a 1 kΩ resistor in series, on two Dupont leads (red on the anode side). It lights
from 3 V to 5 V (about 1–3 mA), so it shows at a glance whether a rail is live, which pad is + (it lights only one
way round), and serves as a small load. Any red or green 3–5 mm LED will do; without one, the spare red TS-G010
(its LED tabs; the third switch is a spare).

- [x] LED tester built: lit across a cell (red lead on +), dark reversed → OK
- [ ] A `hw` dev command in that board's firmware (I2C scan, chip IDs, MCP pin toggle)
- [ ] `hw scan` with nothing on the bus → empty

## 1. Cells and charger (TP4056 + protection)

- [x] Each cell's voltage → 4.19 V (full; 3.7 V on the label is the nominal voltage)
- [x] Charger pads read: IN+/IN−, B+/B−, OUT+/OUT− → IN−, B−, OUT− beep together; OUT+ = B+
- [x] Charge current: the resistor on the TP4056's pin 2 (PROG) sets it, I ≈ 1200 / R → 102 (1 kΩ): **1.2 A**
- [ ] Later, before the final build: lower it. Snip the 102 off (its pads aren't needed), then a ¼ W resistor from the PROG side (beep: the pad or
      pin 2) to the big GND pad, leg as the wire, sleeved. 2.2 kΩ ≈ 550 mA, 1.5 kΩ ≈ 800 mA → … kΩ
- [ ] Later, after that: unpowered, pin 2 to GND reads the new value, and pin 2 does not beep to pin 3 → … kΩ
- [x] USB-C in, no cell: green on, red blinking faintly (no battery); IN 5.08 V; OUT 5.18 V (not meaningful without a cell)
- [x] USB-C in, a full cell: green on, red off (done). A cell under 4.1 V would show red until full → confirmed
- [x] Pads: B+ and OUT+ are one path; B− and OUT− beep as one path with a cell on (the protector's FETs are on)
- [x] Short test: a cell on, no USB, LED tester on OUT. OUT+ to OUT− shorted: the tester goes dark; short removed: it
      lights again by itself, no USB needed → **protected**, recovers on its own
- [ ] Optional: the 6-pin chip's marking → …

**Status taps** (CHRG and STDBY, for MCP #1 GPB1/GPB2). Pin 1 has the dot; 6 and 7 are the middle pins of the
opposite row. Swapping the two is harmless (fixed in firmware); touching pin 5 (BAT) or 8 (CE, 5 V) is not.

- [ ] Beep: red LED's inner pad to pin 7 (CHRG), green LED's inner pad to pin 6 (STDBY)
- [ ] Thin wires soldered to pins 7 and 6, taped down near the edge
- [ ] Beep: no bridge from 6 to 5, or from 7 to 8
- [ ] USB in, a cell on: the lit LED's tap reads ≈ 0 V, the other high (up to 5 V with nothing attached) → CHRG … STDBY …
- [ ] A half-empty cell: the readings swap as red goes out and green comes on
- [ ] Optional, with a USB meter: mAh into a cell charged from 3.0 V → … mAh (its real capacity)

## 2. TPS63802 buck-boost (from the charger's OUT)

- [x] Jumper moved from 5V to **3V3**, unpowered; exactly one voltage jumper bridged (never none: the output could run away)
- [x] PS jumper, unpowered: no pad beeps to GND, so bridging doesn't simply ground MODE
- [x] VIN from OUT, no load: VOUT → 3.31–3.32 V
- [x] Powered, PS open: PS pads to GND → 4.16 V (VIN) / 0 V (MODE, held low). Bridging would tie MODE to VIN (forced
      PWM), so **PS stays open**: power-save
- [x] VOUT steady with the LED tester as load: USB + full cell (green), USB only (red blinking), cell only → OK
- [ ] Later, with the S3 board as the load: VOUT holds while Wi-Fi transmits → … V
- [ ] VOUT on a low cell (under 3.4 V, when you have one) → … V

## 3. AO3401 FETs and 1N5819 (from the charger's OUT)

- [x] Adapter pinout from the silkscreen: pins 2, 3, 1 = **S, D, G** (front facing you, pins down); drain in the
      middle (`modules/sot23-adapter-ao3401.md`)
- [ ] One AO3401 on its adapter, diode test red on D, black on S: the body diode (~0.6 V); reversed: open
- [ ] S on OUT+, the LED tester from D to GND. Gate to GND: lit; gate to S: dark
- [ ] 1N5819 between OUT+ and the two 68 Ω (≈ 100 mA): forward drop → … V

## 4. TS-G010 lit buttons (one first)

- [ ] Diode mode across the two tab pins: LED lights, polarity noted → anode = …
- [ ] Switch legs: closed only when pressed, the diagonal pair
- [ ] LED from OUT+ through 270 Ω: current → … mA, brightness OK
- [ ] Then the other colours, one each

## 5. MCP23017 ×2

- [ ] Meter the resistors: array (A0–A2, RESET?), `103`, `101` → …
- [ ] #1 on the bus: `hw scan` → 0x20
- [ ] #2: A0 to VCC (array resistor lifted if it pulls A0 down) → 0x21
- [ ] Both on the bus together → 0x20 and 0x21
- [ ] `hw mcp` toggles each pin: meter or LED follows → all OK / …
- [ ] A lit button on MCP #1 (switch on GPA, LED cathode on GPB): press lights it

## 6. RTC PCF8563

- [ ] Coin cell size → …
- [ ] On the bus → 0x51
- [ ] Time set, power off 1 min with the coin cell in, still counting

## 7. Gyro QMI8658A

- [ ] Chip marking: **8658A** or C → …
- [ ] Power LED removed
- [ ] On the bus → 0x6A (AD0 low)
- [ ] `hw imu`: chip ID, and gravity on one axis when tilted

## 8. ES8311 + NS4150B codec

- [ ] Silkscreen: DI/DO direction noted → …
- [ ] On the bus → 0x18, chip ID reads
- [ ] R8 / PA_EN point found (lift only once it's confirmed) → …
- [ ] Speaker plug mates with SPK

## 9. Other modules (meter only)

- [ ] Thumbstick: 3.3 V across, X and Y wipers sweep 0–3.3 V, centre ≈ 1.65 V → X … Y …
- [ ] micro-SD: pull-ups 10–47 kΩ to 3V on CMD/D0–D3 → …; DET closes to GND with a card in? → …
- [ ] PB86 (when it arrives): pin 3 normally open, closes when pressed

## 10. I2C bus pull-ups

- [ ] Every module on the bus together: SDA to 3V3 and SCL to 3V3, powered off → … kΩ (aim 2.2–4.7 kΩ)
- [ ] Extras removed until it's in range

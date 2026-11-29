---
component: MCP23017 breakout module, 26 × 21 mm (MCP23017-E/SS, SSOP-28, pre-soldered), board marked "280"
image: mcp23017-module-dimensions.png (top, with dimensions), mcp23017-module-pinout.png (pin labels; cropped from the seller's images)
role: the two GPIO expanders (0x20 and 0x21)
status: read off the seller's photos
---

# MCP23017 module (26 × 21 mm)

## Read from the images
- **Size:** 26 × 21 mm.
- **Chip:** an MCP23017-E/SS (SSOP-28) already soldered. It is the I2C part; the "SO/CS/SI/SCK" labels are for the SPI twin, the MCP23S17.
- **Parts:**
  - A 4 × 10 kΩ resistor array (`103`).
  - Two single resistors (`103` and `101`).
  - One capacitor.
- **Holes:** 30 at 2.54 mm, in three rows of 10.
  - **Single row** (one long edge): **A2, A1, A0, RESET, NC/SO, NC/CS, SDA/SI, SCL/SCK, GND, VCC**.
  - **Double row** (the other long edge): the two halves of each label. Read off the module's underside (the labels side, photographed 2026-11-23): each label's first half is the hole next to the label, its second half the hole at the board's edge.

| Double-row label | Hole next to the label | Hole at the edge |
|---|---|---|
| VCC/GND | VCC | GND (square pad) |
| ITB/ITA | INTB | INTA |
| B0/A0 … B7/A7 | GPB0–GPB7 | GPA0–GPA7 |

- **Ends:** A2 (the single row's square pad) and VCC/GND are at the same end; the single row's VCC and GND are at the other end.
- **Seen from the chip side** the underside's view is mirrored: on a board, find the square pads before counting pins.

## Inferred — needs your confirmation
1. **What the resistors do:**
   - The 4 × 10 kΩ array most likely pulls A0–A2 and RESET to a default: the address pins to GND and RESET to VCC. That gives address 0x20 with nothing connected.
   - The `103` single is probably an I2C or interrupt pull-up, the `101` a series resistor. Check with a meter before relying on any of them.
2. **The first module's address:** tie its A0 to VCC to make it 0x21. If the array pulls A0 to GND, that wire then leaks about 0.33 mA through the 10 kΩ, all the time. Find which array resistor serves A0 and lift it, or cut its trace, before tying A0 high.
3. **Extra I2C pull-ups:** if both modules carry SDA/SCL pull-ups, together with the other modules' there may be too many in parallel. Aim for about 2.2–4.7 kΩ total on each line, and remove extras.

## Use in this project
- **Two modules:** #1 at 0x21 on the main board (the buttons and their LEDs, SD detect, the stick's power, the radio's control lines), #2 at 0x20 on the second board (amp enable, the charger's status, the RTC's and gyro's interrupts, L1 and R1). The allocation is in `wiring.md`. Each module joins its two VCC pins and its two GND pins (beep them pin to pin: a pin without solder on the module breaks the join).
- **GPA7 and GPB7 are output-only** on current MCP23017 silicon. They carry enables.
- **Interrupts:** INTA and INTB are mirrored and set open-drain. Both modules' INT pins join on one RTC GPIO with a pull-up.
- **Placement:** #1 on the main board's back, chip down (its header soldered so the pins leave the chip side: from the back you see the labels side), 26 wide and 21 tall, its GPB and GPA rows facing the buttons below (GPA on the edge row); #2 on the second board's inner face, chip side up, in the top-right corner (its A row on top, its single row at the bottom, the square pads at the right), wired on the outer face from its tails, soldered low: it sits opposite the S3. Sockets for #1's 30 pins, or solder it straight in.

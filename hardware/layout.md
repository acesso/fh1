# Mechanical layout

Drawing: `layout/board-render.html` (both faces of both boards, the side section, and the parts as placed).

Both boards are 120 × 80 mm. The device is held **upright, like a Game Boy**: 80 mm wide, 120 mm tall. The landscape screen sits on top and the controls below.

Why upright: the chosen 2.8" module is 81.28 × 54.74 mm (`modules/display-2.8in-st7789.md`). Held sideways (120 mm wide), it would leave under 20 mm on each side for the stick and the buttons, which is too tight. Upright, it spans the 80 mm width (0.64 mm over each side) and leaves about 64 mm below it for the controls.

## Main board, front face (towards the user)

```
 ┌──────────────── 80 mm ────────────────┐
 │┌─────────────────────────────────────┐│  ← the module's top holes on the board's top corner holes
 ││                                     ││
 ││   2.8" IPS 320×240, landscape        ││  81.28 × 54.74 mm module, active area 57.6 × 43.2 mm
 ││   (0.64 mm over each board edge)     ││
 ││                                     ▪││  ▪ = 8-pin header, right short edge
 │└─────────────────────────────────────┘├┐ ← right edge: USB-C (breakout on the back)
 │                                       │ 120 mm
 │   ┌───────┐  [menu]       (●)       ⇆│  off switch on the edge
 │   │ stick │          (●)       (●)   │  stick on the left; SNES diamond of 12 mm illuminated switches
 │   │  ◯    │               (●)        │  (top blue, left green, right red, bottom yellow), ±14 mm apart
 │   └───────┘                           │
 │   (Sel) (Start)                       │  white illuminated, below the stick
 │                                       │  Menu: small, plain, between the stick and blue
 │ ┄┄┄┄┄ 18650 behind, between the boards ┄┄┄┄ │
 └──────────────[ cell in ]──────────────┘  ← bottom edge: the battery opening
```

## The sandwich, seen from the side

```
  front ◄─────────────────────────────────────────────── back
  display (4.4 mm, on sockets ≈ 12 mm)
  ═══════════ main board ════════════════════════════
  top half:  S3 mini board · SD · expander #1 · the LoRa radio (flat)   (≈ 12–14 mm tall)
  bottom band: 18650 holder on its side, open face to the bottom edge  ← between the boards
  ═══════════ second board ══════════════════════════
  inner face (hanging into the gap): codec and gyro standing (≈ 19.5 mm) · expander #2 · RTC · speaker · the power group (charger, buck-boost, FETs)
  outer face: speaker holes, centred, with L1 and R1 on either side · nearly all its wires · the two antennas, wherever they fit
```

**The battery goes at the bottom, between the two boards, loaded from the device's bottom edge**.

- **Why:** the cell is the heaviest part. Low and centred, it balances the device in the hands.
- **Spacers:** M3 spacers, 20 + 5 = **25 mm**; available in 5 mm steps, so the gap can be tuned during the build.
- **Holder:** a regular plastic 18650 holder with spring contacts, turned on its side.
  - It lies across the 80 mm width, in the bottom band, with its **open face toward the bottom edge**.
  - The cell is pushed in from the bottom of the device and snaps between the contacts. The case's bottom edge gets an opening or a small door.
  - The holder's base faces inwards, towards the top of the device. It is glued or screwed to a small bracket or to the boards, and its PC pins are wired, not soldered into a board.
- **Fit:**
  - Holders are about 77 mm long, which fits the 80 mm width; use the case wall for the last mm.
  - The chosen holder is 75 × 20 × 18 mm (`modules/battery-holder-18650.md`). On its side, its **20 mm width** sits between the boards (5 mm to spare in the 25 mm gap), and its **18 mm height** is the battery band at the bottom. Glue a side wall to the second board.
  - A cradle holder of this kind is sized for an **unprotected cell** (65 mm). The charger module's DW01 + 8205 already protects the cell, so that's fine.
  - The cell now takes only the bottom band of about 18 mm. Most of the control area, the stick and the ABXY diamond are clear. Only the Start/Select leads, if they sit that low, need trimming and Kapton.
- **Reverse polarity:** a cell can still go in backwards, so a **reverse-polarity P-MOSFET** sits right after the holder, before the charger and the power path. Mark the polarity at the opening.
- **Shared gap:** everything on the main board's back face (modules on sockets, 12–14 mm) and everything hanging from the second board's inner face shares the 25 mm. Where they overlap in plan, their heights must add up to less than that, minus a couple of mm. The radio is only 2.85 mm thick, so nothing here is tight any more.
- **Spacers vs the holder (found while drawing `layout/board-render.html`):** the 77 mm holder spans the bottom band, where the two bottom-corner spacers would go. The bottom pair moves up to just above the band (about 94 mm from the top, two M3 holes drilled through both boards), and the holder, glued to both boards, acts as the spacer along the bottom edge.
- **Spacers and antennas:** the two **top** spacers are **nylon**, for less metal near the antennas, which go near the top where they fit. The bottom two are metal; grounding them to both boards' GND ties the boards together electrically.
- **Bring-up:** without the second board, the main board runs from the S3's USB-C through the S3 board's own regulator, so phase-1 bring-up works with it off.
- **Battery wires:** thick (22–24 AWG) and short, the holder's own leads to the reverse FET and the charger on the second board.

## Main board, back face (seen from the back)

```
 ┌──────────────── 80 mm ────────────────┐
 │ ┌───────────┐▭▭▭▭▭▭         ┌─────┐  │
◄┼─┤ S3 mini ◦ │▯              │ E28 │  │  USB-C at the side edge; ◦ = IPEX
 │▪└───────────┘▯              │LoRa │  │  ▪ display header leads; ▯ ▭ = the board-to-board header's
 │▪┌────────┐                  └─────┘  │    data half (a column) and power half (a row)
 │▪│micro-SD│ ┌──────────────┐   (c)    │  (c) = the radio's 470 µF
◄┼─┤        │ │ MCP23017 #1  │          │
 │ └────────┘ │  turned ¼    │          │
 │            └▪▪▪▪▪▪▪▪▪▪▪▪▪▪┘          │  ▪ its two pin rows face the buttons
 │  (button and stick leads)            │
 │ ⊂ 18650 holder on its side, 77 × ~21 ⊃│  bottom band: the cell lies across the width,
 │   open face ↓ toward the bottom edge  │  between the boards
 └──────────────[ cell in ]──────────────┘  ← loaded from the device's bottom edge
```

- **The board-to-board link is two 1 × 6 pin headers with their pins bent 45°, each with a six-wire cable** to the second board's half. The data half stands as a column right of the S3 (column 15, rows 4–9: DO, WS, DI, BCK, MCK, SCL top down), each I2S lane straight across from its row under the S3, its pins leaning right; nothing is soldered in column 16 beside it and no module board sits over columns 17–19 there. The power half lies on row 3, columns 15–20 (SDA, the battery reading, INT, GND, VSYS, 3V3), its pins leaning toward the top edge. The main board's power comes from the second board through it: 3V3 and GND (its VSYS pin stays unconnected on the main board).
- **The E28 LoRa radio lies flat, upright at the right edge,** its left pads wired on this face, its right pads by short leads into column 30. Its SPI runs over the back's top margin; its control lines go to MCP #1.
- **The micro-SD board sits on the left edge below the S3,** turned 180°: its header on column 8, the card slot at the edge. Its three lines drop straight from the S3's bottom pins.
- **MCP #1 lies turned a quarter clockwise**, its GPA and GPB rows facing the buttons. On sockets, its pins can only be wired from their tails on the front face. The button and LED lines come up on the back to a via right below each GPB pin (its bare end bent onto the pin's tail), or round MCP #1's ends to a via right above a GPA pin.
- **Below the display, everything is wired on the back:** the buttons, the stick and the case sit on the front face there. The lit switches are turned so their LED's cathode tab faces MCP #1. Each switch's line and its LED's anode go up to MCP #1; each LED's 270 Ω goes from its cathode to GND beside the switch.
- **Wiring:** each wire is soldered on the face where its pins' tails come out, so the modules on this face are wired on the front face, under the display, and the display and controls on this face (`wiring.md`).

- **USB-C clearance:** the plug in the S3's socket lies over the display header's pins (column 1 on the back). Trim those pins flush on the back. With the S3 on a 2.54 mm header the plug then clears by about 1.4 mm; on a socket, by much more. See `wiring.md`.
- **The S3 is an ESP32-S3 mini board** (`modules/esp32-s3-mini.md`): a chip-down ESP32-S3R8 on a 22.4 × 32 mm board.
  - **Placement:** on sockets, lying across the top-left corner (seen from the back), its **USB-C at the side edge**. Flashing and console. The **charging port** is the charger board's own USB-C, on the second board.
  - **Antenna:** the board has a ceramic antenna and an **IPEX** socket. Its ceramic antenna would sit right behind the display's ground plane, so the 0 Ω is moved to the IPEX side. A U.FL cable runs to the **flex antenna**, placed wherever it fits, away from the LoRa antenna.
  - **RST and BOOT** are on the board, near the USB-C. The Menu button on the front is on MCP #1; the firmware also reads BOOT (IO0) as Menu.
  - **No RF shield:** fine for this build. Keep the display's SPI clock and the codec's MCLK from running right over the chip.

## Second board (sandwich)

- **Placement:** 25 mm behind the main board on the corner spacers, its board-to-board header halves cabled to the main board's: the power half on row 12, columns 12–17 seen from the front (3V3, VSYS, GND, INT, the battery reading, SDA), the codec's I2S and SCL on the data half (column 13, rows 4–9).
- **Inner face** (hanging into the gap):
  - **The battery holder**, glued along the bottom band (phase 1).
  - **The speaker** (36 × 25 × 6.5 mm, 8 Ω 2 W, `modules/speaker-36x25.md`), its adhesive gasket stuck to the board, firing out through a field of drilled holes to a grille in the back cover (phase 1).
  - **The power group,** top left: the charger (its USB-C at the left edge, the charging port), the TPS63802 buck-boost lying sideways under it, Q2, Q1 and Q3 standing on their adapters, the off slide switch on the left edge, the VSYS 470 µF and the battery divider. Its 3V3 reaches the main board through the header.
  - **The codec (ES8311 + NS4150B), standing upright** as a column (column 14, rows 1–10), the header's data half right beside it, each data pin straight across to the header pin of the same signal. About 19.5 mm tall, it faces the free strip right of the main board's S3 (~6 mm clear of it). Its lower end touches the power half's footprint by about 0.4 mm: dry-fit.
  - **MCP #2**, turned a quarter counter-clockwise in the top-right corner, soldered low, opposite the S3. It serves the charger's status, the RTC's and gyro's interrupts, the amp enable and L1 and R1.
  - **The RTC**, lying flat above the speaker, its body reaching the right edge, its header on its left short edge. Its SDA, SCL, GND and VCC run under its body to MCP #2.
  - **The gyro (QMI8658A), standing** upright, its pins in a column right beside the RTC's header, its GND and VCC level with the RTC's. It faces MCP #1 on the main board, and their heights add up to more than the gap (open question 26).
  - **Wiring:** every part here is wired on the outer face, where its pins' tails are; L1 and R1, on the outer face, are wired on this face, through vias to the outer face.
  - **The camera coprocessor** (later, XIAO ESP32S3 Sense) needs a spot of its own: the middle left above the speaker has the most room (L's wires cross it on this face).
- **Outer face** (the device's back; positions seen from the back):
  - **The antennas go wherever they fit,** placed at assembly: the Wi-Fi/BT flex antenna (~26 × 8 mm, U.FL cable from the S3), phase 1, and the LoRa antenna (V1), the JKS rubber duck on an SMA bulkhead, its pigtail from the radio's IPEX socket. Keep them as far apart as the case allows: same band, though the firmware never transmits on both at once. Plastic back cover over them.
  - The speaker holes.
  - **L1 and R1** (two PB86 push buttons, `modules/button-pb86.md`), one on each side of the speaker holes, their tops level with the speaker's top (about 70–88 mm from the top): L1 behind the left hand, R1 behind the right, pressed by the fingers holding the device. Clear of the bottom spacers and the battery band below. About 15.7 mm tall, through openings in the back cover.

## Development vs final build

- **Development:** the display and the S3 mini board sit on sockets, so they can be swapped.
- **Final build:** the display is soldered directly; the S3 mini board can stay socketed or be soldered.

## Thickness

| Layer | Thickness |
|---|---|
| Display on sockets (soldered: about 7 mm less) | ~12 mm |
| Two boards | 3.2 mm |
| Board gap (spacers) | 25 mm |
| Antennas and labels on the outer face | ~1 mm |
| L1 and R1 on the outer face (only where they stand) | ~15.7 mm |
| **Whole device** | **~42 mm socketed, ~35 mm soldered** |

A Game Boy DMG is 32 mm.

## To settle next

1. The real module sizes, once the listings are chosen (display, charger, buck-boost, SD).
2. The battery holder actually bought: how it is anchored, and the bottom opening or door in the case. And whether the gap can come down from 25 mm.
3. The case: 3D print, or two acrylic plates with standoffs.

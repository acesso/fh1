---
component: mini Li-ion charger + protection board, USB-C, 20 × 15 × 5 mm ("extreme mini form factor" listing)
image: charger-tp4056-mini.png (seller's photo with dimensions)
role: charges the 18650 and protects it
status: read off the seller's photo
---

# Mini charger + protection board (USB-C)

## Read from the image
- **Size:** 20 × 15 mm, 5 mm tall at the USB-C socket. The board itself is thin.
- **Charger IC:** an SOP-8 chip with an exposed pad, the usual TP4056 footprint. The marking isn't readable.
- **Protection:** a 6-pin SOT-23 chip, most likely a single-chip protector with the MOSFETs inside (the DW01 + 8205 job in one part).
- **LEDs:** two status LEDs (charging and done). A few passives.
- **Pads, as far as the silkscreen shows:**
  - **IN+ / IN−** beside the USB-C.
  - **B+ / B−** for the cell.
  - **OUT+ / OUT−** for the load.
  - The B and OUT pads sit along the edge opposite the socket (the inner edge in the device), top down with the socket on the right and the components up: **OUT−, B−, B+, OUT+**. The lower two share one "+" mark: the protection switches the negative side, so B+ and OUT+ are likely the same copper (a meter will tell).
  - **IN−** sits beside the socket on the top side, **IN+** at the bottom corner beside it.
- **USB-C:** power only (no data lines), like every TP4056 board.

## Inferred — needs your confirmation
1. **Measured on the first board:** OUT is protected. B+ and OUT+ are one path; B− and OUT− beep as one with a cell on (the protector's FETs are on). A short across OUT cuts it, and it comes back by itself once the short is removed, without USB. So the load goes on **OUT+/OUT−**, never straight on B+/B−.
2. **Charge current:** set by the RPROG resistor on pin 2 (I ≈ 1200 / R). The boards that arrived have a 1 kΩ (`102`): **1.2 A**, over the 1N5819's 1 A and hot in a closed case. Kept for now. Before the final build: replace it with a ¼ W 2.2 kΩ (≈ 550 mA) from pin 2's side to GND (`bench-tests.md`, step 1). Until then, charge from the charger's own USB-C.
3. **CHRG and STDBY aren't on pads.** To read them on the expander, solder thin wires to the IC's pins 7 (CHRG) and 6 (STDBY), the chip in the middle of the board (or to the two LED cathodes). The pins are open-drain, so the expander inputs need pull-ups.

## Use in this project
- **Its USB-C is the device's only charging port** (power only), at the second board's left edge. IN+ is also where the power path takes its USB 5 V (Q2's gate).
- **B+/B−:** from the battery holder, through the **reverse-polarity P-MOSFET**.
- **OUT+/OUT−:** into the **power path**. The AO3401 load-sharing switch (with an 1N5819 from USB 5 V) makes VSYS. VSYS feeds the buck-boost and the amp.
- **Status:** thin wires from the chip's pins 7 and 6 to holes (7, 4) and (7, 3) on the charger's right edge, then over the top to MCP #2 GPB0/GPB1; MCP #2's internal pull-ups serve the open-drain outputs.
- **Placement:** on the second board's inner face, top left (seen from the front), its USB-C at the left edge, just above the standing codec. Each pad by a short lead into the hole beside it (`wiring.md`). The cell's leads run along the edges from the holder.

---
component: TPS63802 buck-boost module, 25.8 × 12.8 mm, VIN/GND and VOUT/GND pad pairs, output jumpers 3V3/4V2/5V, PS pad
image: buck-boost-tps63802.png (two boards, top), buck-boost-tps63802-drawing.png (outline drawing).
role: makes the 3.3 V rail from VSYS (3.0–4.2 V)
status: read off the seller's images
---

# TPS63802 buck-boost module

## Read from the images
- **Size:** 25.84 × 12.85 mm. The inner edges of the pads are 20.59 mm apart.
- **Chip and parts:** a TPS63802 (marked `63802`), an **R47 (0.47 µH) inductor**, 2 input caps and 4 output caps.
- **Pads:**
  - **VIN** and **GND** on the left end, **VOUT** and **GND** on the right end.
  - Each pad has **two holes 2.53 mm apart**, so it lands on the perfboard grid.
- **Output jumpers:** **3V3**, **4V2** and **5V**, solder bridges.
- **PS pad:** bottom left, an open two-pad jumper; neither pad connects to GND. The TPS63802's MODE pin: power-save (auto PFM/PWM) or forced PWM.
- **No EN pad is visible.** EN is probably tied to VIN on the board.

## From the seller's listing
- **Input:** 1.3–5.5 V, starts from 1.8 V.
- **Output jumpers:** exactly one bridged. Never none, never two. A custom voltage takes the empty 0603 R1 (R1 = 91 kΩ × (VOUT × 0.5 − 1)) with all three open.
- **PS, measured on the first module:** with PS open and 4.16 V in, one pad reads VIN and the other 0 V (MODE, held low). Open is power-save; bridging ties MODE to VIN and forces PWM, as the listing's text says (its picture says the opposite). **Leave PS open.** VOUT reads 3.31–3.32 V on the 3V3 jumper.
- **The listing on PS:** it contradicts itself. The picture says "solder = power-saving mode"; the text says bridging "enables high-performance mode (default open)". Power-save idles at about 26 µA. The idle current settles it (`bench-tests.md`, step 2).
- **Maximum output current at 3.3 V** (measured in PWM mode): 450 mA from 1.5 V in, 1000 mA from 2.5 V, 1400 mA from 3.7 V, 1300 mA from 5 V.

## Inferred — needs your confirmation
1. **Jumpers:** bridge **3V3** only, and check it reads 3.30 V before connecting anything.
2. **PS / MODE:** it must select **power-save mode** (MODE low, auto PFM/PWM). That gives the datasheet's ~11 µA idle (the listing measured 26 µA for the module), which the standby budget relies on. Forced PWM would idle at several mA. PS open is power-save (measured): leave it open.
3. **EN:** no EN pad, so the off switch is a **P-MOSFET switch on VSYS** (see below).

## Use in this project
- **VIN** from VSYS, the power path's output, through the **off switch**. **VOUT** to the 3V3 rail: the S3 mini board's 3V3 pins and every 3.3 V module.
- **Off switch without EN:** the slide switch drives the gate of an AO3401 P-MOSFET in the VSYS line (gate pulled to VSYS by 100 kΩ; the switch pulls it to GND to turn on).
  - The P-MOSFET sits after the charger and the power path, so charging still works with the device off.
  - It also cuts the amp and the button LEDs (the radio runs from 3V3, after the buck-boost, so it goes off too). That makes it a true off for everything.
- **Placement:** on the main board's back, upright, top left under the S3 mini board (seen from the back).

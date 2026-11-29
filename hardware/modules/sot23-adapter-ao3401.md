---
component: AO3401 P-MOSFET (SOT-23, marked A19T) on a SOT-23 to SIP3 adapter with a 3-pin straight header
image: sot23-adapter-ao3401.jpg (left: populated; right: bare, showing the footprint and traces)
role: Q1 (off switch), Q2 (power path), Q3 (reverse polarity): all three the same
status: read off the first soldered adapter
---

# AO3401 on its SOT-23 adapter

## Read from the board
- **Adapter:** a small green board, a SOT-23 footprint on the front, three header pins along one edge. The back is
  bare. Nothing else goes on it.
- **Silkscreen order of the header pins,** front facing you, pins down: **2, 3, 1** (left to right). Each pin goes to
  the SOT-23 pad with the same number. The dot marks pad 1 (top right).
- **The AO3401's pins:** 1 gate, 2 source, 3 drain. Its single lead (3) faces the header.
- **So the header reads S, D, G** (front facing you, pins down), and G, D, S seen from the back. **The drain is the
  middle pin.**
- **Marking:** `A19T`, AO3401's code. It reads `T61V` upside down.

## Checks
- Diode test, red on D (middle), black on S (pin 2): the body diode, about 0.6 V; reversed: open.
- With the LED tester from D to GND and S on a cell's +: gate to GND lights it, gate to S turns it off.

## Use in this project
- **Gate resistors on the back:** G and S are the two outer pins (5.08 mm apart), so a ¼ W resistor from gate to
  source lies flat across the adapter's bare back, its body clear of the middle (drain) joint. The pull-ups that
  hold a gate at its source (Q1's 100 kΩ) can go there instead of on the perfboard.

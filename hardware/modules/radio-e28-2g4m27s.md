---
component: EBYTE E28-2G4M27S, 2.4 GHz LoRa / FLRC / GFSK transceiver (Semtech SX1281) with a 27 dBm PA, SPI, IPEX antenna socket; with a TX2400-JKS-IPX20 antenna
image: radio-e28-2g4m27s.png (module, antenna and main parameters), radio-e28-2g4m27s-drawing.png (outline drawing and pin table)
role: device-to-device radio (FH1 to FH1: messages, pet trading, multiplayer)
status: read off the seller's images
---

# E28-2G4M27S radio module (SX1281, 2.4 GHz)

## Read from the images
- **Chip:** SX1281. 2400–2500 MHz ISM band (the listing's "25000 MHz" is a typo).
- **Power:**
  - TX power up to **27 dBm (~500 mW)**.
  - Supply **1.8–3.6 V**, 3.3 V logic; the listing warns that 5 V logic risks burning it.
  - **TX current 580 mA** (instantaneous), **RX current 14.5 mA**.
- **Range:** the seller claims 8 km in clear open sky, with a 5 dBi antenna 2.5 m up, at 1 kbps.
- **Interface:** SPI, 0–10 Mbps.
- **Size:** 26.5 × 15 × 2.85 mm, with a PCB antenna area at one end plus an **IPEX** socket. The "SX" variant (20 × 15 mm) has no PCB antenna.
- **Pads:** **16 castellated half-holes at 1.27 mm pitch**, 8 on each long side: 1–8 along one side and 9–16 back along the other, so pads 1 and 16 face each other. Pads 1 and 16 sit 2.69 mm from the end away from the antenna. Pins and pad positions are from the EBYTE E28-2G4M27S user manual.
- **Pins:**

| Pad | Pin | Notes |
|---|---|---|
| 1 | VCC | 1.8–3.6 V; add a ceramic filter capacitor |
| 2 | GND | |
| 3 | MISO | SPI data out |
| 4 | MOSI | SPI data in |
| 5 | SCK_RTSN | SPI clock |
| 6 | NSS_CTS | SPI chip select |
| 7 | GND | |
| 8 | RX_EN | LNA control, active high |
| 9 | TX_EN | PA control, active high |
| 10 | GND | |
| 11 | NRESET | Active low, internal 50 kΩ pull-up |
| 12 | BUSY | Output, busy status |
| 13–15 | DIO1–DIO3 | Interrupt pins |
| 16 | GND | |

- **Antenna: TX2400-JKS-IPX20.** A 2.4 GHz rubber-duck antenna, 5 dBi, 50 Ω, SWR ≤ 1.5. It has an IPEX-1 pigtail, probably 20 cm, to an SMA bulkhead.

## Inferred — needs your confirmation
1. **Pad 1:** check with a meter on arrival that pad 1 (VCC) is the one next to pad 16 (GND) at the end away from the antenna, before wiring.
2. **The RF switch is manual.**
   - The MCU must drive **TX_EN high only while transmitting** and **RX_EN high only while receiving**, never both. Both low between packets.
   - The SX1281 doesn't drive them itself.
3. **Hand soldering:** the castellations are 1.27 mm apart. They are hand-solderable, bigger than SMD resistors, but not perfboard-pitch.
   - **Plan:** glue the module flat to the board, solder short 28 AWG wires to the half-holes, and run them to a 2.54 mm header strip beside it.
   - **Alternative:** a 1.27 → 2.54 mm adapter board of the right size, if one turns up.
4. **Power and the law.** 27 dBm + 5 dBi is about **32 dBm EIRP**. That is likely above what Anatel allows for this kind of 2.4 GHz device. Check the current Brazilian limit and set the SX1281's TX power so the EIRP stays within it. The firmware sets the power per packet.
5. **Wi-Fi next door: the main risk.** The radio transmits on the same band as the S3's Wi-Fi, and at up to 500 mW. With the antennas a few cm apart, it can desensitise the Wi-Fi receiver, and at full power it may even stress its front end.
   - Keep the antennas as far apart as the case allows.
   - Never transmit on the radio while Wi-Fi is active. The firmware time-shares them.
   - Use lower TX power for short-range play.

## Use in this project
- **Supply: from 3V3, not VSYS.** VSYS reaches 4.2–4.7 V, above the module's 3.6 V maximum.
  - The TPS63802 (2 A) covers the 580 mA bursts on top of the S3's Wi-Fi peaks, as long as the two don't overlap (the time-sharing rule above).
  - Put a **10 V 470 µF polymer** close to the module, plus a 100 nF ceramic: right below the module on the main board, + 23.14 on 3V3, − 24.14 on GND.
- **SPI on its own bus (SPI3),** shared later with the camera coprocessor. It runs at 4–8 MHz; the module allows 10 MHz.

| Pad | Signal | To |
|---|---|---|
| 6 | NSS | GPIO13 |
| 5 | SCK | GPIO15 |
| 4 | MOSI | GPIO17 |
| 3 | MISO | GPIO21 |
| 12 | BUSY | GPIO7 |
| 13 | DIO1 | GPIO9 (RTC GPIO: a received packet can wake the S3) |
| 8 | RX_EN | MCP #1 GPA3 |
| 9 | TX_EN | MCP #1 GPA1 |
| 11 | NRESET | MCP #1 GPA0 |
| 1 | VCC | 3V3 |
| 2, 7, 10, 16 | GND | 7 wired; the four are tied inside the module |
| 14, 15 | DIO2, DIO3 | Not used |

  - **Expander timing:** switching TX_EN and RX_EN through the expander takes about 0.1 ms per change, which is fine for packet radio.
- **Placement:** on the **main board's back**, upright at the right edge (seen from the back), glued flat: x 59.1–74.1 mm, y 10.3–36.8 mm, pads 1–8 down its left edge on column 23 (rows 3–6½) and the antenna (IPEX) end at the bottom. Its SPI takes the S3's top outer pins in the pads' order (GPIO21, 17, 15, 13 for MISO, MOSI, SCK, NSS), so the four lanes nest.
  - **Left pads (back face):** the SPI comes through to the back one hole above the S3's pins and over the back's top margin, each lane down its own half-column into its pad. VCC by a via at 23.2 from the header's 3V3; pad 7 (GND) along row 6, under the S3, to the GND trunk. RX_EN (pad 8) on the back to MCP #1 GPA3.
  - **Right pads:** short 28 AWG leads into column 30, rows 3–7: GND (pad 16, an anchor), DIO1, BUSY, NRESET, TX_EN. DIO1 and BUSY run over the front's top margin to GPIO9 and 7; TX_EN and NRESET through vias, down the right edge on the back and below the 470 µF, to MCP #1 GPB1 and GPB0.
  - **Height:** 2.85 mm: the standing codec on the second board can face it.
- **Antenna:** the JKS rubber duck on an SMA bulkhead, its pigtail from the module's IPEX socket. It goes wherever it fits in the case, as far from the Wi-Fi antenna as the case allows.
- **Battery:**
  - **Receiving costs 14.5 mA,** so continuous listening drains the battery. Listen in short windows (duty-cycled RX); the SX1281 can wake the S3 through DIO1 when a packet arrives.
  - **Sleep** is about 1 µA (chip figure).

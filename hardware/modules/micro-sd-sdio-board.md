---
component: micro-SD breakout, "microSD SPI or SDIO", 3 V only (Adafruit 4682 layout or a clone of it), 25 × 22 mm
image: micro-sd-sdio-board.png (seller's photo with dimensions)
role: ROM and data storage
status: read off the seller's photo
---

# micro-SD SPI/SDIO breakout

## Read from the image
- **Size:** 25 × 22 mm. The pin row runs along the 25 mm edge.
- **Socket:** a push-push micro-SD socket. The card goes in from the edge opposite the pins.
- **Header:** 9 pins at 2.54 mm. The silkscreen gives the SDIO name and the SPI name.

| Pin | SDIO | SPI |
|---|---|---|
| 3V | power | power |
| GND | ground | ground |
| CLK | CLK | CLK |
| D0 | DAT0 | SO |
| CMD | CMD | SI |
| D3 | DAT3 | CS |
| D1 | DAT1 | — |
| DAT2 | DAT2 | — |
| DET | card detect | card detect |

- **Parts:** two small resistor networks (the pull-ups) and a few passives. No regulator.
- **Marking:** "3V" only; the Adafruit flower logo is printed.
- **Mounting:** two holes.

## Inferred — needs your confirmation
1. **Pull-ups:** every data line and CMD is pulled up to 3V on the board, as on Adafruit's original. Check with a meter: about 10–47 kΩ from each pin to 3V.
2. **DET:** a switch in the socket that closes to GND while the slot is empty, and opens when a card goes in (measured: MCP #1 GPB5 reads high with a card in, low without).
3. **Clone or original:** the photo looks like a clone of Adafruit's 4682. The pinout should be the same either way.

## Use in this project
- **4-bit SDMMC:** D0 GPIO39, CMD 41, DAT2 42, D1 43 (UART0 TX), D3 44 (UART0 RX), CLK 45. The S3 routes SDMMC through its GPIO matrix, so any pin takes any signal; CLK on the strapping pin 45 is safe because CLK has no pull-up. The firmware runs the console on the USB port, as UART0's pins carry D1 and D3, and drives the six pins at strength 1: at the default (2) a 4-bit write lost a block every 100–250 KB on the hand wiring; at 1, 8 MB writes read back clean at 40 MHz (write about 2.7 MB/s, read 7.6 MB/s on an 8 GB card).
- **DET** goes to MCP #1 GPB5 (its internal pull-up holds it high while a card is in). Inserting or removing a card raises the shared expander INT, so the firmware sees it and it can wake the device.
- **Placement:** on the main board's back, on the left edge below the S3 (seen from the back), turned 180°: its header on column 8, rows 12–20 (DET at the top, 3V at the bottom), the card slot at the side edge (the front view's right edge). Its six lines drop from the S3's bottom pins either side of its header.

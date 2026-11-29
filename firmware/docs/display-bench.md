# Screen speed: the bench and the boards

How fast each board gets an app's picture to its panel, measured on the units over Wi-Fi.

## Running it

```sh
FH1_HOST=<unit> FH1_CODE=<code> python3 tools/fh1bench.py              # all scenarios, a table
FH1_HOST=<unit> FH1_CODE=<code> python3 tools/fh1bench.py screen menu  # some of them
FH1_HOST=<unit> FH1_CODE=<code> python3 tools/fh1bench.py --json       # a JSON line per scenario
```

The `screen` scenario needs the **Teste de tela** package (`apps/packages/screentest`; build it with
`tools/pkgbuild.sh apps/packages/screentest`, install it like any package). Opened by hand it is also a test card for
the eye: colour bars, four ramps (banding or a missing bit shows), 1-pixel lines and a checker (a shifted or dropped
bit shows), a red border on the screen's very edge. Red and yellow step through the patterns.

Scenarios:

| Scenario | What runs |
|---|---|
| `home` | the home screen, still, 10 s |
| `menu` | the Apps menu scrolling up and down, 10 s |
| `screen:motion` | every pixel changes every frame (sliding stripes): the worst case for every link |
| `screen:sprites` | 16 boxes bouncing over the test card: small changed areas, the usual case in games |
| `screen:half` | the top half scrolling, the bottom still |
| `screen:card` | the test card, still |

Teste de tela also has **tear**, not in the bench (tearing happens on the glass: no counter or screenshot sees it):
white bars sweeping across a dark screen, a screen's width in half a second. Where a frame reached the panel while
it was redrawing itself, a bar shows a step; film it at 240 fps to see. Open it by hand (A steps to it) or with the
dev command `mode tear`.
| `construcao` | Construção Legal walking on open ground in the player's own world (it saves the player's place on leaving) |
| `duelo` | Duelo against the FH1, moving and striking |
| `taticas:title` | Táticas da Ilha's title screen and its music (the game's saving off) |
| `taticas:show` | Táticas da Ilha's heroes' showcase: effects and sounds |

Columns:

- **App fps:** the frames a second the app reached. The test app asks for a frame every 10 ms (the firmware's
  shortest period), so 100 is the ceiling: below it, drawing and the copy of the changed rows to the screen took
  longer.
- **Draw ms:** the app's own drawing, a frame (whole milliseconds, averaged).
- **Gap ms:** the longest time between two frames.
- **Panel fps:** what the panel got. A panel with its own memory (ST7789) gets only the changed areas, at most 60
  times a second at 80 MHz SPI, 30 at 40 MHz (the time the link takes for a full frame); one without (the Guition's
  ST7701S) is refreshed at its fixed rate, whatever changed.
- **Bands/s, Band us:** 20-line bands prepared for the panel a second, and the slowest one.
- **Late, Odd:** bands too late for the panel and frames without their bands: likely visible. Zero is right.
- **CPU0%, CPU1%:** each core's load. Apps run on core 1; the ST7789's sends are prepared on core 0.
- **Audio%, ADrop, AUnder:** where the sound driver logs its health (every 5 s of continuous sound): the slowest
  window's frames against the rate, samples dropped, underruns (gaps you hear).

## The boards

The Guition with PSRAM and flash at 120 MHz (`sdkconfig.defaults`), its panel fed from PSRAM. The FH1 board the same,
its ST7789 at 40 MHz SPI (80 MHz leaves artifacts on the built board: `hardware/open-questions.md`, 22).

| Scenario | Guition: app fps | draw ms | panel fps | CPU1 | FH1: app fps | draw ms | panel fps | CPU0 | CPU1 |
|---|---|---|---|---|---|---|---|---|---|
| home | | | 38.1 | 7% | | | 1.0 | 4% | 1% |
| menu | | | 38.0 | 15% | | | 1.0 | 6% | 1% |
| screen:motion | 61.9 | 8.8 | 38.1 | 94% | 99.9 | 4.0 | 30.6 | 21% | 88% |
| screen:sprites | 72.2 | 6.7 | 38.0 | 93% | 99.9 | 3.7 | 30.7 | 18% | 79% |
| screen:half | 86.9 | 5.5 | 38.1 | 92% | 100.0 | 2.2 | 28.7 | 12% | 65% |
| screen:card | 85.7 | 5.7 | 38.0 | 91% | 100.0 | 3.0 | 0.6 | 5% | 65% |

On the FH1 board nothing came late or broken. Its apps draw at the test's ceiling (100 fps); the link is the limit:
at 40 MHz a full screen takes 31 ms, so the panel gets about 30 changed screens a second (60 at 80 MHz, measured,
with artifacts). Still screens cost it nothing on the link. The emulators are not in the bench: it would need a
game the repository can carry.

- **The Guition does not tear:** its panel is fed from a copy of the screen, into which the rows that changed go
  just after each v-sync, top first (well ahead of the scan), and only between whole frames (a frame being written
  waits for the next v-sync). That costs it about 8% of the app's frame rate on full-screen motion (61.9 to 57.3 fps;
  the panel still gets its 38) and 11% of core 0.
- **The FH1 board tears on fast motion:** the ST7789 redraws itself from its own memory on its own clock, and its
  module brings no TE (tearing-effect) line out; its SDA-O does not answer reads in the module's serial mode. A
  module with TE out is the fix (`hardware/open-questions.md`, 25).
- **The Guition draws a third more pixels** (320 x 320, shown 1.5x on its 480 x 480 panel; the FH1 320 x 240), and
  its panel is refreshed whole from PSRAM 38 times a second, which competes with the app for memory: the same
  patterns take it about twice as long.

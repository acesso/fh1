# FH1

A modular, pocket-sized handheld built on an ESP32-S3, hand-wired on two 12 × 8 cm perfboards. It runs "apps": Game Boy Color, NES and Master System emulators, a music player, games installed as packages, and anything else that fits (network tools, device-to-device messages over LoRa).

<p align="center">
  <img src="hardware/layout/concept-v1-front.png" alt="FH1 concept render, front view: a 2.8-inch screen above a thumbstick and four coloured buttons on a green perfboard, with an antenna on top" width="480">
</p>

*Concept render of the V1 build, made by [`hardware/layout/concept-render.html`](hardware/layout/concept-render.html) from the layout's positions and wires.*

**Try it in the browser:** [acesso.github.io/fh1](https://acesso.github.io/fh1/) runs the real firmware on an emulated FH1 (`simulator/`).

It borrows its building style from an ESP32-S3 Wi-Fi bridge built earlier: modules on 2.54 mm round-pin sockets, so each one can be swapped or reworked.

## Goals

- **Pocket size:** two 120 × 80 mm perfboards in a sandwich, one 18650 cell.
- **Colour screen:** 2.8" IPS, 320 × 240, fast enough for 60 fps Game Boy Color emulation.
- **Controls:** a PSP-style thumbstick and four lit buttons in the SNES diamond, known by colour (red, yellow, blue, green), plus Start, Select and Menu. No touch screen.
- **Audio:** a mono speaker and a microphone, voice quality.
- **Battery life first:** hours of play, days of standby.
- **Storage and updates:** micro-SD for ROMs and data; firmware and app updates over the air.
- **Radio:** 2.4 GHz LoRa between FH1 devices (messages, multiplayer).

## Status

**First hardware milestone:** the first FH1 is built and runs its own firmware: the screen, the lit buttons, the
stick, L1 and R1, sound in and out, the micro-SD card, the battery and charger, the clock and the motion sensor. The
LoRa radio is not fitted yet. Apps and their assets install on the SD card.

The firmware started on a **Guition ESP32-4848S040**, a dev board with similar hardware (ESP32-S3, PSRAM, a
screen, SD, sound). It still builds and runs there for development, but it is not a target: once the FH series
matures it is no longer supported. Bluetooth controllers connect through an ESP32 bridge (`bridge/`). Releases and
what each added: `CHANGELOG.md`.

## Ideas

Future ideas and pending work; each leaves this list when it lands.

- **Asset import toolkit (SDK):** offline tools that fit a sprite sheet or sound from any source to the FH1. They check a sprite set has the frames an app needs (isometric or plain 2D), check audio and downsample or convert it, using ffmpeg or ImageMagick when installed. They build on `firmware/tools/fh1art.py` and `firmware/tools/fh1sfx.py`.
- **2D → isometric converter:** a best-effort tool that turns plain 2D sprites into isometric ones.
- **Game engine in the SDK:** the isometric engine (`firmware/apps/packages/taticas-da-ilha/main`: maps, units, four views, scenery animations, art packs, effects) as a firmware module offered through the SDK, so games share one copy.
- **Theme and sound packages:** themes and voices as installable packages (the palette, the look's pictures as
  art, the sounds as a bank) listed in the Temas app beside the built-in ones, with a live preview; footer chips
  and status icons drawn by the look too.
- **Ritmo:** the player's avatar dancing beside the lanes as the song goes, its moves on the beat and on each hit.
- **Simulator:**
  - faster in the browser;
  - the micro-SD card and Wi-Fi.
- **FH1 hardware:** the LoRa radio; a third GPIO expander on the second board for the camera and later modules; a
  screen module with its TE line out, to end tearing (`hardware/open-questions.md`).
- **Táticas da Ilha:**
  - difficulty that adapts to the player;
  - the shadow villain (he first shows himself when the island grows: a hero's body in dark violet) fought as
    the game's last boss, his own art and attacks;
  - something new for the party in fase 3, as the fourth hero is in fase 2;
  - bosses with skills of their own and sizes beyond twice (a boss's own entrance and attacks, drawn for it);
  - spells with art of their own at each tier;
  - Mythlit (the rainbow crystal spirit, its sheet already in `assets/packs/ragnarok-enemies/`) somewhere: a rare
    creature, or the Elementals' guard;
  - the fase 3 Elementals with art of their own (the fase 2 spirits' kind).
- **Construção Legal:**
  - more to stack: a storey on houses beyond the 2 x 2 one, on the smithy;
  - more moving things: smoke from houses with a chimney, water, people in the village;
  - with friends: what each one built kept as theirs (only they, or the world's owner, remove it).
- **Probe tools (an app):** a logic probe and frequency counter on a pin, a logic analyzer (8 or 16 pins captured
  through the S3's LCD_CAM into PSRAM, tens of MHz in bursts) and an audio-range oscilloscope (the ADC by DMA, about
  80,000 samples a second, 0-3.1 V; other ranges need an input stage). Needs an SDK capability that grants a few
  designated pins to an app, and a small probe header (the FH1 board has almost no free GPIOs).
- **Users: management and sync between units** (decided, not built): per user, each app's data with its size
  (delete one, copy or move it to another user); an owner's overview (role, PIN, controllers, data, last played,
  last backup and sync); data left by users no longer there; remove all visitors, and an optional expiry. A
  user's signed profile names the unit they were made on, the only one holding their PIN; another unit's owner can
  copy a nearby user (a clone there: no PIN, drifting from the original until synced by hand) or bring a clone's
  data up to date, pull only: authorised by the user's PIN checked at their unit (or a confirmation on the other
  unit's screen), one time for the whole user's data, the newer side shown and chosen, the version replaced kept to
  go back to. SD backups restore as a clone, or move a user's home to a new unit (a lost one). Today a saved state
  can be put into a user's folder by hand (`POST /fh1/state`, `firmware/docs/users.md`).
- **Doom:**
  - music (the WAD's MUS songs through an OPL synthesizer on the audio stream);
  - saved games and the menus on the FH1's keys, a WAD picker;
  - play with friends over the network;
  - faster: the masked walls and sprite clipping, the SD card at 40 MHz.
- **PrBoom as the FPS engine for our own games:** a game is a WAD (our maps, art and sounds; monsters and weapons
  changed through DeHackEd and MBF) on the installed Doom engine, shared by every game, each a package of its own in
  the launcher. Needs a converter from our art to Doom's graphics and palette, a WAD build step in `firmware/tools`,
  and the game package that names its WAD. Doom's limits stay: 2.5D, no rooms over rooms; new mechanics mean engine
  code (GPL).
- **A bridge between units:** a bridge stays with the unit using it until that one lets go or goes quiet; another
  unit that remembers it is told it is busy ("in use by another FH1") instead of taking it over (two units that
  remember one bridge take it from each other in turn today).
- **Isometric engine:** ground under a floating slab (a cell with a column and a slab over it), and a shadow
  on it.

## Layout

| Path | What |
|---|---|
| `hardware/README.md` | The hardware files, and which parts have arrived |
| `hardware/requirements.md` | Features turned into hardware requirements |
| `hardware/architecture.md` | Block diagram, buses, power tree, GPIO budget, power budget |
| `hardware/parts.md` | Parts list |
| `hardware/layout.md` | Mechanical plan: the two boards, what goes on each face |
| `hardware/wiring.md` | GPIO map, MCP23017 pin allocation, power rails, routing rules |
| `hardware/layout/board-render.html` | The layout drawn: both faces of both boards, the side section, parts as placed (open in a browser) |
| `hardware/layout/concept-v1-*.png` | 3D renders of the V1 build (front, laid open, back), made by `concept-render.html` (open it in a browser; buttons switch the view) |
| `hardware/modules/` | Module notes: dimensions and pinouts read off the sellers' drawings |
| `hardware/open-questions.md` | Decisions, and the questions still open |
| `firmware/PLAN.md` | Firmware design: boards, devices, interface, packages, emulators, music, bridge, users |
| `firmware/docs/sdk.md` | The SDK guide: writing apps and games for the FH1, the isometric engine, testing, limits |
| `firmware/docs/videos.md` | Vídeos, the video player: making videos on a computer (`fh1video.py`), the .fhv file, picture and sound in step, testing on the PC |
| `firmware/docs/doom.md` | Doom (PrBoom) as a package: its WAD from the SD card or over the network, how it runs, its speed, development |
| `firmware/docs/arcade.md` | The arcade games ported from E-OS (Ritmo, Corrida 7, Ataque Galáctico, Plataformas, Esquadrão Vetorial, Defesa da Torre, Masmorra): how each plays, what changed from the original, the shared arcade engine, testing on the PC |
| `firmware/docs/construcao-legal.md` | Construção Legal, the exploration (and building) game: its world, friends in one world over the network, sounds, drawing, development |
| `firmware/` | The firmware (ESP-IDF v6.1): build, flash and app notes in `firmware/README.md` |
| `bridge/` | The Bluetooth bridge's firmware (ESP32 + Bluepad32) |
| `simulator/` | The web simulator and the site: the FH1 firmware on esp32sim in the browser |

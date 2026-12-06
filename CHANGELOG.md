# Changelog

Releases of the FH1 firmware and its apps, newest first. Each is a tag (`vX.Y.Z`) on `main`.

## 0.12.1 (2026-12-05)

Fixes for 0.12.0 as it ran on the FH1, and the simulator's controls.

- **The arcade games no longer crash** on their first sound. The package loader turned a pointer one past the end
  of a section (the end of a loop over the games' tone cache) into 0; the firmware now maps it to that end. No
  package changes: install the firmware.
- **Console uploads say why** one is refused (no SD card, not enough room, a folder or a write that failed) instead
  of "connection lost": the page checks each file before sending it, the FH1 reads off a refused body before
  answering, and a dropped upload says how far it got.
- **The web simulator's controls** follow the built FH1's wiring: every button on its own pin, the lights lit
  while held, L1 and R1 (drawn past the board's edges, on Q and E), the stick the right way round.

## 0.12.0 (2026-12-05)

A video player; seven arcade games ported from E-OS (github.com/emir173/esp32-console, MIT) on new shared engine
parts; the system's sounds for games' events (SDK 0.15); one filter for every stick.

### Vídeos 0.1.0

- **A video player** for `.fhv` files on the SD card (`videos/`): Motion JPEG pictures with 44.1 kHz sound, the
  picture kept in step with the sound, each video resumed where its user left it.
- `tools/fh1video.py` converts any video (through ffmpeg) and shows, plays or exports an `.fhv` on the PC.
- The console takes uploads up to the card's free space (no 64 MB limit), puts `.fhv` files in `videos/`, and its
  file pickers no longer filter by type (phones can pick any file).

### SDK 0.14 and 0.15

- **0.14:** the sound stream (`fh1_sfx_stream_*`: a long sound mixed with the effects, its played count a clock),
  keeping the screen awake (`fh1_keep_awake`), listing folders (`opendir`, `readdir`, `closedir`).
- **0.15:** the system's sounds for a game's events (`fh1_sound(FH1_SND_*)`: start, pause, score, level, win, lose,
  hit, error...), short tunes in the voice of the theme in use; the system sounds' setting is now off, low or high.
- **0.15:** `fh1_pad_stick`, the left stick before and after the firmware's filter; more maths (`fmodf`, `powf`,
  `hypotf`...).

### Sticks

- **One filter** for the FH1's stick and the bridges' controllers: the centre followed while the stick rests,
  smoothing that lets a flick through, a round dead zone, direction keys by angle with hysteresis.
- Teste de tela 0.3.0: the stick mode (the raw trail, the centre, the steady point, the keys).

### Arcade games

Each keeps the original's rules, levels and numbers, drawn doubled with sharp text, on the FH1's buttons, lights
and rumble, its records per user (`firmware/docs/arcade.md`):

- **Ritmo:** four lanes on the colour buttons, three songs.
- **Corrida 7:** a Mode 7 race against rivals; the records are lap times.
- **Ataque Galáctico:** a space shooter, its waves, bosses and power-ups.
- **Plataformas:** three platform levels; their map editor as `tools/editor.html`.
- **Esquadrão Vetorial:** a wireframe 3D space battle.
- **Defesa da Torre:** tower defense, nine maps in three lands, 45 waves.
- **Masmorra:** a dungeon crawler, floors made anew, spells, a merchant, three bosses; each floor's start saved per
  user.

### Engine

- `mode7.c` (a perspective floor), `w3d.c` (wireframe 3D), `lowres.c` (a 160 x 120 canvas shown doubled), `tone.c`
  (buzzer notes and melodies), `arcade.c` (pause menu, end box, records per user), and one PC host for every game
  (`engine/host`).

## 0.11.0 (2026-11-29)

Rumble on the players' controllers (SDK 0.13); Táticas da Ilha's creatures never met, worn gear in the shop and
damage shown as its base; the RPG sounds back at full rate on units with an SD card.

### SDK 0.13

- **Rumble:** `fh1_pad_rumble` drives a player's controller's two motors (through its bridge: DualSense, DualShock 4,
  Xbox, Switch Pro); the engine's `fx_rumble`, and every screen shake rumbles by its strength.

### Táticas da Ilha 0.16.0

- **Creatures never met** show as "??????" ahead (their colours and levels kept) until the party meets them; the
  creatures the shadow calls in the island scene are not counted.
- **The shop:** worn gear in the sell list ("em uso"), Desequipar to take it off a hero; owned counts bag and worn.
- **A battle not won yet** lists its first wave only: the second stays a surprise. A hero whose weapon is taken off
  fights bare-handed ("Sem arma") with their own damage.
- **Damage shown as its base** (the lowest of a roll) on the target's card, the lists, the shop and the attributes.
- **Rumble** on shakes, blows landing (harder at the top of the roll), heroes hit and falling.

### Other packages

- Duelo 0.4.2: rumble on hits, blocks and parries. Construção Legal 0.11.1: SDK 0.13 (the engine's rumble).

### Sounds

- **rpg-sfx 3 in two builds:** `rpg-sfx_3.fpk` at 44.1 kHz (4.7 MB) for a unit with an SD card, and
  `rpg-sfx_3-22k.fpk` at 22.05 kHz (2.3 MB) for one without (the simulator's). Táticas keeps a battle's sounds at
  half rate in memory from the full-rate bank.
- Tools: `fh1sfx.py --rate`, `fpk.py pack --version`, a sound recipe's `"variants"` packed by `build-packages.sh`.

### Repository

- The downloaded asset archives and sheets stay out of the repository (only the extracted packs and pools).
- Hardware: the bench-test checklist, the buck-boost's power-save pad measured, the charger's protected output and
  its charge current.

## 0.10.0 (2026-11-28)

The first FH1 board runs (the first hardware milestone); sleep and switching off; the button lights in the games
(SDK 0.12); users' settings and backups; Táticas da Ilha's spells on the lights and its island scene; Construção
Legal's day and night, tents and colours.

### The FH1 board

- **The first unit is built** and runs its own firmware: the ST7789 screen at 40 MHz, the lit face buttons, L1 and
  R1 on two MCP23017s, the stick, ES8311 sound and microphone, a 4-bit micro-SD, battery and charger, the clock and
  the motion sensor. The LoRa radio is not fitted yet. Wiring, layout and renders as built (`hardware/`).
- **Its own controls as a gamepad** (the FH1 in the controllers' list); the controller test takes every key.
- **Doom on it:** 43 to 51 fps in Freedoom's timed demos (26 in demo3).
- The Guition stays the board the firmware started on: built for development, not a target.

### System

- **Menu** goes back to the system from any app, asking before it closes a game (a warning over a full-screen
  app's frozen picture, a dialog over a windowed one); apps never see Menu.
- **L1 and R1** (SDK 0.11): menus, views and pages; the emulators' options moved to them.
- **Installer:** the SD card first when one is in, uninstalling can keep the saved data, the available packages'
  state (new, update, installed).
- **Sleep and switching off:** dim after 1 minute without keys on the battery (3 on USB), dark after 3 (10 on USB):
  the lights off, a full-screen app frozen, any key wakes it and does nothing else. On the cell the FH1 board then
  rests (light sleep: panel, amplifier, stick and lights off; a button wakes it) and switches off after 15 minutes
  dark (deep sleep: a button starts it again); not while Bluetooth bridges run, never during a transfer. System >
  Switch off (Desligar) does it at once, through the same shutdown as a restart (the app closes and saves, the
  windows close); a firmware update not yet confirmed is confirmed first, so it stays.
- **Users:** each user's theme, language, sounds and volume follow them (kept in their folder, put back when they
  become player 1); backups carry the user's whole folder (saves, apps' data, settings); removing a user asks twice
  and keeps them first (Bring back in the Users menu).
- **Sound:** a game's sound effects play over the music (mixed into it, one clock for the output) instead of
  breaking it up.
- **Console:** `delete_music` removes a music file.

### SDK 0.12

- **The button lights' timing:** blink, patterns, sequences, and cues timed by the firmware against the presses
  (hit, early, late, wrong, miss, with the offset); `fh1_lights_shown` for boards without lights; dev commands
  `!lblink`, `!lpattern`, `!lcue`.

### Táticas da Ilha 0.15.0

- **Spells on the button lights, level by level:** level k is k lights in a row (a level 3 spell, 1 + 2 + 3), a
  face button at random each; a miss casts the last level completed (level 0 the least). Power and PM are the
  level's share of the spell's (Fogo at a top level of 3: 1 to 4 PM), "Perfeito!" at the top; each level reached
  grows a glow and an aura round the caster. Windows by difficulty (chosen on the title).
- **Criticals and defence** from hero level 5: a light at a sword's blow and at a bite, no sign but the light.
- **The island scene** at the end of fase 1, fuller and slower: the heroes cheer until a button, the summary, the
  ground shaking, the island growing, the shadow powering up and calling a creature of each realm's second fase,
  the heroes cornered, the fourth hero's portal and the walk out.
- **Tests** (the Konami code on the title): unlock everything, a quick battle, the test field, the showcase, and
  Último golpe (the boss of the last fase 1 at its last blow, the scene after it).
- L1/R1 turn the view.

### Construção Legal 0.11.0

- **Day and night:** a 5 + 5 minute day kept by the world's owner, a clock in the corner; night darker and bluer,
  windows and camp fires glowing; sleeping in a bed at night skips it when everyone sleeps.
- **Tents:** a tent is slept in at night; four make a pavilion, walked into and out of from any side (a bed and a
  carpet inside). **Camp fires** of wood or stones.
- **2 x 2 houses of any colours:** each side takes one of the four houses' colours.
- **The button lights while building** (red where it may build, blinking when refused; L1/R1 with variants);
  outside, red lit where red does something. The build bar fits the screen.

### Other packages

- Duelo 0.4.1 and Teste de tela 0.2.1: the face buttons by colour. Doom 0.1.1: L1/R1 strafe.

### Engine and tools

- `fx_night`, `fx_glow_draw`, `ui_clock`, `interior_origin`; `fart_extend_more` (up to four added packs at once);
  long banner lines in the small letters.
- `fh1model.py`: per-side materials (a building's sides in four colours), tents; `fpk.py` reads the SDK version
  from `fh1_sdk.h`; `elfcheck.py` takes exports by name.
- Host tests: the light cues answered by script (Táticas' `cues`), `tents.script`, `chain.script`, `lasthit.script`.

### Simulator

- The FH1 board's firmware boots in the browser: the S3's SD host is modelled with no card in it, so the card
  probe fails at once instead of stalling the boot.

## 0.9.0 (2026-11-18)

Doom on the FH1, and SDK 0.10 for porting C games to it.

### Doom (new, 0.1.0)

- **PrBoom as a package** (retro-go's prboom-go, GPL-2.0+): Doom, Doom II, Final Doom or Freedoom from their WADs.
  31 fps on the Guition in the timed demo; normal play is capped at 35 by the game itself.
- **The WAD:** the web console's Upload takes `.wad` files (up to 64 MB) into a `wads` folder. Doom finds them on
  the SD card or in internal storage. A unit with no card reads its WAD over the network from a computer
  (`firmware/tools/fh1wadserve.py`).
- **Sound effects** come straight from the WAD (8-bit). No music yet.
- **Speed** in Freedoom's timed demos: 31 to 34 fps on the Guition (14 in demo3's large map); 28 fps on a unit reading
  its WAD over Wi-Fi.
- **Big maps after another level:** the tables live in an arena of their own, so a new level's large tables find room.
- **Development:** the dev commands `fps` (where a frame's time goes), `mem` and `timedemo`, and
  `tools/fh1doombench.py`, which runs timed demos on a unit and stops at the first stall, error or restart.
- **Ships as a download** with the release. It is not installed in the simulator, which has nowhere to get a WAD
  from. Guide: `firmware/docs/doom.md`.

### SDK 0.10

- **Full screen in 256 colours** (`fh1_screen_open8`, `fh1_screen_palette`): the app draws a byte a pixel. The
  firmware shows the rows that changed, through the palette, on the other core while the next frame is drawn.
  `FH1_FRAME_SHOW_REDRAW` is for apps that draw every pixel again.
- **8-bit sound effects** (`fh1_sfx_play8`): half the memory of 16-bit ones.
- **More of the C library** for ported games, and `heap_caps_malloc` / `_realloc` / `_free` / `_get_free_size` to
  keep small blocks out of internal RAM.

### Firmware

- **Crash dumps over Wi-Fi:** `GET /coredump` on the dev console, for units without a serial port.
- **SD card:** seeks in big files use a table of their clusters (FatFs fast seek) instead of walking the FAT.

## 0.8.0 (2026-11-17)

Táticas da Ilha grows: new creatures and bosses, islands up to three times as wide, battles in two moments from
fase 2, a party of four and a shadow behind it all. Network play between units (SDK 0.9) and Duelo with players'
avatars; packages installed as they upload; the FH1 board's display at 80 MHz and the Guition without tearing.

### Táticas da Ilha (0.13.0)

- **New creatures** (from Ragnarok Online sheets): a crystal spirit per realm (Rubylit, Sapphilit, Esmeralit,
  Topalit) and, from fase 2, a big one (Golem de Fogo, Titã de Gelo, Golem, Titã do Vento). Each realm's creatures
  are a pack of their own, loaded for its battles only.
- **Bosses by fase:** the Rei Slime in his lake (fase 1), the realm's spirit in its den (fase 2: Ifrit, Ondina,
  Árvore Ancestral, Sílfide), the Elemental in its shrine (fase 3).
- **Bigger islands:** fase 2's grow to 24 × 24, fase 3's to 36 × 36, with ground of their realm the heroes cannot
  cross: rocky hills (Terra), lakes or ice (Água), lava pits (Fogo), winding chasms (Ar).
- **Battles in two moments** from fase 2: the first wave on a small island; once it is down the island rises from
  the sea to its full size and the second wave teleports in at its far side (a boss battle: the boss with it).
- **Fase 2 opens once every realm's fase 1 is cleared.** Clearing the last one plays a scene: the island grows, a
  shadow steps out of a portal and calls creatures, the hero left out of the party comes through a golden portal
  and takes the party away. From then on the party has four.
- **Guarda** (hero level 5): the hero kneels and takes half damage until its next turn.
- **Title:** Continuar, or Novo jogo (asks first: it erases the saved game).
- **The summary** fits four heroes and many creatures.
- Battle sounds held at half rate in memory (0.9 MB of PSRAM instead of 1.9).

### Duelo (0.4.0)

- Fighters dressed as their players' avatars; play between two units over the network.

### Construção Legal (0.9.3)

- **Friends in one world:** each user's world hosted while they play, guests joining over the network, player
  colours and names, arrival through a portal in their colour; sounds. Guests no longer lag.

### Platform

- **SDK 0.9:** the players' looks (`fh1_user_look`) and network play (`fh1_net_*`; `tools/nettest.c` plays the other
  side from a PC). Wi-Fi stays awake during network play.
- **Packages installed as they upload** (`POST /fh1/install`: no copy kept; the old version's files go first when
  room is short); `op du` shows what fills a folder.
- **Saved states between units:** `POST /fh1/state` puts a user's app data on a unit over Wi-Fi.
- **Engine:** `fart_extend` / `fart_shrink` add another art pack while it is needed; the isometric layer is windowed
  for big maps, and islands can grow and rise during a battle.
- **Tools:** `fh1art.py` makes creatures from rip-layout sheets (`fh1art.py creature SHEET`) and from any sheet by
  numbered frames (`fh1art.py frames SHEET OUT.png`), recolours them to another realm and writes per-realm packs.
- **Sound pool rpg-sfx 2:** 22.05 kHz, 4.7 MB down to 2.3 (room on a unit with no card).
- **Display:** the FH1 board at 80 MHz (SCK/MOSI on SPI2's IO_MUX pins), up to 60 frames a second; the Guition
  without tearing. Teste de tela and `tools/fh1bench.py` measure both.
- **PSRAM and flash at 120 MHz** on every board; updates erase as they write.
- **Network names by board** (fh0, fh1, a1s, wroom). Bridges b14: controllers reported to the FH1's log; a bridge
  on a poor Wi-Fi link moves to BLE and stays there.
- **Dev console:** several files uploaded at once; internal RAM: three task stacks trimmed (4.5 KB).
- **Hardware:** L and R on the back of the FH1 board.

## 0.7.0 (2026-11-14)

A new game, Construção Legal; Táticas da Ilha in eight facings with effects and a showcase; one engine shared by
both; more internal RAM; and a simulator about two thirds faster in the menus.

### Construção Legal (new, 0.8.1)

- **An isometric world to walk and build in:** a fixed 128 x 128 map with forests, a river, roads and a village;
  the protagonist walks in eight directions, runs, climbs stairs onto castle walls and goes inside buildings.
- **Build mode (X):** roads, houses, a smithy, a mill, castle walls, towers, stairs, trees and fields, each with its
  variants, on the cell he faces (green where he may, red where he may not), with a ghost of what it makes. Held, A
  builds on along a row. Buildings join into any shape: long houses, big houses with an upper storey, keeps,
  castles of three levels. Select turns a building; the view turns too. Changes are kept and replayed on loading.
- **Ships with the release** and is installed in the simulator. Guide: `firmware/docs/construcao-legal.md`.

### Táticas da Ilha (0.10.3)

- **Eight facings:** the heroes are drawn in all eight; units turn an eighth at a time and face targets off the axes.
- **Water by its depth:** shallow next to land with a swell along the shore, deep and dark further out.
- **Effects:** a sword's slash, an arrow's burst, claw marks and one spell effect per element, with a rune circle
  under the caster.
- **Knocked-out heroes** kneel, head bowed; XP goes only to the heroes standing; the summary plays each creature's
  death and a levelling hero cheers.
- **The cutaway:** a unit behind taller scenery shows through it.
- **The heroes' showcase** (the Konami code on the title): each hero shows its attack and spells, with a whirling
  portal in the realm's colour.

### Engine and tools

- **One shared engine:** art packs, the in-game interface, effects, flags, portals, interiors and view turns live in
  `firmware/apps/engine`, used by both games.
- **`fh1art.py`:** drawn art with soft edges, roads and rivers painted to meet, spun and turning frames, kneeling
  poses; **`fh1model.py`** (new) builds simple 3D models (castle walls with brick seams) into art packs.
- **`fh1dev.py`:** an install waits for its own package's result.

### Firmware

- **More internal RAM:** the firmware's large static tables live in PSRAM. On the Guition, ~58 KB stays free at idle
  (was 30) and ~68 KB in a Táticas da Ilha battle (was 16).

### Simulator

- **Faster:** sound no longer makes the emulator check its devices every 256 cycles; the transmitter has a deadline
  instead. In Firefox the menus run at about 50% of real time (was about 30%), games about 10% faster, with the same
  sound.
- **Scripts:** `press NAME` accepts only the board's own keys; an unknown name is an error.

### Hardware

- **Display speed** in `hardware/architecture.md` as built (40 MHz SPI, about 30 fps for full-screen motion), and two
  open questions: 80 MHz SPI, and a third GPIO expander on the second board with an 8-bit parallel display.

## 0.6.0 (2026-11-11)

Themed notices and livelier themes, packages named without the publisher, and a faster game in the simulator.

### Interface

- **The transfer notice** (an upload or a package install) is a window of the theme in use: its frame, its opening,
  its decorations and motes.
- **Garden:** the butterfly roams the whole window and rests on flowers; a bee visits the flowers too, staying
  longer and wobbling after a few seconds.
- **Command:** the spark sets off from a random point of the window each time.
- **Poke Gen1** and **Poke Gen2** are the Gen 1 and Gen 2 themes' new names.
- **Temas** is in the System menu only, before About.

### Packages

- **Ids without the publisher:** `taticas-da-ilha`, `duel`, `hello`, `rpg-sfx`; the publisher goes in the
  manifest (`"publisher": "org.fh1"`). Package files are named `<id>_<version>.fpk` (`taticas-da-ilha_0.9.0.fpk`).
- **Updating keeps everything:** on the first start, installed apps, asset packages and every user's saved data
  move to the new ids; an old package installs under its new id. The installer refuses a package whose id is
  already installed from another publisher.

### Boards

- **Guition:** native mode is 320 x 320 at 1.5x, the FH1 screen's proportions.
- **The boot log** says why the last reset happened.
- **For developers:** `build-board.sh guition OUT psram120` builds the Guition with PSRAM and flash at 120 MHz
  (opt-in; releases stay at 80 MHz).

### Simulator

- **Faster in games:** blocks of code that become busy after the start (a game's) are now compiled once there is
  room, instead of staying interpreted: Táticas da Ilha runs about a third faster.
- **Fixed:** the simulator's README listed the old keys; I J K L are the face buttons.

## 0.5.2 (2026-11-11)

0.5.0 and 0.5.1's site and downloads go out.

### Releases

- **Fixed:** the packages' build stopped installing Pillow and numpy (Ubuntu's package mirror failed from GitHub's
  build machines, every other download working), so neither 0.5.0 nor 0.5.1 was published. It now asks the mirror
  over IPv4, and if that fails installs them from PyPI into ESP-IDF's own Python (`FH1_PYTHON` tells the art and
  sound tools which Python to use). This release carries 0.5.0's and 0.5.1's changes.

## 0.5.1 (2026-11-11)

The simulator's keys follow the buttons on screen, and 0.5.0's site and downloads go out.

### Simulator

- **Keys:** I J K L are the face buttons, laid out as on screen: I is X (top), J is Y (left), L is A (right), K is
  B (bottom). Suggested in issue #1.

### Releases

- **Fixed:** 0.5.0's build stopped when a package mirror failed to answer, so its release and site were not
  published; the build now retries the download. This release carries 0.5.0's changes.

## 0.5.0 (2026-11-11)

Táticas da Ilha 0.9: a map that spins and changes, bosses that arrive, grander spells; an SDK guide and an
end-to-end test suite for games.

### Táticas da Ilha

- **The map spins:** Select (or R1) turns the battlefield a quarter round the cursor, L1 the other way; the cursor
  stays in place and the D-pad keeps moving it as on screen.
- **Water and lava ripple**, a wave rolling across the sea.
- **Bosses arrive** once their minions are down: a rumble and a growing shadow, then the Alpha drops from the sky
  and the ground cracks round it, the King Slime lands and bounces, an Elemental descends in a swirl of its element.
- **Spells grow with their caster** (tiers at levels 5 and 10): bigger bursts, heat and water waves over the
  screen, lightning's negative flash, shakes; Rocha drops rocks that shatter, more of them and cracking the ground
  at higher tiers.
- **Creatures stand out** from their realm's ground, in their element's colours.
- **Fixed:** the heroes on the title and the party card no longer stop on a still frame before they turn.

### Interface

- **Temas** is also in the System menu, before About.

### For developers

- **The SDK guide**, `firmware/docs/sdk.md`: how apps are built, packed and run, the API by version, the example
  apps, the isometric engine, testing, debugging, rules, known issues, limits and how to change the SDK.
- **The isometric engine** (in Táticas da Ilha's package): four views with a spinning turn; scenery that changes
  with a transition (breaking, dropping, rising and sinking, fading, teleporting); floating and bobbing tiles;
  tile animations; cracks and dropped objects that shatter (looks only); full-screen effects; a layer check.
  `fh1art.py` makes a tile's ripple frames (`"tile_anims"`).
- **Tests:** a test battlefield (dev `test REALM`) and `host/suite.sh`, end-to-end groups (views, water, scenery,
  float, effects, spells, overlays, boss, colors, stress, regress) that run on the PC in seconds or on the FH1
  with `--device`, failing on stray writes, layer mismatches and crashes.
- **Flashing:** the full release image erases the device's settings; `firmware/README.md` shows how to update and
  keep them.

## 0.4.0 (2026-11-11)

Themes: two new looks with animated frames, a Temas app to switch them live, system sounds in each theme's voice.

### Interface

- **Temas** (Apps): lists the themes, the one in use marked and under the cursor; A uses a theme at once, with no
  restart (the console's `!theme` too). System sounds are switched on and off there as well.
- **Hex:** an early-warning console in amber on black: chamfered corners, a honeycomb desktop, the title on a band
  of warning stripes that run in the window in focus, red messages and questions, a hexagon cursor.
- **Garden:** wooden frames with a vine and leaves, a flower on each corner, a sign for the title, a lawn. A window
  fades in while the vine grows round it and its flowers open; the flowers sway and a butterfly flits between them.
- **Command:** steel plates, corner brackets with status lights, a lit tab, a grid. A window builds itself
  (brackets fly out, plates close, the glass lights up behind a scan line) and takes itself apart when closed; a
  spark runs along its line of light.
- **System sounds** (off at first): moving, choosing, going back, a message, a notice and a window opening, in the
  theme's voice: soft blips (Gen), square-wave ticks and a two-tone warning (Hex), marimba and birdsong (Garden),
  clicks, sweeps and a servo (Command).

### For developers

- `firmware/docs/themes.md`: how themes are drawn and animated, what motion costs, and how to add one.
  `firmware/tools/lookpreview.c` renders a look on a computer.

## 0.3.4 (2026-11-11)

The simulator stays up: its JIT no longer runs a browser out of executable memory.

### Simulator

- **Fixed:** after a few loads the simulator could stop at the boot screen with the console full of
  "[jit] compilation failed: out of memory". Every hot block was a WebAssembly module of its own, nearly ten
  thousand in a minute and a half, more than a browser lets a page hold. The JIT now compiles at most 2,000 live
  modules, and at the first out-of-memory error stops for good with one line in the console, the blocks already
  compiled still running. Measured on the FH1 firmware, the cap also boots twice as fast as compiling everything.
- **Restart** and **your own firmware** start a fresh worker, so compiled code is freed with the old one.
- **Twice the real size:** the FH1 is drawn at 2 times its 80 mm (as wide as the window allows).

## 0.3.3 (2026-11-11)

Táticas da Ilha does less than half the work for the same picture, and the simulator shows the FH1 larger.

### Táticas da Ilha 0.8.2

- **The menus' background** (night blue with a diamond grid) is painted once and copied, instead of computed for
  every pixel of every frame: it was 82% of the game's own work on the title screen. **Menu boxes** draw by rows,
  without tests per pixel. The title screen runs 58% fewer instructions, pixel for pixel the same.

### Firmware

- **Apps' code address in the log** (`text at ..., linked at ...`): with the app's unstripped ELF, a crash or a
  profile inside an app reads as its functions and lines (`firmware/README.md`, "Reading a crash or a profile").

### Simulator

- **The FH1 at 1.5 to 2 times its real size**, as large as the window allows, with every screen pixel the same size
  (a whole-number nearest-neighbour blow-up, then a smooth scale to the screen's own pixels).

## 0.3.2 (2026-11-11)

The simulator loads on GitHub Pages again, and games and boot cost less.

### Simulator

- **Fixed:** the simulator stopped at "source array is too long" on GitHub Pages: the host compresses the
  downloads, and the page sized its buffer from the compressed length.
- **Faster boot:** ESP-IDF's busy-waits at boot (clock and radio calibration, the second core's start) pass their
  time without running their loops (esp32sim's new fast delays).

### SDK

- **Frames send only what changed:** an app's frame copies and reports only the rows that differ from the last one,
  compared a word at a time, so a still game screen costs nothing on the FH1's display.
- **Text:** `fh1_px_text` draws glyphs that lie wholly on screen without testing each pixel.

On the simulator's Táticas da Ilha title screen the firmware runs 24% fewer instructions (891 M against 1,169 M over
boot and 13 s of the game) and sends a tenth of the pixels.

## 0.3.1 (2026-11-11)

Less work for the same picture: on the FH1 board, and three times faster in the simulator's idle menus.

### FH1 board

- **The screen gets only what changed:** while the UI owns it, each 20-line band carries just the rectangle
  drawn since the last frame (a blinking cursor costs its own pixels, not 320 × 240 thirty times a second);
  full frames while a full-screen program draws directly (`fh1_board_direct`, switched by `fh1_ui_pause`).
  `fh1_board_changed` reports rows drawn directly, as the POST screen does.
- **Status bar:** each icon, the battery and the clock's colon are restyled only when they change.
- **Boot:** no 8 MB PSRAM memory test.

On the simulator's idle launcher the firmware runs 62% fewer instructions (167 M against 437 M over boot and
9 s idle) and sends ten thousand pixels where it sent about 27 million.

## 0.3.0 (2026-11-11)

The simulator as a showcase: the FH1 drawn to scale, played through its own buttons.

### Simulator and site

- **[The simulator](https://acesso.github.io/fh1/play.html)** draws the FH1 to scale (80 × 120 mm, the layout's
  positions) with the real screen inside. Its buttons reach the firmware as on the hardware: A, B, X, Y, Start and
  Select through the MCP23017, the thumbstick through the ADC, Menu through GPIO0. The button lights follow the
  firmware's LEDs, and the sound plays through Web Audio. 🛠 opens the details: speed, restart, your own firmware
  image, the UART0 console.
- **Landing page:** the live 3D view of the V1 build, with its own copy of three.js and the static render as a
  fallback without WebGL; the toy FH1 to scale; Connectivity (Wi-Fi, Bluetooth LE, 2.4 GHz LoRa).
- **esp32sim** (`simulator/esp32sim.patch`): board keys and indicator lights in the board interface, the page
  messages `press`, `adc` and `lights`, and `press NAME` for board keys in scripts.

### Firmware

- **UI:** LVGL 9.6's per-flag setters and a 10 s limit on scrolling text; the console no longer fills with LVGL
  warnings, which cost time on the device and much more in the simulator.

### Builds and releases

- **CI runs on release tags only:** a tag builds the firmware for both boards, the packages and the site, creates
  the release and publishes the site.

## 0.2.0 (2026-11-10)

The firmware for the FH1 board itself, and the FH1 in the browser.

### FH1 board

- **Chosen at build time** (`sdkconfig.defaults.fh1`, `tools/build-board.sh fh1`): the ST7789 screen at 320 × 240
  over SPI2; A, B, X, Y, Start and Select with their lights on MCP23017 #1; the amplifier on #2; the thumbstick on
  ADC1; Menu on GPIO0; the PCF8563 clock.
- **Console:** an empty command is ignored, so scripts can end a line of keys with `!`.

### Web simulator and site

- **[acesso.github.io/fh1](https://acesso.github.io/fh1/):** the FH1's page in Portuguese and English, in dark,
  light and auto themes, with feedback through GitHub issues (Bug, Sugestão, Outro).
- **The real firmware in the browser:** the FH1-board build with Táticas da Ilha and Duelo installed, on
  [esp32sim](https://github.com/mikroverk/esp32sim) compiled to WebAssembly with an `fh1` board model (`simulator/`).

### Builds and releases

- **CI** (`.github/workflows/pages.yml`): every push builds the firmware for both boards, the packages and the
  site. `main` publishes the site. Each release carries `fh1-firmware-fh1.bin`, `fh1-firmware-guition.bin` and
  the packages.

## 0.1.0 (2026-11-10)

The first tagged release: the firmware on the Guition dev board, with packaged games on an isometric engine.

### Platform (SDK 0.8)

- **Full screen for apps** (SDK 0.5): `fh1_screen_open`, a back buffer, `fh1_app_dir`, `fh1_px_text`.
- **Development commands** from the console to the running app (SDK 0.6): `fh1_dev_command`.
- **Asset packages and sound effects** (SDK 0.7): packages shared by apps (`"uses"`, `fh1_asset_dir`, on the SD
  card); an 8-voice mixer at 44.1 kHz (`fh1_sfx_*`); `tools/fh1sfx.py` builds sound banks; the RPG sound pack
  as `org.fh1.assets.rpg-sfx`.
- **The controller in pictures** (SDK 0.8): footers' button chips and `fh1_px_key` follow player 1's controller
  (the FH1's colours, Xbox and Nintendo letters, PlayStation shapes) and change with it.
- **Per-user data follows player 1** (SDK 0.8): a controller taken over by another user mid-game moves saves and
  settings to that user's folder.
- **Controller takeover:** any connected controller holding Menu for 3 s takes player 1, then asks whose it is.
- **Packages:** `tools/pkgbuild.sh` builds cleanly (no stale objects) and `tools/elfcheck.py` fails a build that
  needs a symbol the firmware does not export; uploads up to 64 MB.
- **Dev console:** valid UTF-8 always; ops `heap`, `data_list`, `data_copy`; stats pushes carry the device and app
  lists only when they change.

### Táticas da Ilha 0.8.1

- **Engine:** isometric maps with heights, a static layer, units with gear (weapons in hand, armour by part),
  styled drawing (shades, twice the size, falling over, fading), effects (projectiles, trails, sparks, lightning,
  rock spikes, whirlwinds); art packs built by `tools/fh1art.py`.
- **Game:** four elemental realms of 3, 6 and 9 battles with bosses and Elementals; heroes to level 15; gear in
  four levels per class; elemental weapons and armour; casters from fase 2; spells scaled by the staff; per-user
  progress; the shop on the party screen. Rules: `firmware/docs/taticas-da-ilha.md`.

### Fixed

- **Internal RAM ran out** (0 bytes at its lowest): console clients that went away kept their unsent data until
  TCP gave up, and Wi-Fi could borrow up to 32 + 32 buffers in a burst. Such clients are now closed (on a failed
  push, and by TCP keep-alive), Wi-Fi's dynamic buffers are capped (8 TX, 16 RX), and uploads write from one DMA
  buffer. Idle internal RAM went from ~21 KB to ~23–35 KB free; uploads no longer fail allocations.
- **Sounds over 1.5 s looped** (the mixer's position wrapped at 65 536 frames).
- **Crashes of packaged games** built from stale objects; a stopped app now frees its memory.

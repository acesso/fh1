# The FH1 SDK: writing apps and games

An FH1 app is a small ESP-IDF project, built into a relocatable ELF, packed with its assets into a package
(`.fpk`) and installed on the device. It calls only the FH1 SDK, a C header, plus a subset of the C library. This
guide covers how the parts fit, the build loop, what the SDK provides, the game engine you can reuse, how to test
without the device, and the rules, known issues and limits learned so far. It is written for people and for their
AI tools.

## How it fits together

```
your app (C)  ──includes──▶  fh1_sdk.h
     │ idf.py elf (elf_loader's project_elf)
     ▼
build/<name>.app.elf  ──tools/fpk.py pack──▶  <id>_<version>.fpk  (manifest.json, app.elf, assets/, SHA256SUMS)
     │ upload (console or SD card), then install
     ▼
/sd/apps/<id>/   ──launch──▶  elf_loader loads app.elf into PSRAM, resolves its symbols against the
(/int/apps/<id>/              firmware's table, calls app_main()
 without a card)
```

- **The API** is [`components/fh1_sdk/include/fh1_sdk.h`](../components/fh1_sdk/include/fh1_sdk.h): every
  function an app may call, by SDK version, with its comments as the reference.
- **The symbol table** is in [`components/fh1_apps/run.c`](../components/fh1_apps/run.c) (`s_sdk_syms`). It
  holds the SDK and the C library subset; the ELF loader adds its own small table. A symbol in neither fails to
  load: "can't find symbol".
- **The runner** (`run.c`) loads one app at a time. The app stays loaded while it has windows, timers or the full
  screen, and is unloaded when the last goes or when it calls `fh1_app_exit()`. Everything it asked for is undone
  then: windows, timers, sounds, gamepad motion, held keys.
- **The installer and launcher** are in [`components/fh1_apps/apps.c`](../components/fh1_apps/apps.c): packages
  from `/sd/packages` or `/int/packages`, checked (manifest, SDK version, checksums), unpacked into
  `/sd/apps/<id>/` when an SD card is in (it holds far more and reads about half again as fast: 10 MB/s against
  6.7 MB/s on the FH1), else `/int/apps/<id>/`; a copy on the other medium is removed. Listed in the APPS menu; the
  apps on a card show while it is in. `fh1_app_dir()` gives the app its folder, wherever it is.
- **Versions:** `FH1_SDK_MAJOR.FH1_SDK_MINOR` (now 0.15). A minor version only adds functions; a major one
  means rebuilding apps. The installer refuses an app built for another major, or for a newer minor than the
  firmware has. The table of what each version added is in [`PLAN.md`](../PLAN.md) ("App packages").

| Path | What |
|---|---|
| [`apps/packages/hello`](../apps/packages/hello) | The template: windows, buttons, a saved state, a setting, sound, users |
| [`apps/packages/duel`](../apps/packages/duel) | Duelo: a two-player game on the canvas, gamepads with motion, the players' avatars, network play |
| [`apps/packages/taticas-da-ilha`](../apps/packages/taticas-da-ilha) | Táticas da Ilha: a full-screen tactics game, the isometric engine, art and sound packs, a PC host |
| [`apps/packages/construcao-legal`](../apps/packages/construcao-legal) | Construção Legal: explore and build, alone or with friends in one world over the network, a PC host |
| [`apps/packages/screentest`](../apps/packages/screentest) | Teste de tela: a test card and the screen's speed (patterns, frames a second), for `tools/fh1bench.py` ([`display-bench.md`](display-bench.md)); the stick around its filter (`fh1_pad_stick`) |
| `tools/pkgbuild.sh` | Builds a package from scratch (art pack, ELF, symbol check, `.fpk`) |
| `tools/fpk.py` | Packs, checks, lists and uploads packages |
| `tools/elfcheck.py` | Checks that every symbol an app needs is exported |
| `tools/fh1art.py` | Art packs (`.fart`) from PNG sheets and Aseprite files |
| `tools/fh1sfx.py` | Sound banks (`.fsfx`) from WAV files |
| `tools/fh1dev.py` | Drives a device from the PC: keys, screenshots, stats, console ops |

## The build loop

Once per shell, ESP-IDF's environment (v6.1): `. ~/esp/esp-idf-v6.1/export.sh`. Then, for an app in
`apps/packages/NAME`:

```sh
tools/pkgbuild.sh apps/packages/NAME                     # art pack, ELF, symbol check, NAME's .fpk
python3 tools/fpk.py upload apps/packages/NAME/<id>_<version>.fpk --code <code> --to int
FH1_CODE=<code> python3 tools/fh1dev.py op install /int/packages/<id>_<version>.fpk
FH1_CODE=<code> python3 tools/fh1dev.py op start "" <id>
FH1_CODE=<code> python3 tools/fh1dev.py op delete_pkg /int/packages/<id>_<version>.fpk   # the upload, once installed
```

The 6-digit console code is in the boot log and the System window. `FH1_HOST` names the device (default
`fh1.local`). `upload` stores the package on the SD card by default, `--to int` in internal storage (the console's
upload has the same choice). Installing from the console's Packages list or the Installer window, or from
packages copied to `/sd/packages/` on a computer, works too.

A unit without an SD card, its storage nearly full, takes a package as it is uploaded, keeping no copy of it:

```sh
FH1_CODE=<code> python3 tools/fh1dev.py op stop          # no app may run meanwhile
curl -X POST -H "X-FH1-Code: <code>" --data-binary @apps/packages/NAME/<id>_<version>.fpk http://fh1.local/fh1/install
```

`POST /fh1/install` reads the manifest first (`fpk.py` puts it first), then unpacks and checks the rest as the
Installer does. When there is not room for the new version beside the old one, the old one's files go first (its
users' data stays).

Without `pkgbuild.sh`, by hand (it skips the art pack, the symbol check and the clean build):

```sh
cd apps/packages/hello
idf.py set-target esp32s3        # once
idf.py elf                       # builds build/hello.app.elf only
../../../tools/fpk.py pack .     # writes hello_0.2.0.fpk
```

**`manifest.json`:**

| Field | What |
|---|---|
| `id` | Short, lowercase (letters, digits, `.` `_` `-`): `taticas-da-ilha`. The install folder (`/sd/apps/<id>` or `/int/apps/<id>`), the data folders and the package file (`<id>_<version>.fpk`) are named by it |
| `publisher` | Who makes it, reverse-DNS: `org.fh1`. The installer refuses a package whose id is installed from another publisher |
| `name` | Up to 31 characters, shown in the APPS menu |
| `version` | Up to 15 characters |
| `sdk` | The SDK `major.minor` it was built for |
| `entry` | `app.elf` |
| `needs` | Capabilities it cannot run without (`DISPLAY`, `AUDIO_OUT`, `IMU`...): greyed out until present |
| `wants` | Capabilities it uses when present |
| `uses` | Asset packages it needs, by id (`rpg-sfx`): it does not start without them |
| `kind` | `"assets"` for an asset package (no `app.elf`, only `assets/`) |

**A new app:** copy `apps/packages/hello`, change the project name in `CMakeLists.txt` and `main/CMakeLists.txt`,
and write `manifest.json`. An app that draws in loops sets `CONFIG_COMPILER_OPTIMIZATION_PERF=y` in its
`sdkconfig.defaults` (packages build with `-Og` otherwise; Duelo's sprites drew twice as fast with it).

## The example apps

- **Hello FH1** ([`apps/packages/hello`](../apps/packages/hello), SDK 0.4): the template. Windows and buttons,
  the SDK version and the device's capabilities, a beep that says so when there is no sound device, player 1's
  face and a notification, a count kept as a saved state and visits as a setting (both per user).
- **Duelo** ([`apps/packages/duel`](../apps/packages/duel), SDK 0.11): a sword duel for two players, best of three
  rounds, on the canvas. A hit rumbles the struck player's controller by the blow's power (longest on a knock-out),
  a block lightly, a parry the attacker's. The controllers' motion are the blades (turned on its side: the height; a swing
  strikes); a shoulder button guards (pressed just before a blow: a parry that stuns), the right face button
  dodges back. Without motion the D-pad aims and the bottom button strikes; the FH1 plays when player 2 has no
  controller. A how-to screen per controller comes first. The fighters are 16-bit fighting-game sprites (black
  outline, four tones and a shine, a three-quarter stance; [`fighter.c`](../apps/packages/duel/main/fighter.c)),
  drawn from shapes into a mask by row spans and drawn again only when their pose changes. Each is dressed as
  their player's avatar (`fh1_user_look`: body, all six hair styles, the tops and bottoms, accessories, colours;
  a gi and hakama for a player without a user); [`host/preview.c`](../apps/packages/duel/host/preview.c) draws
  avatars beside their fighters on the PC. Green on the how-to screen plays over the network: one FH1 creates the
  duel, another joins it as player 2 (below, "Network play").
- **Táticas da Ilha** ([`apps/packages/taticas-da-ilha`](../apps/packages/taticas-da-ilha), SDK 0.8): a full-screen tactics game on
  the isometric engine (below), with art and sound packs, per-user progress (it loads the new player's when
  `fh1_user(0, ...)` changes), the controller's button icons in its hints, development commands, a PC host and an
  end-to-end test suite ([`taticas-da-ilha.md`](taticas-da-ilha.md)).
- **Construção Legal** ([`apps/packages/construcao-legal`](../apps/packages/construcao-legal), SDK 0.9): an
  isometric world to explore and build in. Each user has their own world (a saved state); playing it hosts it,
  and friends on the same network join it from "Mundos de amigos" with up to four players in all: the owner's
  FH1 runs the game for everyone and keeps what they build. A world bigger than the 1 KB state goes to the guests
  through the engine's `netrep.c` ([`construcao-legal.md`](construcao-legal.md)).
- **Doom** ([`apps/packages/doom`](../apps/packages/doom), SDK 0.10): PrBoom (retro-go's prboom-go) as a
  package, with its own FH1 layer ([`doom.md`](doom.md)): a port of a C game of 100 000 lines, its WAD from the
  SD card or from a computer over the network, in the 256-colour full screen.

## What the SDK gives

| Area | Functions | SDK |
|---|---|---|
| Lifecycle | `fh1_sdk_version`, `fh1_app_id`, `fh1_app_exit`, `fh1_millis`, `fh1_app_timer` / `_stop`, `fh1_log` | 0.1 |
| Windows | `fh1_app_window`, `fh1_win_body`, `_set_title`, `_close`, `_on_key`, `_on_close`; widgets: `fh1_ui_label`, `_button`, `_dim`, `_message`, `_confirm` | 0.1 |
| Input | `fh1_input_is_down(FH1_KEY_*)`, key callbacks on windows; the face keys are by colour, `FH1_KEY_RED`, `_YELLOW`, `_BLUE`, `_GREEN` (the FH1's buttons have no letters) | 0.1 |
| Capabilities | `fh1_caps`, `fh1_cap_name` | 0.1 |
| Audio stream | `fh1_audio_open` / `_write` / `_set_volume` / `_close` (returns `FH1_UNAVAILABLE` without a sound device) | 0.1 |
| Gamepads | `fh1_pad` (buttons, sticks, triggers, gyro, accelerometer), `fh1_pad_info`, `fh1_pad_motion`, `fh1_pad_hold_keys` | 0.2 |
| Canvas | `fh1_canvas` and its fill, rect, line, circle, text, show; `_tri`, `_text_width` | 0.2, 0.3 |
| Users and saves | `fh1_user`, `fh1_user_face`, `fh1_notify`, `fh1_setting_get` / `_set`, `fh1_state_save` / `_load`, `fh1_app_data_dir` (player 1's user's folder) | 0.4 |
| Full screen | `fh1_screen_open` / `_close` (your `frame()` on its own task), `fh1_app_dir`, `fh1_px_text` | 0.5 |
| Development | `fh1_dev_command` (text from the console: reach a scene without playing to it) | 0.6 |
| Assets and sound effects | `fh1_asset_dir` (asset packages), `fh1_sfx_play` / `_stop` / `_stop_all` / `_playing` (8 voices mixed at 44.1 kHz) | 0.7 |
| Controller pictures | `fh1_pad_style`, `fh1_px_key` (a key's icon in player 1's controller's style) | 0.8 |
| Looks | `fh1_user_look` (a player's avatar: its choices and colours, to dress a game's character) | 0.9 |
| Network play | `fh1_net_host`, `_find`, `_games`, `_join`, `_status`, `_me`, `_remote`, `_player`, `_look`, `_state_send`, `_state_recv`, `_close` | 0.9 |
| Ported games | `fh1_screen_open8` / `fh1_screen_palette` (full screen in 256 colours), `FH1_FRAME_SHOW_REDRAW`, `fh1_sfx_play8` (8-bit samples), more of the C library, `heap_caps_malloc` / `_realloc` / `_free` / `_get_free_size` | 0.10 |
| Button lights | `fh1_lights_set` (each of red, yellow, blue, green, L1 and R1 on or off: `FH1_LIGHT_*`), `fh1_lights_auto` (back to lit while held), `fh1_lights_available` | 0.11 |
| Lights' timing | `fh1_lights_blink`, `_pattern` (heartbeat, alarm, chase), `_sequence`, `_cue` / `_cue_result` / `_cue_cancel` (a light for a window, the press timed by the firmware: hit, early, late, wrong, miss), `_shown` (to draw them where there are no lights) | 0.12 |
| Shoulder keys | `FH1_KEY_L1`, `FH1_KEY_R1` (the FH1's own and a controller's L1 and R1), `FH1_HINT_L1R1` (their chip for hints and `fh1_px_key`) | 0.11 |
| Rumble | `fh1_pad_rumble(player, weak, strong, ms)`: a player's controller's two motors (0-255) for up to 5 s, on controllers that have them (through a bridge: DualSense, DualShock 4, Xbox, Switch Pro); false without one | 0.13 |
| Sound stream | `fh1_sfx_stream_open(rate, buffer_ms)` / `_write` / `_room` / `_played` / `_volume` / `_pause` / `_flush` / `_close`: one long sound (a video's, a song's) fed from a ring in PSRAM, mixed with the sound effects; writes never wait, and `_played` is its clock. `fh1_keep_awake` (the screen stays lit while it plays). `opendir` / `readdir` / `closedir` | 0.14 |
| System sounds | `fh1_sound(FH1_SND_*)`: a game's events (start, pause, score, win...) as short tunes in the theme's voice, the same in every app (the table below). `fh1_pad_stick` (the left stick before and after the firmware's filter: for tests and calibration). More maths: `fmodf ceilf roundf lroundf tanf acosf atanf expf logf powf hypotf` | 0.15 |

The C library an app may use is listed at the top of `fh1_sdk.h`: memory, strings, formatted text, files
(`fopen` ... `rename`), `qsort`, `rand`, time, and `sinf cosf sqrtf floorf atan2f fabsf asinf`. SDK 0.10 adds
what ported C games use: more string and character functions, `sprintf`, `fscanf`, `stat`, `access`, `sqrt`,
`atan2`, 64-bit division, and `heap_caps_malloc(n, MALLOC_CAP_SPIRAM)` for small blocks in PSRAM (`malloc`
keeps blocks under 4 KB in internal RAM, which Wi-Fi needs).

**Two kinds of app:**
- **Windowed:** the FH1's own windows and widgets, or a canvas in a window (`fh1_canvas*`, in window units,
  scaled to the screen). Menus, tools, simple games. Duelo is one.
- **Full screen:** `fh1_screen_open(period_ms, frame, closed, user)`. The firmware calls
  `frame(px, w, h, dt_ms, user)` on a task of its own (core 1, an 8 KB stack), at most every `period_ms`. You
  draw into `px`, a back buffer in PSRAM (RGB565, w × h, row by row) that keeps what was drawn, and return
  `FH1_FRAME_SHOW`, `FH1_FRAME_SAME` (nothing changed) or `FH1_FRAME_END`. `w × h` is the board's logical
  screen: 320 × 240 on the FH1, and on the Guition in `fh1` mode; 320 × 320 in its native mode. Draw for the size
  you are given. `frame()` may read keys and gamepads, play sound and save; it must not touch windows or
  canvases.
- **Full screen in 256 colours:** `fh1_screen_open8(period_ms, w, h, frame, closed, user)` and
  `fh1_screen_palette(rgb565[256])`, for ported and retro games. `frame(px, w, h, ...)` draws one byte a pixel
  (`w × h` of your choosing, centred, black around it); the firmware turns the rows that changed into the screen's
  pixels through the palette, on core 0 while your next frame is drawn on core 1. `px` is one of two pictures
  taking turns, each starting as a copy of the one before; return `FH1_FRAME_SHOW_REDRAW` when your next frame
  draws every pixel again, and the copy (3 ms for 320 × 240) is skipped. Doom drew at 28 fps converting to RGB565
  itself and 31 fps this way.

**Users** need nothing from an app: the system shows who plays when it starts (their faces, over it). An app that
wants more asks `fh1_user` (who plays as a player), shows `fh1_user_face` (their animated face, 16 or 32 units) or
sends `fh1_notify` (a box with player 1's face for 4 s).

**Controllers:** `fh1_pad` gives a player's full state (buttons by position, sticks, triggers, gyro and
accelerometer). Player 1 without a controller plays on the device itself: on the FH1 board `fh1_pad` then gives its own
controls (the face buttons, L1 and R1, the stick as the left one, the motion sensor). `fh1_pad_motion` streams motion while asked for (it costs link capacity over a bridge), and
`fh1_pad_hold_keys` lets player 1's controller play instead of driving the menus; both are undone when the app
unloads. `fh1_pad_style` says how player 1's controller shows its buttons (the FH1's coloured caps, an Xbox pad's
letters in their colours, a Nintendo pad's letters, a PlayStation pad's shapes): ask again rather than keep it,
as another controller can take player 1 over. `fh1_px_key` draws a key's icon in that style. Sticks come steady:
the firmware finds and follows each left stick's centre, smooths the FH1's own, and keeps the resting stick at 0 (a
round dead zone; `lx` and `ly` grow from 0 at its edge); `fh1_pad_stick` gives the readings around that filter.

**Looks:** `fh1_user_look` gives a player's avatar as choices in the avatar editor's order (body, hair style,
top, bottom, accessories as flags) and their colours, so a game can dress its own character as the player
looks in the system; false when nobody plays as that player.

**Network play:** FH1 units on the same Wi-Fi network play one game: one hosts it (`fh1_net_host(first_player,
seats)`), the others find it (`fh1_net_find`, then `fh1_net_games` over about a second) and join it
(`fh1_net_join`). The host runs the game. A guest's player 1 (its controller, or the unit's own keys as a
controller's buttons by position) becomes one of the host's players: `fh1_pad`, `fh1_pad_info`, `fh1_user` and
`fh1_user_look` answer for it as for a local player (`fh1_user_face` gives none; `fh1_net_remote` tells which
players are guests), so a game made for two local players plays over the network as it is. What the guests see,
the host sends them as a blob of the game's own making, up to 1 KB (`fh1_net_state_send`, as often as it likes;
the newest wins); a guest draws what it gets (`fh1_net_state_recv`). Wi-Fi stays fully awake during a session (no modem sleep, even
while Bluetooth LE runs for the bridges): asleep, it got the radio round the router's beacons only, and a guest saw
the host's states in clumps 100 ms apart. Keep states small (a few hundred bytes): Wi-Fi loses big datagrams first. Both sides know the session's players
(`fh1_net_player`, `fh1_net_look`, numbered as the host has them; `fh1_net_me` is a guest's number). A guest only
finds games of its own app. Everything ends when the app closes. Underneath (`components/fh1_apps/netplay.c`):
UDP on port 47720; a guest broadcasts FIND, hosts answer, JOIN gets a seat; then the guest's controls go about 60
times a second, the game's states as the host sends them, and the players' names and avatar codes each second.
Nothing is resent; 3 s of silence ends a guest or the session.

**Saves and settings** go to `fh1_app_data_dir()`, player 1's user's folder: every user keeps their own. When
another user takes player 1's controller over, the folder changes at the next call; a game that keeps progress
in memory watches `fh1_user(0, ...)` and loads theirs. Uninstalling deletes the folder.

**System sounds:** `fh1_sound(FH1_SND_*)` plays a game's event as a short tune in the voice of the theme in use
(a pulse wave for the Poke themes, square waves for Hex, a marimba for Garden, gliding pulses for Command), the same
tune in every app: a game sounds like the FH1 without sounds of its own, and changes voice with the theme. They play
whatever the system sounds' setting says (that setting, off, low or high, is for the menus' sounds), under the
sound volume, and keep playing after the app closes, so `FH1_SND_EXIT` can be the last thing it does.

| Event | When |
|---|---|
| `FH1_SND_MOVE`, `_SELECT`, `_BACK` | A game's menus: the cursor moves, a choice is made, back or cancel (the interface's own sounds) |
| `FH1_SND_ALERT`, `_NOTE`, `_OPEN` | Something needs the player now; a notice or a message; a panel opens (`_OPEN` is silent in the Poke and Hex voices) |
| `FH1_SND_START` | A game, a round or a level starts |
| `FH1_SND_PAUSE`, `_RESUME` | Paused; playing again |
| `FH1_SND_EXIT` | Leaving the game |
| `FH1_SND_SCORE` | Points, a coin, an item picked up |
| `FH1_SND_LEVEL` | A level up, a level cleared, a new record |
| `FH1_SND_WIN`, `_LOSE` | Won; lost or game over |
| `FH1_SND_HIT` | A blow taken or dealt |
| `FH1_SND_ERROR` | Not allowed, a wrong move |

A game's own music and effects stay `fh1_sfx_play`'s; the samples are made in the firmware the first time each is
played (a few milliseconds, once).

## Games: the isometric engine

The engine is plain C with no FH1 dependencies beyond the frame buffer. Its shared part, the art packs, the in-game
interface and the effects, is in [`apps/engine`](../apps/engine): a package compiles those files from there (its
`main/CMakeLists.txt` lists them and adds the folder to its includes). The map and its units (`iso.c`) are still in
the Táticas da Ilha package, [`apps/packages/taticas-da-ilha/main`](../apps/packages/taticas-da-ilha/main). Its design is in [`game-engines.md`](game-engines.md); the game built on it is described in
[`taticas-da-ilha.md`](taticas-da-ilha.md).

| File | What |
|---|---|
| `engine/fart.c` / `fart.h` | Art packs: images as rows of opaque runs (RGB565), animations by facing; drawing with tints, armour, a colour for all of it, twice the size, turned about the anchor, fading; recolouring an image in place |
| `iso.c` / `iso.h` | The map and its units (below) |
| `engine/fx.c` / `fx.h` | Projectiles that turn along their path, particles, lightning, trails, auras, animations of the art played once at a point (`fx_play`: a hit, a spell); the whole screen: a negative flash, a wave through the rows, a shake (through the camera) |
| `engine/ui.c` / `ui.h` | Translucent boxes, menus, bars, banners, text, hint lines with the controller's button icons, the players' colours |
| `engine/interior.c` / `interior.h` | A building's inside, a floor at a time: rooms from the game's plan, furniture, the walker and other players |
| `engine/viewturn.c` / `viewturn.h` | A quarter turn of the view shown as a cube turning |
| `engine/sfxbank.c` / `sfxbank.h` | The sounds a game names, from an asset package's `.fsfx` bank, played by index |
| `engine/netrep.c` / `netrep.h` | A host's table of records (a world's changes) copied to its network guests inside the SDK's state |
| `snd.c` / `snd.h` | Sound banks (`.fsfx`): sets loaded per screen, played through `fh1_sfx_play` |

**What the map does:**
- **Cells with heights**, built from 32 × 32 block tiles (a 32 × 16 diamond on top, 8 pixels of side), a top,
  a fill and an object per cell. A column can float (`base`: its lowest block's level, nothing under it) and bob
  with a group of cells (`bob`); `iso_set_float` changes both. Bobbing columns are drawn each frame in depth order
  (not in the layer), and units standing on them bob too.
- **A static layer:** the scenery drawn once into PSRAM; each frame copies the part under the camera, then draws
  the units in depth order and draws the scenery in front of them again over them, only where they are.
- **Units:** walk and idle animations by facing: the 4 diagonals on screen, or 8 with the cardinal ones (s, w, n,
  e; `fh1art.py` writes 8 when a recipe names any of them). A missing facing is its twin mirrored (se/sw, nw/ne,
  e/w); a cardinal facing the art lacks shows the unit's own diagonal beside it. A unit turns an eighth at a time
  (70 ms each), so a quarter turn shows the facing between; a spin carries it round through them; `aim` (from
  `iso_aim8`) faces a target off the map's axes. Walking paths with hops between heights, one-shot animations,
  falling over, white flashes, dimming, fading, a weapon in the hand (16 rotations), armour colours, bosses at
  twice the size, an image on the ground at the feet (`under`). The cutaway (`cutaway`, on by default): a unit
  behind taller scenery shows through it, the cover drawn half see-through (every other pixel) in an ellipse round
  the unit.
- **Rules helpers:** the cells a unit can reach within a range and a climb limit, and the path to one
  (`iso_reach`, `iso_path_to`); marked cells (move, act, area); a cursor; a camera that follows.
- **Four views** (`iso_turn`, `iso_set_view`): the map turns a quarter at a time round the cursor, whose cell
  stays where it was on screen. By default it spins (480 ms): the cached layer is drawn turned (the projection of
  the map's plane turned by an angle is a linear map of the picture, so each screen pixel looks up where it comes
  from), units stand upright and move with the ground under them, and half way the layer is rebuilt in the new
  view. `turn_style = ISO_TURN_NARROW` narrows the picture to a line and widens it instead (320 ms). Cells,
  facings and paths stay in map coordinates; only the drawing turns. `iso_map_dir` turns a D-pad press into a map
  facing, so Up stays up on screen. Objects mirror on the odd views; blocks keep their light from the same side.
- **Changing the scenery** (`iso_set_obj`, `iso_set_height`, `iso_set_top`): an object placed or removed, a
  column raised or lowered (its top and object ride with it), a top block replaced, each with a transition:
  `ISO_FX_BREAK` (what goes shatters into pieces that fly and fall), `ISO_FX_DROP` (what comes falls in, bounces
  and raises dust), `ISO_FX_RISE` (what comes rises out of the ground, what goes sinks into it; units on a
  rising column ride it), `ISO_FX_FADE` (an ordered dither out and in), `ISO_FX_TELEPORT` (what goes breaks into
  ever bigger blocks of colour, what comes condenses from big blocks, sparks rising), or `ISO_FX_NONE`. The cell
  holds its new state at once (paths and reach see it); the
  layer keeps what stays put and the moving parts are drawn in depth order with the units, until the layer takes
  the new state. Up to 8 at once; `on_change` tells the game when one starts, lands and ends (sounds). A turn
  waits for running changes, and changes wait for a turn.
- **Looks only** (the map unchanged): `iso_crack` (a cell's top face flying off in pieces while the tile stays: a
  heavy landing, a quake) and `iso_drop_on` (an image falling onto a cell, over whoever stands there, and
  shattering: a spell's rock); both tell `on_change` when they hit, for the damage and the sound.
- **Scenery animations** (`iso_tile_anim`): a tile's frames shown by every cell that names the tile, timed all
  together, scattered (shimmer) or as a wave rolling across the map. Only the cells on screen whose frame changed
  are drawn again into the layer.
- **A grade** (`iso_grade`): the scenery's images recoloured in place from their originals (a realm's lava,
  sea, forest), so the layer, its redraws and the scenery drawn over units all have it. `iso_free` puts the
  shared art back.
- **A check** (`iso_check_layer`): the layer under the camera against one built from scratch; whatever a change
  or a redraw left wrong shows as differing pixels. The tests run it after every change.

**Measured** on the Guition at 320 × 240 (the stress test's `bench`, on the 14 × 14 test field with its bobbing
slabs; the RAM on the FH1). A frame has 33 ms at 30 frames a second:

| What | Cost |
|---|---|
| A frame (the layer copied, cursor, units, the scenery over them) | 7 ms |
| A frame while spinning | 12–14 ms |
| A frame with four scenery changes running (columns rising, a rock dropping, a top shattering) | 9 ms |
| Rebuilding the layer (once, half way through a turn) | 18–19 ms |
| Every animated cell redrawn at once (68 water cells; the wave spreads this over frames) | 20–21 ms |
| A boss landing (shake, cracks, dust) | 13–24 ms |
| Full screen's internal RAM (the screen task's stack, the image table) | ~14 KB |

**Art** comes from external packs, converted when the package is built by `tools/fh1art.py` following a recipe
the game commits (`art.json`): slices of sheets, Aseprite tags and layers, scaling that keeps pixel art crisp,
recoloured hues, weapons turned to 16 angles (`"rotated"`), and tiles animated (`"tile_anims"`): by a list of
the pack's own images (a tileset's steps of a swell, a glint), or by a ripple through an image's brightness
levels. The recipe format is in the tool's docstring. The packs' sources are in the repository's `assets/packs/<pack>/`, as their authors ship them.
**Sound** comes from WAV files through `tools/fh1sfx.py` (a bank per game, or an asset package shared by games;
[`sound-and-shared-assets.md`](sound-and-shared-assets.md)).

## Testing

- **On the PC first.** Táticas da Ilha's [`host/`](../apps/packages/taticas-da-ilha/host) builds the game for the PC:
  `host.c` stubs the SDK (the FH1's 8 × 8 font, keys, saves, sounds to a WAV), a script drives it (keys, waits,
  the game's development commands) and writes BMP screenshots. The frame buffer has guard zones: a frame that
  writes outside it stops the run. `make -C host`, then `host/host host/tests/views.script host/out/views`.
- **The test suite:** `host/suite.sh [GROUP...]` runs Táticas da Ilha's end-to-end tests on the test field (dev
  `test REALM`: heights 0–6, a tower, a channel, objects, floating and bobbing slabs, two creatures and a boss
  waiting), one script per group under `host/tests/`. Groups: `views`, `water`, `scenery`, `float`, `facing`,
  `cutaway`, `effects`, `fx`, `spells`, `overlays`, `boss`, `colors`, `summary`, `show`, `grow`, `stress`, and `regress`
  (the older scripts); sets `quick` (the default: views, scenery, float, facing, effects, a few seconds), `engine`,
  `game` and `all`. Each group leaves its screenshots and a contact sheet in `host/out/suite/GROUP/` and fails on a
  write outside the frame, a command the game did not take, a layer that differs from a full build (`checklayer`),
  a check that never reported, or a crash. `--device` runs the same scripts on an FH1 (`FH1_CODE`), with the frame
  times on screen and the `bench` lines. The groups double as the engine's showcase.
- **Checking a cached picture:** a change that updates part of a cache (the layer) should leave it as a full
  build would: `checklayer` (`iso_check_layer`) compares them; `relayer` rebuilds the layer.
- **Development commands:** a game reads `fh1_dev_command()` once a frame and runs the same commands as its host
  scripts (`go`, `place`, `act`, `win`, `turn`, `bench`...), so a scene can be reached on the device without
  playing to it: `fh1dev.py op dev "TEXT"`.
- **On the device:** `host/device.py SCRIPT OUTDIR` runs a script on the FH1 over the dev console: keys,
  development commands, screenshots; the PC's scripts too (`wait` frames become sleeps, other lines development
  commands), with the game's log lines printed as they come.
- **Network play without a second FH1:** [`tools/nettest.c`](../tools/nettest.c) runs the FH1's own network play
  code on the PC: `nettest host APP` hosts a game (one seat), `nettest find APP [ADDR]` lists games,
  `nettest join APP ADDR` joins one (pressing red every half second, printing the states and the players). Against
  each other on one PC they check the protocol; against an FH1 they play the other side.
- **Before sending keys** to a device someone may be using, take two screenshots a few seconds apart: if the
  screen changed for another reason than an animation, someone is playing.

## Debugging

- **Logs:** `fh1_log()` writes to the device log as `app: [<id>] ...`. The console sends each log line once, with
  the next stats push, to the connection that is open then: read a command's log line on the connection that
  sent it (`fh1dev.py stats` from another one can miss it).
- **A crash** reboots the device. The log shows where the app's code went when it started (`run: starting
  <id> <version> (...), text at 0x3c2b7b84, linked at 0x3394`); a program counter `pc` in the app is
  `pc - 0x422b7b84 + 0x3394` in its ELF. Build once with `idf.py -DELF_LOADER_KEEP_DEBUG_ELF=ON elf` for
  `build/<name>.app.elf.debug` (the same code with symbols and lines), then
  `xtensa-esp32s3-elf-addr2line -f -e build/<name>.app.elf.debug <address>`.
- **A crash on a unit with no serial port:** the core dump stays in flash.
  `curl "http://<unit>/coredump?code=<code>" -o x.core` fetches it (`&erase=1` clears it), and
  `esp-coredump info_corefile -t raw -c x.core build-<board>/fh1.elf` shows the crash (a stack overflow is
  named there); the app's own addresses map as above.
- **Memory:** `fh1dev.py stats` shows internal RAM free, its lowest and its largest block. While a game runs,
  watch it: Wi-Fi and the console need internal RAM, and stall when its largest free block is down to a few KB
(seen at 14 KB free, 3 KB the largest).

## Rules

- Call only what `fh1_sdk.h` lists. `tools/elfcheck.py` (run by `pkgbuild.sh`) refuses an ELF that needs
  anything else; the link alone does not.
- **Build with `tools/pkgbuild.sh`.** It deletes the objects first: the ELF loader's build skips header
  dependencies, so a changed header does not rebuild the files that include it, and the app ends up with two
  ideas of one struct.
- **Never assume hardware.** Check `fh1_caps()`, or call anyway: calls on a missing device return
  `FH1_UNAVAILABLE`.
- **Bounds-check every pixel you write.** Apps share the firmware's memory: a write past the frame buffer
  corrupts whatever is next to it, and the crash comes later, elsewhere.
- **Keep small allocations out of internal RAM.** ESP-IDF serves blocks of up to 4096 bytes from internal RAM,
  which Wi-Fi needs. Allocate big blocks (PSRAM), pool small objects inside them, and give tables a little more
  than 4 KB. One block per tile image (~40 × 1–2 KB) starved the console of a running game; pooling them fixed it.
- **`frame()` has an 8 KB stack:** big arrays go in `static` storage or on the heap.
- **Floats:** the ESP32-S3's FPU has no divide (`__divsf3` is software): multiply by a reciprocal in loops.
  Data read as 16-bit words must sit at even addresses.
- **Save under `fh1_app_data_dir()`**, assets under `fh1_app_dir()/assets`.
- **The app stays loaded** while it has windows, timers or the full screen; `fh1_app_exit()` closes them and
  unloads it.

## Known issues

- **No isolation:** an app runs in the firmware's address space. A crash reboots the device; the watchdog
  catches hangs.
- **Code runs from PSRAM,** slower than the firmware's own; hot loops matter more than usual.
- **Uploads stay in `/int/packages`** after installing. Internal storage fills up ("not enough internal
  storage"): delete them with `op delete_pkg`. `op du /int` (or any folder in `/int` or `/sd`) shows what each
  entry holds, in KB, to find what fills it. Installing an upload needs room for it and the unpacked app at once
  (about twice the package); `POST /fh1/install` needs room for the app only.
- **Screenshots during a full-screen game** (`/shot.bmp`) can time out on a weak Wi-Fi link.
- **The ELF loader exports more than the SDK** (pthreads, lwIP sockets, `usleep`, `printf`...). They are not
  part of the SDK and may go; threads an app starts would outlive its unloading.
- **Writing the full release image over USB erases the device's settings** (users, Wi-Fi, the console code);
  `firmware/README.md` shows how to update and keep them.

## Limits

- One app at a time; no background apps or services.
- The SDK has no networking, no directory listing or `mkdir`, no threads or FreeRTOS calls, no touch input.
- No way to ask for internal RAM or PSRAM explicitly (the firmware's `fh1_mem_fast` is not exported).
- Full screen: one frame buffer of the board's size, RGB565; no hardware sprites or layers.
- The isometric engine is not part of the SDK: a game copies it, and each copy is separate.
- A cell is one column: a floating slab has nothing under it (the background shows through), not ground below.

## When the SDK lacks something

Some apps need what the SDK does not offer. Then the firmware changes:
1. **Add the function** to `fh1_sdk.h`, in a block for the next minor version, with its comment as its
   reference, and implement it in the firmware (usually `components/fh1_apps/run.c`).
2. **Export it:** add `ESP_ELFSYM_EXPORT(name)` to `s_sdk_syms` in `run.c`.
3. **Bump the version:** `FH1_SDK_MINOR` in `fh1_sdk.h` (`tools/fpk.py` reads it from there) and the version
   table in `PLAN.md`. Only add: changing or removing a function is a major version.
4. **Build the firmware** (`tools/build-board.sh guition OUT_DIR` or the FH1's) and update the device over
   Wi-Fi (the web page's Firmware section), so its settings stay.
5. **Propose it:** a branch from `main`, commits by area (`SDK: ...`, `Docs: ...`), and a pull request on GitHub
   describing what the app needed and how the change was checked (on which board, which scripts). CI builds
   every board and the packages when a release is tagged.

## Planned

What is planned for the SDK is in the repository README's "Ideas": the isometric engine moving into the firmware
as an SDK module (its views, scenery animations and scenery changes in its interface from the start), asset
import tools, and a 2D-to-isometric converter.

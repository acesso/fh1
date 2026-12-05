# Arcade games

Small arcade games ported from E-OS (github.com/emir173/esp32-console, MIT), a handheld with a 160 x 128 screen
and a buzzer. Each package keeps the original's rules, levels and numbers, and its `LICENSE-EOS`. What changed is
the FH1's side: the picture doubled with sharp text over it, the FH1's buttons and lights, the system's sounds for
menus and pauses, and scores kept per user.

## What they share

The engine (`apps/engine`, see [`game-engines.md`](game-engines.md)):

- **`mode7.c`:** a perspective floor (Corrida 7's road), drawn at the screen's full resolution.
- **`w3d.c`:** wireframe 3D (Esquadrão Vetorial's shapes): a camera, projection, meshes drawn as lines.
- **`lowres.c`:** the original's 160 x 128 drawing on a 160 x 120 canvas, shown doubled (320 x 240). Their
  8-row status strips and what their second screen (a small OLED) showed become a strip of sharp 8 x 8 text.
- **`tone.c`:** their buzzer notes, slides and melodies, as square waves on the FH1's mixer.
- **`arcade.c`:** the pause menu (Start: Continue, Restart, Leave), the end-of-run box (red again, yellow leave),
  each user's eight best runs (in their saved state, so every user keeps their own) as points or as times (less is
  better), the system's sounds for the menus (`fh1_sound`, SDK 0.15). A run left half way (from the pause menu, or
  by closing the game) still goes into the table, as the originals saved it; Masmorra keeps such a run in its save
  instead.
- **`engine/host`:** each game runs on a PC from scripts (`host/suite.sh` in its package): shots, sound, saves.

## Ritmo

`apps/packages/ritmo`, from E-OS's Rhythm Beats. Notes fall down four lanes; press a lane's button as its note
crosses the line. Three songs (First Steps, Neon Pulse, Chaos Storm), each a chart and a looping melody.

- **Lanes**, left to right as the face buttons sit: green (left), blue (top), yellow (bottom), red (right); the
  D-pad plays them too. A hit lights its button for 90 ms.
- **Judging** by distance from the line when pressed: perfect within 8 pixels (100 points times the combo's
  multiplier), good within 18 (50 times), OK within 28 (20). A press with no note near, or a note let past, is a
  miss. The multiplier is 2 from a combo of 10, 3 from 25, 4 from 50.
- **Health** starts at 80 of 100: +3 a perfect, +1 a good, -6 a miss. At 0 the run ends.
- **Timing:** frames come every 10 ms, so a press is judged to 10 ms; the picture is drawn about 30 times a
  second. The song's clock stops while paused.
- **Changed from the original:** the picture is 120 rows (its line is at 98 instead of 108); the bottom bar shows
  the FH1's button icons in player 1's controller's style; the score and the user's best sit in a strip at the top
  (the original's OLED); the menus and the pause sound as the system.
- **Development** (`fh1dev.py op dev "..."`): `song N` (start song N), `health N`, `end` (the song's end now),
  `auto` (it plays itself, every note on time), `log` (the counts).
- **On the PC:** `apps/packages/ritmo/host/suite.sh` runs the title, a song pressed by hand and by itself, a run
  lost by missing, and the pause menu's choices; shots in `host/out/*/sheet.png`.

## Corrida 7

`apps/packages/corrida7`, from E-OS's Mode7 Racing. Three laps of a ring road against two rival cars, seen from just
behind your own on a perspective floor (`engine/mode7.c`).

- **Controls:** red or up for gas, yellow or down to brake, left and right to steer. A stick steers by how far it
  leans (15% dead zone), and pushing it up is gas too. Start pauses.
- **The car:** gas adds 16 a second up to 30, drag takes 4, the brake 32. Steering turns by 1.2 radians a second,
  times the speed's share plus 0.3. Off the road the grass takes 12 a second more, so held gas hardly feels it,
  but coasting on grass slows four times faster than on the road.
- **The race:** eight checkpoints in turn make a lap. Your place comes from laps, then checkpoints, then the
  distance to the next one. Rivals aim a little ahead on the road's middle line. Their target speed is 30: 36 when
  more than 15 from you, ahead or behind, and 24 when within 5. Touching a rival pushes you both apart and takes
  40% of your speed.
- **Records:** every lap is a run, so the table holds the user's eight best laps, the shortest first. The end box
  shows the race's place, its total time and its best lap.
- **Lights:** the button lights are the start lights: red, then red and yellow, then red, yellow and blue, then
  green at the start.
- **Changed from the original:**
  - The road is drawn at 320 x 204, its numbers doubled. The camera's focus and height are set so each row is at
    the same distance as the original's.
  - The status strip is the original's, in sharp text below the road. The second screen's radar is left out.
  - The road's stripes move with the distance driven; the original moved them by frame count.
  - Grass checks reach past the map's edge.
  - The motor is a hum of 60 ms notes, one every 50 ms.
  - "JÁ!" shows for 0.6 s at the start.
- **Development** (`fh1dev.py op dev "..."`):
  - `auto`: your car drives itself, as the rivals do; `manual` gives it back.
  - `lap N`: sets the laps done.
  - `at X Y DEG`: places your car, facing DEG.
  - `finish`: ends the race now.
  - `log`: where everyone is, and the records.
- **On the PC:** `apps/packages/corrida7/host/suite.sh` runs these and puts the shots in `host/out/*/sheet.png`:
  - the title and records;
  - a race through the countdown and pause to the finish;
  - driving by hand: steering, braking, coasting on road and grass, the stick;
  - records over two races.

## Ataque Galáctico

`apps/packages/ataque-galactico`, from E-OS's Galactic Strike. A ship at the bottom of a starfield against waves of
enemy ships; a boss every fifth wave; power-ups left by what you shoot down.

- **Controls:** the D-pad moves, eight ways. A stick moves by how far it leans, with a 15% dead zone. Red fires,
  and held it fires as fast as the gun allows (every 0.267 s). Start pauses.
- **The ship:** five lives. It moves 75 pixels a second. After a hit it is unharmed for 3 s, blinking; a hit also
  rumbles a controller that can and flashes the red light.
- **Waves:** four ships, then one more each wave, up to ten, every 1.3 to 2.3 s. Half are basic (1 hit, 50
  points), 30% fast (1 hit, 75), 20% tanks (3 hits, 100). Every fifth wave starts with a boss: 15 hits, 500 points.
  It stops at the top and fires three shots spread at once. The next wave comes 3 s after the last ship is gone.
- **Power-ups**, a quarter of the ships shot down leave one:
  - triple shot (T): two more shots to the sides, for 10 s;
  - shield (S): 10 s, each shot it stops takes a second off;
  - a life (+), up to five.
- **Changed from the original:**
  - The field is 110 rows instead of 116, with the status strip below it.
  - The power-up letters are sharp.
  - The end box sounds the system's "lose".
- **Development** (`fh1dev.py op dev "..."`):
  - `wave N`: wave N next.
  - `power triple|shield|life`: gives that power-up.
  - `hp N`: sets the lives.
  - `god`: no harm; again turns harm back on.
  - `auto`: it flies itself, under the nearest enemy, firing.
  - `log`: the counts.
- **On the PC:** `apps/packages/ataque-galactico/host/suite.sh` runs the title, a game by hand and by itself with
  pause and power-ups, the boss, and losing and starting again.

## Plataformas

`apps/packages/plataformas`, from E-OS's Platformer. Run and jump through three levels to each one's flag. Coins lie
on the way; spikes, pits and a walking enemy stand between.

- **Controls:** left and right run, on the D-pad or the stick. Red jumps, and held longer it jumps higher. Start
  pauses.
- **Rules:**
  - Three lives.
  - A coin is 10 points, an enemy landed on 50 (you bounce off it), a flag 100.
  - A spike, an enemy touched from the side, or a pit takes a life, and the level starts again. A pit takes it
    even during the 2 s you are unharmed after a start.
  - A jump pressed a little before landing still happens, and so does one pressed a little after running off an
    edge.
- **The levels:** `main/levels.h`, 16 rows of 40 tiles, 8 x 8 pixels each:
  - 1: learning, no spikes or enemies;
  - 2: spikes to jump;
  - 3: spikes, a pit, an enemy, a stair with gaps.
- **The editor:** `tools/editor.html` opens from the disk in a browser. It is E-OS's map editor in English, without
  web fonts:
  - "Open main/levels.h" loads the three levels;
  - paint with the mouse (keys 0-6 pick a tile, the right button erases);
  - "Save levels.h" writes the file back, ready to replace `main/levels.h`;
  - "This level, with checks" warns of a missing flag, long gaps, or more than 8 enemies.
- **Lights:** a coin flashes the yellow light; the flag flashes all of them; a death flashes the red one and
  rumbles a controller that can.
- **Changed from the original:**
  - The map's first row, always air, is left out to fit 120 rows; the status strip covers the next one.
  - The end boxes sound the system's "win" and "lose".
- **Development** (`fh1dev.py op dev "..."`):
  - `level N`: plays level N.
  - `at COL ROW`: places you, in tiles; fractions allowed.
  - `lives N`: sets the lives.
  - `god`: no harm; again turns harm back on.
  - `log`: the state, where you are, the counts.
- **On the PC:** `apps/packages/plataformas/host/suite.sh` runs these:
  - the title;
  - level 1: coins, the pit, a jump over it, the flag;
  - level 3: an enemy stomped, the game won;
  - losing the last life, and the pause.

## Esquadrão Vetorial

`apps/packages/esquadrao-vetorial`, from E-OS's Wireframe 3D. You sit in space; wireframe shapes fly at you from
every side. Turn to find them, with the radar's help, and shoot them down before they reach you.

- **Controls:** the D-pad turns: left and right all the way round, up and down by up to 28°. A stick turns by how
  far it leans, with a 15% dead zone. Red fires, and held it fires as fast as the gun allows (every 0.4 s). Start
  pauses.
- **Rules:**
  - Five lives; a shape that reaches you takes one, rumbles a controller that can and flashes the red light.
  - Shapes appear 30 to 50 away and head for somewhere near you, a little faster each wave.
  - A pyramid takes 1 hit (75 points), a cube 2 (100), a diamond 3 (150).
  - Every ten shot down is a new wave: a fanfare, all the lights, more shapes at once (3, then one more a wave, up
    to 8) and sooner (every 1.6 s, 0.12 s less a wave, down to 0.6).
  - A shot is tested along its whole path, so a fast shot can't pass through a shape between two frames.
- **The radar:** the view's top right corner. You in the middle facing up, each shape a dot where it is around
  you (out to 50 away), the nearer the bigger, and a sweep going round.
- **Changed from the original:**
  - The radar was on its second screen; here it is drawn over the view.
  - The view is 110 rows instead of 116, with the status strip below it.
  - The end box sounds the system's "lose".
- **Development** (`fh1dev.py op dev "..."`):
  - `auto`: it aims at the nearest shape coming in, firing.
  - `god`: no harm; again turns harm back on.
  - `hp N`: sets the lives.
  - `kills N`: sets the shapes shot down (the wave follows).
  - `log`: the counts.
- **On the PC:** `apps/packages/esquadrao-vetorial/host/suite.sh` runs the title, a game by hand and by itself with
  the pause and a new wave, and losing and starting again.

## Defesa da Torre

`apps/packages/defesa-da-torre`, from E-OS's Tower Defense. Enemies walk a path from their cave to your castle;
build towers on the grass beside it and hold for 45 waves, five on each of nine maps, in three lands: forest, ice,
inferno.

- **Controls:**
  - The D-pad or the stick moves the cursor a tile at a time (held: every 0.14 s).
  - Red on grass opens the list of towers; red on a tower opens it (upgrade, sell).
  - Yellow calls lightning, during a wave.
  - Green starts the next wave early, or calls it on top of this one.
  - Start pauses. The game waits while a list is open.
- **Lights:** yellow is lit while lightning is ready, green while a wave can be called. A blow to the castle flashes
  red and rumbles a controller that can; a wave held flashes green, a map held all of them.
- **Towers** (up to 16):

  | Tower | Cost | Reach | Damage | Every | What it does |
  |---|---|---|---|---|---|
  | Arqueiro | 15 | 3 | 2 | 0.25 s | the enemy furthest along |
  | Canhão | 40 | 2 | 8 | 0.9 s | a blast a tile round, aimed at the biggest crowd |
  | Gelo | 25 | 2 | 1 | 0.5 s | slows to half for 1.5 s |
  | Laser | 60 | 4 | 3 | 0.16 s | the enemy furthest along |
  | Veneno | 35 | 2 | 1 | 0.8 s | 1 more every 0.5 s for 2.5 s |

  - An upgrade costs the tower's price times its level, up to level 3: damage x1.5, reach +1 (up to 5).
  - A sale gives back 60% of what it cost, upgrades included.
- **Enemies:** runners, soldiers, tanks, flyers (straight over everything to the castle), swarms, armoured (each blow
  2 less, at least 1), healers (4 back to those around them every 1.2 s) and bosses.
  - Each wave adds health (bosses more) and up to 60% more speed.
  - The ice gives them 1.5 times the health and shrugs off most of the frost. The inferno gives them twice the
    health, 1.2 times the speed, shorter poison, and a point more harm to the castle.
- **Waves:**
  - A map's waves grow from 6 to 14, with swarms from the third; its fifth brings bosses (1, 2 or 3 by the land).
  - Between waves: 8 s. Started early: 5 money for each second left.
  - Called on top, once a wave is all out: 20 money (not on a map's last wave).
  - A wave held: 4 money plus its number. A map held: 25 more. The next map starts with no towers, the money kept.
- **Lightning:** 40 money, then 15 s to wait. It strikes every enemy on the map, harder each wave and land.
- **The castle:** 20 points. A runner takes 1, a tank 3, a boss 5.
- **Records:** the wave reached, counted only for games started on map 1, as E-OS did. Green on the title picks
  the map to start on; a later map starts with more money (60 a map).
- **Changed from the original:**
  - The status strip is 8 rows instead of 14, to fit 120.
  - The countdown, the panels and the boxes are sharp text.
  - The shake moves the map, not the strip.
  - Game over and victory sound the system's "lose" and "win".
  - Again, after a game over, starts on the same map as before (E-OS: always map 1).
- **Development** (`fh1dev.py op dev "..."`):
  - `level N`: a game from map N.
  - `wave N`: a game from wave N's map, wave N next.
  - `money N`, `hp N` (the castle).
  - `god`: the castle takes no harm; again turns harm back on.
  - `auto`: it builds, upgrades, calls waves and lightning by itself.
  - `log`: the counts.
- **On the PC:** `apps/packages/defesa-da-torre/host/suite.sh` runs these:
  - the title and choosing a map;
  - a first wave by hand: a tower built and upgraded, the pause;
  - playing by itself into map 2, then a crowded wave on the ice;
  - the last wave's bosses and the victory;
  - losing; a game from map 4 that sets no record.

## Masmorra

`apps/packages/masmorra`, from E-OS's Dungeon Crawler. Go down a dungeon made anew on each floor. Fight bats,
skeletons and goblins, open chests, learn spells and trade with a merchant. Every third floor holds a boss.

- **Controls:**
  - **Walking:** the D-pad or the stick moves a tile at a time (held: every 0.15 s, twice that in a swamp).
    Walking into an enemy strikes it.
  - **Red:** strikes ahead, or opens the chest ahead.
  - **Yellow:** opens the spellbook, from level 2. Bola de fogo and Teleporte then ask for a tile, up to 6 away:
    the D-pad aims, red casts, yellow goes back to the list.
  - **Blue:** opens the bag. Red uses an item; blue or yellow closes it.
  - **Start:** pauses. The game waits while a panel is open.
- **Lights:** yellow is lit while a spell can be cast, blue while life is at a quarter or less and a potion is in
  the bag. A blow taken rumbles a controller that can. A level up flashes every light; dying flashes red.
- **Floors** (32 x 28 tiles, the view following the player, a map of what was seen at the top right):

  | Floors | Land | The map | Its tiles |
  |---|---|---|---|
  | 1-4 | dungeon | 4 to 6 rooms joined by corridors, doors; from floor 2, half the time a locked door | none |
  | 5-9 | cave | a cave grown by a cellular automaton | swamp: slows for 2 s |
  | 10-14 | forest | rooms and corridors | poison flowers: 2 poison |
  | 15 on | hell | a cave | lava: 3 harm, cannot be walked on |

  - The stairs are in the furthest room or the cave's furthest point. Chests (1 to 3) hold an item, plus gold 30%
    of the time. On a floor with a locked door, the first chest opened holds its key.
  - Only the tiles within 5 of the player are in sight; those seen before stay dim.
- **Enemies:** 3 more each floor, up to 10, stronger the deeper (health +10% a floor, attack every 3, defence
  every 5).
  - **Bats** (health 4) flit about.
  - **Skeletons** (8) and **goblins** (14) chase the player from 9 tiles. A goblin within 2 moves twice as fast.
  - Each blow does attack minus defence, give or take 1, at least 1.
  - A kill gives experience, gold, 1 mana and a 25% chance of a potion. Kills less than 3 s apart make a combo:
    2 more gold for each kill in it.
- **Bosses** (2 x 2 tiles, in an 11 x 9 room, a bar under the strip; stronger each time round):
  - Floors 3, 12, 21...: the **Dragão** (health 45). Every fourth turn it breathes fire on the 3 x 3 around the
    player, shown half a second before. In its last phase it strikes twice.
  - Floors 6, 15...: the **Lich** (40). It teleports and casts bolts at the player's tile. Its specials poison, and
    in its last phase also summon two skeletons.
  - Floors 9, 18...: the **Golem** (65). It turns red for a turn, then strikes twice as hard. Its specials drop
    rocks around the player, and in its last phase also stun for 0.6 s.
  - At 60% and 30% health a boss enrages: a new colour, and a special every 4 s.
  - Beaten: the stairs appear in the middle of the room.
- **The player:** 20 health, attack 3, defence 1, 20 mana.
  - Each level needs 10 + 5 x level experience. A level gives +3 health, +1 attack, +3 mana, +1 defence every
    third level, and refills life and mana.
- **Spells:**

  | Spell | Mana | Wait | From level | What it does |
  |---|---|---|---|---|
  | Bola de fogo | 5 | 2 s | 2 | 8 harm to the enemy on the tile aimed at |
  | Onda de gelo | 8 | 4 s | 3 | 4 harm to all around, slowed for 2 s |
  | Cura | 6 | 6 s | 2 | 10 health back |
  | Teleporte | 4 | 8 s | 4 | to a free tile in sight |
  | Escudo | 7 | 10 s | 5 | no harm for 3 s |

- **Items** (a bag of 8): Poção de vida (+8 health), Gema de poder (+1 attack), Peça de escudo (+1 defence), Chave
  (opens a locked door when walked into), Vida máx. +5 (and full health).
- **The merchant**, Tuna: from floor 2, on 40% of the floors that have no boss. Walk into him once a floor:

  | Item | Buy | Sell |
  |---|---|---|
  | Poção de vida | 15 | 8 |
  | Gema de poder | 30 | 15 |
  | Peça de escudo | 25 | 12 |
  | Chave | 20 | 10 |

- **Saving:** each floor's start is saved in player 1's user's saved state `masmorra`: the floor, the player, the
  bag, the counts. The title then offers to go on from that floor's start (red), or a new game (green). Dying
  clears the save.
- **Records:** the deepest floor of a run, when the run ends: by dying, by a new game over the saved run, or by
  Restart in the pause menu. Leaving from the pause menu, or closing the game, keeps the run in its save, so it is
  not a record yet.
- **Achievements**, per user (saved state `conquistas`), shown as they come and counted on the title:
  - Primeiro abate: a kill.
  - Caça-chefes: a boss beaten.
  - Rico: 100 gold.
  - Explorador: floor 10.
  - Mago: 20 spells cast.
  - Intocável: a floor cleared without harm.
- **Changed from the original:**
  - The view is 110 rows instead of 118, to fit 120.
  - The strip's texts, the messages, the panels and the boxes are sharp text.
  - The bag, the spellbook and the merchant are the FH1's menus: what cannot be chosen now is greyed, and red on it
    says why.
  - Status effects, boss specials and their warnings run on the game's own clock, so they wait while a panel is
    open or the game is paused.
  - Game over sounds the system's "lose".
- **Development** (`fh1dev.py op dev "..."`):
  - `floor N`: a new game from floor N.
  - `level N`, `hp N`, `mana N`, `gold N`.
  - `god`: no harm; again turns harm back on.
  - `auto`: it walks to the stairs (or the boss, or a chest), fights, and drinks potions by itself.
  - `merchant`, `chest`: one on the tile to the right of the player.
  - `log`: the counts.
- **On the PC:** `apps/packages/masmorra/host/suite.sh` runs these:
  - the title;
  - a first floor by hand: a chest, the bag, the spellbook, Bola de fogo's aim, the merchant, the pause, leaving,
    and going on from the save;
  - playing by itself past the dragon and the lich, then going on from the save with the level kept;
  - the lands and the other bosses;
  - dying, and the record it leaves.

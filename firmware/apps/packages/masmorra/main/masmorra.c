// Masmorra: go down floor after floor of a dungeon made anew each time (rooms and corridors, caves, a forest, hell),
// fight bats, skeletons and goblins, open chests, learn spells, trade with a merchant, and beat a boss every third
// floor (a dragon, a lich, a golem). A port of E-OS's Dungeon Crawler (github.com/emir173/esp32-console, MIT:
// LICENSE-EOS), its rules and numbers as they are, drawn on a 160 x 120 canvas shown doubled (engine/lowres.c), its
// texts and panels sharp.
//
// The D-pad or the stick walks (into an enemy: a blow); red strikes ahead or opens the chest ahead; yellow opens the
// spellbook (from level 2; Firebolt and Teleport then ask for a tile: the D-pad aims, red casts); blue opens the bag;
// Start pauses. Yellow lights while a spell can be cast, blue while life is low and a potion is in the bag; a blow
// taken rumbles. Each floor's start is saved (player 1's user's "masmorra"): the title then offers to go on from it;
// dying ends the run. The deepest floor of a run goes to the records when the run ends (dying, or a new game over
// the saved one). Achievements are kept per user ("conquistas").
//
// Development commands (fh1dev.py op dev "TEXT"): "floor N" (a new game from floor N), "level N" (the player's),
// "hp N", "mana N", "gold N", "god" (no harm, again: harm), "auto" (it walks to the stairs, fights, opens chests by
// itself), "merchant" and "chest" (one on the tile to the right), "log" (the counts).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fh1_sdk.h"
#include "arcade.h"
#include "lowres.h"
#include "tone.h"
#include "ui.h"

// ── The canvas: E-OS's 10-row strip, the map's view below it (110 rows here, 118 there) ──
#define CW 160
#define CH 120
#define HUD_H 10
#define TILE 8
#define VIEW_H (CH - HUD_H)
#define MAP_W 32
#define MAP_H 28

// ── E-OS's numbers ──
enum { T_WALL, T_FLOOR, T_DOOR, T_STAIRS, T_CHEST, T_LOCKED, T_SWAMP, T_FLOWER, T_LAVA, T_PILLAR };
enum { FOG_DARK, FOG_SEEN, FOG_VIS };
enum { BIOME_DUNGEON, BIOME_CAVE, BIOME_FOREST, BIOME_HELL };
enum { DIR_UP, DIR_RIGHT, DIR_DOWN, DIR_LEFT };
static const int8_t DIR_DX[4] = { 0, 1, 0, -1 }, DIR_DY[4] = { -1, 0, 1, 0 };

#define MIN_ROOMS 4
#define MAX_ROOMS 6
#define ROOM_MIN_W 3
#define ROOM_MAX_W 7
#define ROOM_MIN_H 3
#define ROOM_MAX_H 5
#define ROOM_PLACE_TRIES 50
#define ROOM_MARGIN 1
#define CHEST_MIN 1
#define CHEST_MAX 3
#define LOCKED_MIN_FLOOR 2
#define SPAWN_TRIES 30
#define FOG_RADIUS 5
#define BIOME_CAVE_FLOOR 5
#define BIOME_FOREST_FLOOR 10
#define BIOME_HELL_FLOOR 15
#define SPECIAL_TILES_MIN 3
#define SPECIAL_TILES_MAX 6

#define PLAYER_START_HP 20
#define PLAYER_START_ATK 3
#define PLAYER_START_DEF 1
#define XP_BASE 10
#define XP_PER_LVL 5
#define LVL_HP_BONUS 3
#define LVL_ATK_BONUS 1
#define LVL_DEF_EVERY 3
#define MOVE_REPEAT_MS 150
#define MENU_REPEAT_MS 180

enum { EN_NONE, EN_BAT, EN_SKELETON, EN_GOBLIN, EN_DRAGON, EN_LICH, EN_GOLEM };
#define MAX_ENEMIES 10
#define ENEMIES_BASE 3
#define ENEMIES_PER_FLOOR 2
#define AGGRO_RANGE 9
#define GOBLIN_RAGE_RANGE 2
#define BAT_HP 4
#define BAT_ATK 2
#define BAT_DEF 0
#define BAT_SPEED 15
#define BAT_XP 3
#define SKEL_HP 8
#define SKEL_ATK 3
#define SKEL_DEF 1
#define SKEL_SPEED 30
#define SKEL_XP 6
#define GOB_HP 14
#define GOB_ATK 5
#define GOB_DEF 2
#define GOB_SPEED 45
#define GOB_XP 10
#define BAT_PCT_BASE 50
#define BAT_PCT_DROP 5
#define BAT_PCT_MIN 15
#define GOB_PCT_PER_FL 8
#define GOB_PCT_MAX 50
#define CAVE_BAT_PCT 20
#define CAVE_GOB_PCT 20
#define FOREST_BAT_PCT 15
#define FOREST_GOB_PCT 55
#define HELL_BAT_PCT 33
#define HELL_GOB_PCT 34
#define EN_SCALE_HP_PCT 10
#define EN_SCALE_ATK_EVERY 3
#define EN_SCALE_DEF_EVERY 5
#define EN_SCALE_XP_EVERY 2
#define EN_SCALE_GOLD_EVERY 4

#define BOSS_EVERY_N_FLOORS 3
#define BOSS_SIZE 2
#define BOSS_ROOM_W 11
#define BOSS_ROOM_H 9
#define DRG_HP 45
#define DRG_ATK 6
#define DRG_DEF 2
#define DRG_SPEED 35
#define DRG_XP 35
#define LCH_HP 40
#define LCH_ATK 5
#define LCH_DEF 3
#define LCH_SPEED 40
#define LCH_XP 30
#define GLM_HP 65
#define GLM_ATK 5
#define GLM_DEF 5
#define GLM_SPEED 50
#define GLM_XP 40
#define BOSS_SCALE_HP_DIV 15
#define BOSS_SCALE_ATK_EVERY 4
#define BOSS_SCALE_DEF_EVERY 6
#define BOSS_PHASE2_PCT 60
#define BOSS_PHASE3_PCT 30
#define BOSS_SPECIAL_MS 4000
#define TELE_FIRE_MS 500
#define TELE_ROCK_MS 600
#define PHASE_FLASH_MS 200
#define BOSS_INTRO_MS 500
#define LICH_SUMMON_N 2
#define LICH_POISON_STACKS 3
#define GOLEM_STUN_MS 600
#define ROCK_RAIN_TILES 3
#define MAX_TELEGRAPHS 2
#define TELE_MAX_TILES 9
#define MAX_BOLTS 2
#define LICH_BOLT_MS 450

enum { IT_NONE, IT_POTION, IT_POWER, IT_SHIELD, IT_KEY, IT_MAXHP };
#define INV_SLOTS 8
#define POTION_HEAL 8
#define MAXHP_BONUS 5
#define DROP_POTION_PCT 25
#define CHEST_POTION_TH 40
#define CHEST_POWER_TH 60
#define CHEST_SHIELD_TH 75
#define CHEST_KEY_TH 90
#define DMG_VAR_MIN -1
#define DMG_VAR_MAX 2

enum { SP_FIREBOLT, SP_FROST, SP_HEAL, SP_TELEPORT, SP_SHIELD, SPELL_COUNT };
#define SPELLBOOK_LVL 2
#define MANA_START 20
#define MANA_PER_LVL 3
#define MANA_PER_KILL 1
#define TICK_HZ 60
static const int SPELL_MANA[SPELL_COUNT] = { 5, 8, 6, 4, 7 };
static const int SPELL_CD_S[SPELL_COUNT] = { 2, 4, 6, 8, 10 };
static const int SPELL_LVL[SPELL_COUNT] = { 2, 3, 2, 4, 5 };
#define FIREBOLT_DMG 8
#define FROST_DMG 4
#define HEAL_AMOUNT 10
#define FROST_SLOW_MS 2000
#define FROST_VISUAL_MS 200
#define SHIELD_MS 3000
#define SPELL_RANGE 6
#define POISON_TICK_DMG 1
#define POISON_MAX_STACKS 5
#define FLOWER_POISON_STACKS 2
#define SWAMP_SLOW_MS 2000
#define LAVA_DMG 3

#define GOLD_BAT 3
#define GOLD_SKEL 5
#define GOLD_GOB 8
#define GOLD_BOSS 30
#define CHEST_GOLD_PCT 30
#define CHEST_GOLD_MIN 5
#define CHEST_GOLD_MAX 15
#define MERCHANT_MIN_FLOOR 2
#define MERCHANT_PCT 40
static const int BUY_PRICE[] = { 0, 15, 30, 25, 20 }, SELL_PRICE[] = { 0, 8, 15, 12, 10 };   // by item (potion..key)
#define TRADE_ROWS 8

enum { ACH_FIRST_KILL, ACH_BOSS, ACH_RICH, ACH_DEEP, ACH_MAGE, ACH_UNTOUCHED, ACH_COUNT };
static const char *const ACH_NAME[ACH_COUNT] = { "Primeiro abate", "Caça-chefes", "Rico", "Explorador", "Mago", "Intocável" };
#define ACH_RICH_GOLD 100
#define ACH_DEEP_FLOOR 10
#define ACH_MAGE_CASTS 20
#define ACH_SHOW_MS 2000

#define MAX_PARTICLES 30
#define PARTICLE_GRAVITY 35.0f
#define PART_SPEED_MIN 20.0f
#define PART_SPEED_MAX 70.0f
#define PART_LIFE_MIN 0.35f
#define PART_LIFE_MAX 0.70f
#define PART_BIG_LIFE 0.30f
#define MAX_POPUPS 8
#define POPUP_LIFE_S 0.25f
#define POPUP_RISE 20.0f
#define MAX_SLASHES 4
#define SLASH_LIFE_S 0.06f
#define SHAKE_ATTACK 0.5f
#define SHAKE_KILL 1.0f
#define SHAKE_HURT 1.5f
#define SHAKE_DEATH 4.0f
#define SHAKE_STOMP 1.0f
#define SHAKE_DECAY 0.85f
#define SHAKE_MIN 0.1f
#define PART_N_HIT 4
#define PART_N_HURT 5
#define PART_N_KILL 10
#define PART_N_ITEM 6
#define PART_N_CHEST 8
#define PART_N_POISON 3
#define END_GUARD_MS 600
#define LEVEL_CLEAR_MS 2000
#define MSG_MS 1500
#define DT_CAP 0.05f

#define MOVE_ANIM_MS 120
#define ENEMY_ANIM_MS 130
#define HIT_FLASH_MS 90
#define ATTACK_LUNGE_PX 2
#define ATTACK_LUNGE_MS 60
#define ENEMY_LUNGE_SHOW_MS (ATTACK_LUNGE_MS * 2)
#define LEVELUP_FX_MS 800
#define LEVELUP_FX_R 16
#define BOSS_SPR_PX (BOSS_SIZE * TILE)
#define SPR_BODY_ROWS 6
#define BOSS_ANIM_SHIFT 8
#define BAT_FLAP_SHIFT 7
#define SHADOW_W_SMALL 4
#define SHADOW_W_BOSS 10
#define DECOR_1_IN 7
#define MS_PER_TICK (1000 / TICK_HZ)

// E-OS's buzzer notes
#define NOTE_E3 165
#define NOTE_G3 196
#define NOTE_A3 220
#define NOTE_B3 247
#define NOTE_C4 262
#define NOTE_E4 330
#define NOTE_F4 349
#define NOTE_G4 392
#define NOTE_A4 440
#define NOTE_C5 523
#define NOTE_D5 587
#define NOTE_E5 659
#define NOTE_G5 784
#define GLM_STOMP_FREQ 165

// E-OS's palette (RGB565, as lowres draws)
#define COL_BG 0x0000
#define COL_WALL 0x3186
#define COL_WALL_HL 0x4A49
#define COL_FLOOR 0x18E3
#define COL_FLOOR_ALT 0x2104
#define COL_STAIRS 0xFFE0
#define COL_STAIRS_GLOW 0xFFF6
#define COL_CHEST 0xFC00
#define COL_PLAYER 0x07FF
#define COL_BAT 0x780F
#define COL_SKELETON 0xC618
#define COL_GOBLIN 0x03E0
#define COL_POTION 0x07E0
#define COL_POWER 0xF800
#define COL_SHIELD 0x001F
#define COL_KEY 0xFFE0
#define COL_MAXHP 0xF81F
#define COL_HUD_LINE 0x2104
#define COL_HUD_TEXT 0xBDF7
#define COL_HP_FULL 0x07E0
#define COL_HP_MID 0xFFE0
#define COL_HP_LOW 0xF800
#define COL_SLASH 0xFFFF
#define COL_PANEL_BG 0x1082
#define COL_EMPTY_SLOT 0x630C
#define COL_MM_BG 0x10A2
#define COL_MM_WALL 0x39E7
#define COL_SWAMP 0x2A85
#define COL_SWAMP_DK 0x1963
#define COL_LAVA 0xFB20
#define COL_LAVA_DK 0xC980
#define COL_DRAGON 0x05E0
#define COL_LICH 0xA11F
#define COL_GOLEM 0xA514
#define COL_BOSS_P2 0xFD20
#define COL_BOSS_P3 0xF800
#define COL_MANA 0x34BF
static const uint16_t BIO_FLOOR[4] = { 0x18E3, 0x5142, 0x1202, 0x4882 }, BIO_FLOOR_ALT[4] = { 0x2104, 0x69C3, 0x1A83, 0x60C2 },
                      BIO_WALL[4] = { 0x3186, 0x4101, 0x0981, 0x1841 }, BIO_WALL_HL[4] = { 0x4A49, 0x7203, 0x2304, 0x4082 };
static const char *const BIOME_NAME[4] = { "a masmorra", "a caverna", "a floresta", "o inferno" };
static const char *const BIOME_ENTER[4] = { "Você chegou à masmorra!", "Você chegou à caverna!", "Você chegou à floresta!", "Você chegou ao inferno!" };
static const uint32_t BIOME_RGB[4] = { 0xc0c0c0, 0xd09060, 0x60e060, 0xff6040 };

#define HP_MID_PCT 50
#define HP_LOW_PCT 25
#define HUD_BAR_X 16
#define HUD_BAR_W 36
#define HUD_HP_Y 1
#define HUD_HP_H 4
#define HUD_MANA_Y 6
#define HUD_MANA_H 3
#define MM_X (CW - MAP_W - 3)
#define MM_Y (HUD_H + 2)
#define BOSSBAR_X 20
#define BOSSBAR_Y (HUD_H + 1)
#define BOSSBAR_W 100
#define BOSSBAR_H 4

enum { ST_TITLE, ST_PLAY, ST_BOSS_INTRO, ST_LEVEL_CLEAR, ST_GAMEOVER, ST_BAG, ST_SPELLS, ST_TARGET, ST_DIALOGUE, ST_MERCHANT };

typedef struct { int x, y, w, h; } room_t;
typedef struct {
    int x, y, px, py, hp, max_hp, atk, def, lvl, xp, xp_next, dir, mana, max_mana, gold;
    uint32_t move_ms, attack_ms;
} player_t;
typedef struct {
    bool alive;
    int type, x, y, px, py, hp, max_hp, atk, def, xp, gold, move_timer, move_counter, atk_dir;
    uint32_t slowed_until, move_ms, flash_until, attack_ms;
    uint16_t color;
} enemy_t;
typedef struct {
    bool active, alt;
    int type, x, y, px, py, hp, max_hp, atk, def, xp, phase, move_timer, move_counter, turn, atk_dir;
    uint32_t move_ms, special_at, attack_ms;
    uint16_t color;
} boss_t;
typedef struct { float x, y, vx, vy, life; uint16_t color; bool active; } particle_t;
typedef struct { float x, y, life; int val; uint16_t color; bool active; } popup_t;
typedef struct { int x, y, dir; float life; bool active; } slash_t;
typedef struct { bool active; int count, damage; uint8_t tx[TELE_MAX_TILES], ty[TELE_MAX_TILES]; uint32_t until; uint16_t color; } telegraph_t;
typedef struct { bool active; float x0, y0; int tx, ty, damage; uint32_t start; } bolt_t;

// What a floor's start keeps (E-OS's SaveManager): the floor, the counts, the player, the bag.
#define SAVE_MAGIC 0x4d534d31u
typedef struct {
    uint32_t magic;
    int32_t floor, kills, casts;
    int32_t hp, max_hp, atk, def, lvl, xp, xp_next, dir, mana, max_mana, gold;
    uint8_t bag[INV_SLOTS];
} save_t;
#define ACH_MAGIC 0x4d414348u
typedef struct { uint32_t magic, mask; } ach_t;

// The map
static uint8_t s_tiles[MAP_H][MAP_W], s_fog[MAP_H][MAP_W];
static room_t s_rooms[MAX_ROOMS];
static int s_room_n, s_start_x = 1, s_start_y = 1, s_boss_x0, s_boss_y0, s_biome, s_floor = 1;
static bool s_boss_floor, s_key_pending;

// The run
static player_t s_pl;
static int s_poison;
static uint32_t s_stun_until, s_shield_until, s_slow_until, s_levelup_at;
static enemy_t s_en[MAX_ENEMIES];
static boss_t s_boss;
static uint8_t s_bag[INV_SLOTS];
static bool s_merchant, s_merchant_talked;
static int s_merchant_x, s_merchant_y;
static int s_cd[SPELL_COUNT], s_spell_sel, s_casts, s_target_x, s_target_y;
static int s_kills, s_floor_kills, s_floor_damage, s_combo;
static bool s_died;
static uint32_t s_last_kill, s_flash_until, s_ach_mask;

// Effects
static particle_t s_part[MAX_PARTICLES];
static popup_t s_pop[MAX_POPUPS];
static slash_t s_slash[MAX_SLASHES];
static telegraph_t s_tele[MAX_TELEGRAPHS];
static bolt_t s_bolt[MAX_BOLTS];
static float s_shake;
static int s_shx, s_shy;               // the shake's offset of the map this frame

// The game
static int s_state = ST_TITLE, s_end_flags, s_held_dir = -1, s_save_floor;
static bool s_has_save, s_show_records, s_auto, s_god, s_redraw = true, s_recorded = true;
static uint32_t s_gms = 10000;         // the game's clock: it stops in the panels and the pause
static uint32_t s_state_ms, s_last_ms, s_last_draw, s_prev_keys, s_move_ms, s_rep_ms, s_auto_ms;
static float s_tick_acc, s_status_acc;
static char s_msg[48], s_ach[48];
static uint32_t s_msg_until, s_ach_until;   // the wall clock's
static ui_menu_t s_menu;
static char s_notes[TRADE_ROWS][24], s_items[TRADE_ROWS][32], s_title[48];
static int s_lights = -1;
static lr_t s_lr;

static int rnd(int lo, int hi) { return hi <= lo ? lo : lo + rand() % (hi - lo); }   // E-OS's random(lo, hi)
static void beep(int hz, int ms) { tone_play(hz, ms); }
static uint16_t dim(uint16_t c) { return (c >> 1) & 0x7BEF; }
static uint32_t rgb(uint16_t c) { return (uint32_t)((c >> 11) * 255 / 31) << 16 | (uint32_t)((c >> 5 & 63) * 255 / 63) << 8 | (c & 31) * 255 / 31; }
static int biome_for(int f) { return f >= BIOME_HELL_FLOOR ? BIOME_HELL : f >= BIOME_FOREST_FLOOR ? BIOME_FOREST : f >= BIOME_CAVE_FLOOR ? BIOME_CAVE : BIOME_DUNGEON; }

static void message(const char *s)
{
    snprintf(s_msg, sizeof(s_msg), "%s", s);
    s_msg_until = fh1_millis() + MSG_MS;
}

// ── The map (E-OS's Map.h) ──

static bool in_map(int x, int y) { return x >= 0 && x < MAP_W && y >= 0 && y < MAP_H; }
static uint8_t tile_at(int x, int y) { return in_map(x, y) ? s_tiles[y][x] : T_WALL; }
static bool player_walk(int x, int y)
{
    const uint8_t t = tile_at(x, y);
    return t == T_FLOOR || t == T_DOOR || t == T_STAIRS || t == T_SWAMP || t == T_FLOWER;
}
static bool enemy_walk(int x, int y)
{
    const uint8_t t = tile_at(x, y);
    return t == T_FLOOR || t == T_DOOR || t == T_SWAMP || t == T_FLOWER;
}
static bool room_has(const room_t *r, int x, int y) { return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h; }
static bool in_any_room(int x, int y)
{
    for (int i = 0; i < s_room_n; i++)
        if (room_has(&s_rooms[i], x, y)) return true;
    return false;
}
static bool rooms_overlap(const room_t *a, const room_t *b)
{
    return a->x - ROOM_MARGIN < b->x + b->w + ROOM_MARGIN && a->x + a->w + ROOM_MARGIN > b->x - ROOM_MARGIN &&
           a->y - ROOM_MARGIN < b->y + b->h + ROOM_MARGIN && a->y + a->h + ROOM_MARGIN > b->y - ROOM_MARGIN;
}
static void carve_room(const room_t *r)
{
    for (int y = r->y; y < r->y + r->h; y++)
        for (int x = r->x; x < r->x + r->w; x++) s_tiles[y][x] = T_FLOOR;
}
static void carve_corridor(int x1, int y1, int x2, int y2)   // across, then down
{
    int x = x1, y = y1;
    while (x != x2) {
        if (s_tiles[y][x] == T_WALL) s_tiles[y][x] = T_FLOOR;
        x += x2 > x ? 1 : -1;
    }
    while (y != y2) {
        if (s_tiles[y][x] == T_WALL) s_tiles[y][x] = T_FLOOR;
        y += y2 > y ? 1 : -1;
    }
    if (s_tiles[y][x] == T_WALL) s_tiles[y][x] = T_FLOOR;
}
static void place_doors(void)                          // a corridor's narrow tile beside a room
{
    for (int y = 1; y < MAP_H - 1; y++)
        for (int x = 1; x < MAP_W - 1; x++) {
            if (s_tiles[y][x] != T_FLOOR || in_any_room(x, y)) continue;
            const bool nh = s_tiles[y][x - 1] == T_WALL && s_tiles[y][x + 1] == T_WALL;
            const bool nv = s_tiles[y - 1][x] == T_WALL && s_tiles[y + 1][x] == T_WALL;
            if (!nh && !nv) continue;
            if (in_any_room(x - 1, y) || in_any_room(x + 1, y) || in_any_room(x, y - 1) || in_any_room(x, y + 1)) s_tiles[y][x] = T_DOOR;
        }
}
static uint8_t s_visited[MAP_H][MAP_W];
static uint16_t s_stack[MAP_W * MAP_H];
static bool flood_reaches(int sx, int sy, uint8_t target)   // locked doors, chests, lava and pillars stop it
{
    memset(s_visited, 0, sizeof(s_visited));
    int top = 0;
    s_stack[top++] = (uint16_t)(sy * MAP_W + sx);
    s_visited[sy][sx] = 1;
    while (top > 0) {
        const int idx = s_stack[--top], x = idx % MAP_W, y = idx / MAP_W;
        for (int d = 0; d < 4; d++) {
            const int nx = x + DIR_DX[d], ny = y + DIR_DY[d];
            if (!in_map(nx, ny) || s_visited[ny][nx]) continue;
            const uint8_t t = s_tiles[ny][nx];
            if (t == target) return true;
            if (t == T_WALL || t == T_PILLAR || t == T_LAVA || t == T_LOCKED || t == T_CHEST) continue;
            s_visited[ny][nx] = 1;
            s_stack[top++] = (uint16_t)(ny * MAP_W + nx);
        }
    }
    return false;
}
static void update_fog(int px, int py)                 // a circle of 5 seen now; what was seen stays dim
{
    if (s_boss_floor) return;
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++)
            if (s_fog[y][x] == FOG_VIS) s_fog[y][x] = FOG_SEEN;
    for (int dy = -FOG_RADIUS; dy <= FOG_RADIUS; dy++)
        for (int dx = -FOG_RADIUS; dx <= FOG_RADIUS; dx++)
            if (dx * dx + dy * dy <= FOG_RADIUS * FOG_RADIUS && in_map(px + dx, py + dy)) s_fog[py + dy][px + dx] = FOG_VIS;
}
static bool random_floor_in(const room_t *r, int *ox, int *oy)
{
    for (int t = 0; t < SPAWN_TRIES; t++) {
        const int x = r->x + rnd(0, r->w), y = r->y + rnd(0, r->h);
        if (s_tiles[y][x] != T_FLOOR || (x == s_start_x && y == s_start_y)) continue;
        *ox = x, *oy = y;
        return true;
    }
    return false;
}
static void boss_room(void)                            // 11 x 9 in the middle, four 2 x 2 pillars (not the lich's)
{
    const int rx = (MAP_W - BOSS_ROOM_W) / 2, ry = (MAP_H - BOSS_ROOM_H) / 2;
    s_rooms[0] = (room_t){ rx, ry, BOSS_ROOM_W, BOSS_ROOM_H };
    s_room_n = 1;
    carve_room(&s_rooms[0]);
    const bool lich = (s_floor / BOSS_EVERY_N_FLOORS - 1) % 3 == 1;
    if (!lich)
        for (int dy = 0; dy < 2; dy++)
            for (int dx = 0; dx < 2; dx++) {
                s_tiles[ry + 2 + dy][rx + 2 + dx] = T_PILLAR;
                s_tiles[ry + 2 + dy][rx + BOSS_ROOM_W - 4 + dx] = T_PILLAR;
                s_tiles[ry + BOSS_ROOM_H - 4 + dy][rx + 2 + dx] = T_PILLAR;
                s_tiles[ry + BOSS_ROOM_H - 4 + dy][rx + BOSS_ROOM_W - 4 + dx] = T_PILLAR;
            }
    s_start_x = rx + 1, s_start_y = ry + BOSS_ROOM_H / 2;
    s_boss_x0 = rx + BOSS_ROOM_W - 5, s_boss_y0 = ry + BOSS_ROOM_H / 2 - 1;
    for (int y = ry - 1; y <= ry + BOSS_ROOM_H; y++)
        for (int x = rx - 1; x <= rx + BOSS_ROOM_W; x++)
            if (in_map(x, y)) s_fog[y][x] = FOG_VIS;
}
static void special_tiles(void)                        // swamp, poison flowers, lava: by the land
{
    const uint8_t sp = s_biome == BIOME_CAVE ? T_SWAMP : s_biome == BIOME_FOREST ? T_FLOWER : s_biome == BIOME_HELL ? T_LAVA : 0;
    if (!sp) return;
    const int n = rnd(SPECIAL_TILES_MIN, SPECIAL_TILES_MAX + 1);
    for (int i = 0; i < n && s_room_n > 1; i++) {
        int x, y;
        if (random_floor_in(&s_rooms[rnd(1, s_room_n)], &x, &y)) s_tiles[y][x] = sp;
    }
}
static void cave_map(void)                             // a cellular automaton's cave (the caves and hell)
{
    static uint8_t tmp[MAP_H][MAP_W];
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++)
            s_tiles[y][x] = x == 0 || x == MAP_W - 1 || y == 0 || y == MAP_H - 1 ? T_WALL : rnd(0, 100) < 45 ? T_WALL : T_FLOOR;
    for (int step = 0; step < 4; step++) {
        for (int y = 1; y < MAP_H - 1; y++)
            for (int x = 1; x < MAP_W - 1; x++) {
                int walls = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++)
                        if ((dx || dy) && s_tiles[y + dy][x + dx] == T_WALL) walls++;
                tmp[y][x] = s_tiles[y][x] == T_WALL ? (walls >= 4 ? T_WALL : T_FLOOR) : (walls >= 5 ? T_WALL : T_FLOOR);
            }
        for (int y = 1; y < MAP_H - 1; y++)
            for (int x = 1; x < MAP_W - 1; x++) s_tiles[y][x] = tmp[y][x];
    }
    s_start_x = MAP_W / 2, s_start_y = MAP_H / 2;
    while (s_tiles[s_start_y][s_start_x] != T_FLOOR) {
        if (++s_start_x >= MAP_W - 1) s_start_x = 1, s_start_y++;
        if (s_start_y >= MAP_H - 1) s_start_y = 1, s_start_x = 1;
    }
    memset(s_visited, 0, sizeof(s_visited));           // what the start reaches; the rest walled up
    int top = 0;
    s_stack[top++] = (uint16_t)(s_start_y * MAP_W + s_start_x);
    s_visited[s_start_y][s_start_x] = 1;
    while (top > 0) {
        const int idx = s_stack[--top], x = idx % MAP_W, y = idx / MAP_W;
        for (int d = 0; d < 4; d++) {
            const int nx = x + DIR_DX[d], ny = y + DIR_DY[d];
            if (!in_map(nx, ny) || s_visited[ny][nx] || s_tiles[ny][nx] == T_WALL) continue;
            s_visited[ny][nx] = 1;
            s_stack[top++] = (uint16_t)(ny * MAP_W + nx);
        }
    }
    for (int y = 1; y < MAP_H - 1; y++)
        for (int x = 1; x < MAP_W - 1; x++)
            if (s_tiles[y][x] == T_FLOOR && !s_visited[y][x]) s_tiles[y][x] = T_WALL;
    s_room_n = 1;
    s_rooms[0] = (room_t){ 1, 1, MAP_W - 2, MAP_H - 2 };
    int best = -1, bx = s_start_x, by = s_start_y;     // the stairs: the furthest
    for (int y = 1; y < MAP_H - 1; y++)
        for (int x = 1; x < MAP_W - 1; x++)
            if (s_tiles[y][x] == T_FLOOR && s_visited[y][x]) {
                const int d = abs(x - s_start_x) + abs(y - s_start_y);
                if (d > best) best = d, bx = x, by = y;
            }
    s_tiles[by][bx] = T_STAIRS;
    const int chests = rnd(CHEST_MIN, CHEST_MAX + 1);
    for (int c = 0; c < chests; c++) {
        int x, y;
        if (random_floor_in(&s_rooms[0], &x, &y)) s_tiles[y][x] = T_CHEST;
    }
    const uint8_t sp = s_biome == BIOME_CAVE ? T_SWAMP : T_LAVA;
    const int n = rnd(SPECIAL_TILES_MIN, SPECIAL_TILES_MAX + 1);
    for (int i = 0; i < n; i++) {
        int x, y;
        if (random_floor_in(&s_rooms[0], &x, &y)) s_tiles[y][x] = sp;
    }
    update_fog(s_start_x, s_start_y);
}
static void generate_map(int floor)
{
    s_biome = biome_for(floor);
    s_boss_floor = floor % BOSS_EVERY_N_FLOORS == 0;
    for (;;) {
        memset(s_tiles, T_WALL, sizeof(s_tiles));
        memset(s_fog, FOG_DARK, sizeof(s_fog));
        s_key_pending = false;
        if (s_boss_floor) {
            boss_room();
            return;
        }
        if (s_biome == BIOME_CAVE || s_biome == BIOME_HELL) {
            cave_map();
            return;
        }
        const int wanted = rnd(MIN_ROOMS, MAX_ROOMS + 1);
        s_room_n = 0;
        for (int i = 0; i < wanted; i++)
            for (int t = 0; t < ROOM_PLACE_TRIES; t++) {
                room_t r;
                r.w = rnd(ROOM_MIN_W, ROOM_MAX_W + 1), r.h = rnd(ROOM_MIN_H, ROOM_MAX_H + 1);
                r.x = rnd(1, MAP_W - r.w - 1), r.y = rnd(1, MAP_H - r.h - 1);
                bool ok = true;
                for (int j = 0; j < s_room_n && ok; j++) ok = !rooms_overlap(&r, &s_rooms[j]);
                if (ok) {
                    s_rooms[s_room_n++] = r;
                    carve_room(&r);
                    break;
                }
            }
        if (s_room_n >= 2) break;                      // E-OS tried again (recursively) below two rooms
    }
#define RCX(r) ((r).x + (r).w / 2)
#define RCY(r) ((r).y + (r).h / 2)
    for (int i = 1; i < s_room_n; i++) carve_corridor(RCX(s_rooms[i - 1]), RCY(s_rooms[i - 1]), RCX(s_rooms[i]), RCY(s_rooms[i]));
    place_doors();
    s_start_x = RCX(s_rooms[0]), s_start_y = RCY(s_rooms[0]);
    int best_room = s_room_n - 1, best = -1;
    for (int i = 1; i < s_room_n; i++) {
        const int d = abs(RCX(s_rooms[i]) - s_start_x) + abs(RCY(s_rooms[i]) - s_start_y);
        if (d > best) best = d, best_room = i;
    }
    s_tiles[RCY(s_rooms[best_room])][RCX(s_rooms[best_room])] = T_STAIRS;
    const int chests = rnd(CHEST_MIN, CHEST_MAX + 1);
    for (int c = 0; c < chests && s_room_n > 1; c++) {
        int x, y;
        if (random_floor_in(&s_rooms[rnd(1, s_room_n)], &x, &y)) s_tiles[y][x] = T_CHEST;
    }
    special_tiles();
    if (floor >= LOCKED_MIN_FLOOR && rnd(0, 2) == 0) {   // a locked door, if a chest stays reachable (its key)
        int dx = -1, dy = -1;
        for (int t = 0; t < SPAWN_TRIES; t++) {
            const int x = rnd(1, MAP_W - 1), y = rnd(1, MAP_H - 1);
            if (s_tiles[y][x] == T_DOOR) {
                dx = x, dy = y;
                break;
            }
        }
        if (dx >= 0) {
            s_tiles[dy][dx] = T_LOCKED;
            if (flood_reaches(s_start_x, s_start_y, T_CHEST)) s_key_pending = true;
            else s_tiles[dy][dx] = T_DOOR;
        }
    }
    update_fog(s_start_x, s_start_y);
}

// ── The bag, the achievements, the save ──

static const char *item_name(int t)
{
    static const char *const n[] = { "(vazio)", "Poção de vida", "Gema de poder", "Peça de escudo", "Chave", "Vida máx. +5" };
    return t >= 0 && t <= IT_MAXHP ? n[t] : n[0];
}
static uint16_t item_color(int t)
{
    static const uint16_t c[] = { COL_HUD_TEXT, COL_POTION, COL_POWER, COL_SHIELD, COL_KEY, COL_MAXHP };
    return t >= 0 && t <= IT_MAXHP ? c[t] : COL_HUD_TEXT;
}
static int bag_count(void)
{
    int n = 0;
    for (int i = 0; i < INV_SLOTS; i++) n += s_bag[i] != IT_NONE;
    return n;
}
static int bag_count_of(int t)
{
    int n = 0;
    for (int i = 0; i < INV_SLOTS; i++) n += s_bag[i] == t;
    return n;
}
static int bag_first(int t)
{
    for (int i = 0; i < INV_SLOTS; i++)
        if (s_bag[i] == t) return i;
    return -1;
}
static bool bag_add(int t)
{
    int i = bag_first(IT_NONE);
    if (t == IT_NONE || i < 0) return false;
    s_bag[i] = (uint8_t)t;
    return true;
}

static void load_achievements(void)
{
    ach_t a;
    s_ach_mask = fh1_state_load("conquistas", &a, sizeof(a)) == (int)sizeof(a) && a.magic == ACH_MAGIC ? a.mask : 0;
}
static void unlock(int idx)
{
    if (s_ach_mask & (1u << idx)) return;
    s_ach_mask |= 1u << idx;
    const ach_t a = { ACH_MAGIC, s_ach_mask };
    fh1_state_save("conquistas", &a, sizeof(a));
    snprintf(s_ach, sizeof(s_ach), "Conquista: %s", ACH_NAME[idx]);
    s_ach_until = fh1_millis() + ACH_SHOW_MS;
    beep(NOTE_E5, 50);
}
static int ach_count(void)
{
    int n = 0;
    for (int i = 0; i < ACH_COUNT; i++) n += (s_ach_mask >> i) & 1;
    return n;
}

static bool save_game(void)
{
    save_t s = { .magic = SAVE_MAGIC, .floor = s_floor, .kills = s_kills, .casts = s_casts, .hp = s_pl.hp, .max_hp = s_pl.max_hp,
                 .atk = s_pl.atk, .def = s_pl.def, .lvl = s_pl.lvl, .xp = s_pl.xp, .xp_next = s_pl.xp_next, .dir = s_pl.dir,
                 .mana = s_pl.mana, .max_mana = s_pl.max_mana, .gold = s_pl.gold, .bag = { 0 } };
    memcpy(s.bag, s_bag, INV_SLOTS);
    return fh1_state_save("masmorra", &s, sizeof(s)) == 0;
}
static bool read_save(save_t *s)                       // E-OS's checks: a damaged save is no save
{
    if (fh1_state_load("masmorra", s, sizeof(*s)) != (int)sizeof(*s) || s->magic != SAVE_MAGIC) return false;
    if (s->floor < 1 || s->kills < 0 || s->casts < 0 || s->max_hp < 1 || s->hp < 1 || s->hp > s->max_hp || s->atk < 1 || s->def < 0 ||
        s->lvl < 1 || s->xp < 0 || s->xp_next < 1 || s->dir < DIR_UP || s->dir > DIR_LEFT || s->max_mana < 1 || s->mana < 0 ||
        s->mana > s->max_mana || s->gold < 0)
        return false;
    for (int i = 0; i < INV_SLOTS; i++)
        if (s->bag[i] > IT_MAXHP) return false;
    return true;
}
static void clear_save(void)
{
    const save_t s = { 0 };
    fh1_state_save("masmorra", &s, sizeof(s));
    s_has_save = false;
}
static void check_save(void)                           // the title's: is there a run to go on with?
{
    save_t s;
    s_has_save = read_save(&s);
    s_save_floor = s_has_save ? s.floor : 0;
}

// ── Effects (E-OS's Combat.h) ──

static void emit(float x, float y, uint16_t col, int n)
{
    for (int i = 0, k = 0; i < MAX_PARTICLES && k < n; i++) {
        particle_t *p = &s_part[i];
        if (p->active) continue;
        const float a = rnd(0, 360) * (float)M_PI / 180.0f, sp = PART_SPEED_MIN + rnd(0, (int)(PART_SPEED_MAX - PART_SPEED_MIN));
        *p = (particle_t){ x, y, cosf(a) * sp, sinf(a) * sp, PART_LIFE_MIN + rnd(0, (int)((PART_LIFE_MAX - PART_LIFE_MIN) * 100)) / 100.0f, col, true };
        k++;
    }
}
static void popup(int tx, int ty, int val, uint16_t col)
{
    for (int i = 0; i < MAX_POPUPS; i++)
        if (!s_pop[i].active) {
            s_pop[i] = (popup_t){ tx * TILE + TILE / 2, ty * TILE, POPUP_LIFE_S, val, col, true };
            return;
        }
}
static void slash(int tx, int ty, int dir)
{
    for (int i = 0; i < MAX_SLASHES; i++)
        if (!s_slash[i].active) {
            s_slash[i] = (slash_t){ tx, ty, dir, SLASH_LIFE_S, true };
            return;
        }
}
static void shake(float mag) { if (mag > s_shake) s_shake = mag; }
static telegraph_t *telegraph(uint32_t ms, uint16_t col, int dmg)
{
    for (int i = 0; i < MAX_TELEGRAPHS; i++)
        if (!s_tele[i].active) {
            s_tele[i] = (telegraph_t){ .active = true, .damage = dmg, .until = s_gms + ms, .color = col };
            return &s_tele[i];
        }
    return NULL;
}
static void telegraph_add(telegraph_t *t, int x, int y)
{
    if (!t || t->count >= TELE_MAX_TILES || !in_map(x, y) || s_tiles[y][x] == T_WALL) return;
    t->tx[t->count] = (uint8_t)x, t->ty[t->count] = (uint8_t)y;
    t->count++;
}
static void effects_update(float dt)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        particle_t *p = &s_part[i];
        if (!p->active) continue;
        p->vy += PARTICLE_GRAVITY * dt, p->x += p->vx * dt, p->y += p->vy * dt, p->life -= dt;
        if (p->life <= 0) p->active = false;
    }
    for (int i = 0; i < MAX_POPUPS; i++)
        if (s_pop[i].active) {
            s_pop[i].y -= POPUP_RISE * dt;
            if ((s_pop[i].life -= dt) <= 0) s_pop[i].active = false;
        }
    for (int i = 0; i < MAX_SLASHES; i++)
        if (s_slash[i].active && (s_slash[i].life -= dt) <= 0) s_slash[i].active = false;
    s_shake = s_shake < SHAKE_MIN ? 0 : s_shake * powf(SHAKE_DECAY, dt * TICK_HZ);   // E-OS: x0.85 a frame at 60
}
static void clear_effects(void)
{
    memset(s_part, 0, sizeof(s_part)), memset(s_pop, 0, sizeof(s_pop)), memset(s_slash, 0, sizeof(s_slash));
    memset(s_tele, 0, sizeof(s_tele)), memset(s_bolt, 0, sizeof(s_bolt));
    s_shake = 0;
    s_poison = 0, s_stun_until = s_shield_until = s_slow_until = 0;
    s_died = false;
    s_flash_until = 0, s_msg_until = 0, s_combo = 0, s_last_kill = 0, s_levelup_at = 0, s_pl.attack_ms = 0;
}

// ── The player (E-OS's Player.h) ──

static bool stunned(void) { return s_gms < s_stun_until; }
static bool shielded(void) { return s_gms < s_shield_until; }
static bool slowed(void) { return s_gms < s_slow_until; }
static void player_init(void)
{
    s_pl = (player_t){ .hp = PLAYER_START_HP, .max_hp = PLAYER_START_HP, .atk = PLAYER_START_ATK, .def = PLAYER_START_DEF, .lvl = 1,
                       .xp_next = XP_BASE + XP_PER_LVL, .dir = DIR_DOWN, .mana = MANA_START, .max_mana = MANA_START };
}
static void set_position(int x, int y) { s_pl.x = s_pl.px = x, s_pl.y = s_pl.py = y, s_pl.move_ms = 0; }
static void heal(int n) { s_pl.hp = s_pl.hp + n > s_pl.max_hp ? s_pl.max_hp : s_pl.hp + n; }
static void gain_mana(int n) { s_pl.mana = s_pl.mana + n > s_pl.max_mana ? s_pl.max_mana : s_pl.mana + n; }
static void gain_xp(int n)
{
    bool up = false;
    for (s_pl.xp += n; s_pl.xp >= s_pl.xp_next; up = true) {
        s_pl.xp -= s_pl.xp_next;
        s_pl.lvl++;
        s_pl.max_hp += LVL_HP_BONUS, s_pl.atk += LVL_ATK_BONUS;
        if (s_pl.lvl % LVL_DEF_EVERY == 0) s_pl.def++;
        s_pl.hp = s_pl.max_hp;
        s_pl.max_mana += MANA_PER_LVL, s_pl.mana = s_pl.max_mana;
        s_pl.xp_next = XP_BASE + s_pl.lvl * XP_PER_LVL;
    }
    if (!up) return;
    beep(NOTE_G5, 40);
    message("Subiu de nível!");
    s_levelup_at = s_gms;
    fh1_lights_blink(FH1_LIGHT_RED | FH1_LIGHT_YELLOW | FH1_LIGHT_BLUE | FH1_LIGHT_GREEN, 2, 120, 80);
}
static void add_gold(int g)
{
    s_pl.gold += g;
    if (s_pl.gold >= ACH_RICH_GOLD) unlock(ACH_RICH);
}
static int calc_damage(int atk, int def)
{
    const int d = atk - def + rnd(DMG_VAR_MIN, DMG_VAR_MAX);
    return d < 1 ? 1 : d;
}
static float tile_cx(int t) { return t * TILE + TILE / 2; }

static void damage_player(int dmg)
{
    if (s_died) return;
    if (shielded()) {
        popup(s_pl.x, s_pl.y, 0, COL_SHIELD);
        emit(tile_cx(s_pl.x), tile_cx(s_pl.y), COL_SHIELD, PART_N_HIT);
        beep(NOTE_G4, 40);
        return;
    }
    if (s_god) dmg = 0;
    s_pl.hp -= dmg;
    s_floor_damage += dmg;
    popup(s_pl.x, s_pl.y, dmg, COL_HP_LOW);
    emit(tile_cx(s_pl.x), tile_cx(s_pl.y), COL_HP_LOW, PART_N_HURT);
    shake(SHAKE_HURT);
    beep(NOTE_G3, 80);
    if (dmg > 0) fh1_pad_rumble(0, 80, 160, 120);
    if (s_pl.hp <= 0) {
        s_pl.hp = 0;
        s_died = true;
        shake(SHAKE_DEATH);
    }
}
static void status_tick(void)                          // once a second: poison
{
    if (s_poison <= 0) return;
    s_poison--;
    emit(tile_cx(s_pl.x), tile_cx(s_pl.y), COL_POTION, PART_N_POISON);
    if (shielded() || s_god) return;
    s_pl.hp -= POISON_TICK_DMG;
    s_floor_damage += POISON_TICK_DMG;
    popup(s_pl.x, s_pl.y, POISON_TICK_DMG, COL_POTION);
    beep(NOTE_G3, 25);
    if (s_pl.hp <= 0) {
        s_pl.hp = 0;
        s_died = true;
        shake(SHAKE_DEATH);
    }
}

// ── Enemies and bosses (E-OS's Enemies.h) ──

static const char *boss_name(int t) { return t == EN_DRAGON ? "Dragão" : t == EN_LICH ? "Lich" : "Golem"; }
static bool boss_at(int x, int y) { return s_boss.active && x >= s_boss.x && x < s_boss.x + BOSS_SIZE && y >= s_boss.y && y < s_boss.y + BOSS_SIZE; }
static int enemy_at(int x, int y)
{
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (s_en[i].alive && s_en[i].x == x && s_en[i].y == y) return i;
    return -1;
}
static int alive_count(void)
{
    int n = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) n += s_en[i].alive;
    return n;
}
static bool merchant_at(int x, int y) { return s_merchant && s_merchant_x == x && s_merchant_y == y; }
static bool enemy_blocked(int x, int y)
{
    return !enemy_walk(x, y) || enemy_at(x, y) >= 0 || (s_pl.x == x && s_pl.y == y) || boss_at(x, y) || merchant_at(x, y);
}
static void init_boss(int floor)
{
    static const int hp[] = { DRG_HP, LCH_HP, GLM_HP }, atk[] = { DRG_ATK, LCH_ATK, GLM_ATK }, def[] = { DRG_DEF, LCH_DEF, GLM_DEF },
                     spd[] = { DRG_SPEED, LCH_SPEED, GLM_SPEED }, xp[] = { DRG_XP, LCH_XP, GLM_XP };
    static const uint16_t col[] = { COL_DRAGON, COL_LICH, COL_GOLEM };
    const int i = (floor / BOSS_EVERY_N_FLOORS - 1) % 3;
    s_boss = (boss_t){ .active = true, .type = EN_DRAGON + i, .x = s_boss_x0, .y = s_boss_y0, .px = s_boss_x0, .py = s_boss_y0,
                       .hp = hp[i], .max_hp = hp[i], .atk = atk[i], .def = def[i], .xp = xp[i], .phase = 1, .move_timer = spd[i],
                       .special_at = s_gms + BOSS_SPECIAL_MS, .atk_dir = -1, .color = col[i] };
    const int over = floor - BOSS_EVERY_N_FLOORS;
    if (over > 0) {
        s_boss.max_hp += s_boss.max_hp * over / BOSS_SCALE_HP_DIV;
        s_boss.hp = s_boss.max_hp;
        s_boss.atk += over / BOSS_SCALE_ATK_EVERY, s_boss.def += over / BOSS_SCALE_DEF_EVERY, s_boss.xp += over;
    }
}
static void init_enemy(enemy_t *e, int type, int x, int y)
{
    *e = (enemy_t){ .alive = true, .type = type, .x = x, .y = y, .px = x, .py = y, .atk_dir = -1, .move_counter = rnd(0, BAT_SPEED) };
    switch (type) {
    case EN_BAT: e->hp = BAT_HP, e->atk = BAT_ATK, e->def = BAT_DEF, e->move_timer = BAT_SPEED, e->xp = BAT_XP, e->gold = GOLD_BAT, e->color = COL_BAT; break;
    case EN_GOBLIN: e->hp = GOB_HP, e->atk = GOB_ATK, e->def = GOB_DEF, e->move_timer = GOB_SPEED, e->xp = GOB_XP, e->gold = GOLD_GOB, e->color = COL_GOBLIN; break;
    default: e->hp = SKEL_HP, e->atk = SKEL_ATK, e->def = SKEL_DEF, e->move_timer = SKEL_SPEED, e->xp = SKEL_XP, e->gold = GOLD_SKEL, e->color = COL_SKELETON; break;
    }
    const int f = s_floor;                             // stronger the deeper
    e->max_hp = e->hp + e->hp * f * EN_SCALE_HP_PCT / 100;
    e->hp = e->max_hp;
    e->atk += f / EN_SCALE_ATK_EVERY, e->def += f / EN_SCALE_DEF_EVERY, e->xp += f / EN_SCALE_XP_EVERY, e->gold += f / EN_SCALE_GOLD_EVERY;
}
static void spawn_enemies(int floor)
{
    memset(s_en, 0, sizeof(s_en));
    if (s_boss_floor) return;
    int want = ENEMIES_BASE + floor * ENEMIES_PER_FLOOR, bat, gob;
    if (want > MAX_ENEMIES) want = MAX_ENEMIES;
    switch (s_biome) {
    case BIOME_CAVE: bat = CAVE_BAT_PCT, gob = CAVE_GOB_PCT; break;
    case BIOME_FOREST: bat = FOREST_BAT_PCT, gob = FOREST_GOB_PCT; break;
    case BIOME_HELL: bat = HELL_BAT_PCT, gob = HELL_GOB_PCT; break;
    default:
        bat = BAT_PCT_BASE - floor * BAT_PCT_DROP;
        if (bat < BAT_PCT_MIN) bat = BAT_PCT_MIN;
        gob = floor * GOB_PCT_PER_FL;
        if (gob > GOB_PCT_MAX) gob = GOB_PCT_MAX;
        break;
    }
    int placed = 0;
    for (int i = 0; i < want; i++) {
        const room_t *r = s_room_n > 1 ? &s_rooms[rnd(1, s_room_n)] : &s_rooms[0];
        int x, y;
        if (!random_floor_in(r, &x, &y)) continue;
        if (s_room_n == 1 && abs(x - s_start_x) + abs(y - s_start_y) < 4) continue;
        if (enemy_at(x, y) >= 0) continue;
        const int roll = rnd(0, 100);
        init_enemy(&s_en[placed++], roll < bat ? EN_BAT : roll < bat + gob ? EN_GOBLIN : EN_SKELETON, x, y);
    }
}
static void enemy_step(enemy_t *e, int d)
{
    e->px = e->x, e->py = e->y;
    e->x += DIR_DX[d], e->y += DIR_DY[d];
    e->move_ms = s_gms;
}
static void enemy_random_step(enemy_t *e)
{
    const int start = rnd(0, 4);
    for (int i = 0; i < 4; i++) {
        const int d = (start + i) % 4;
        if (!enemy_blocked(e->x + DIR_DX[d], e->y + DIR_DY[d])) {
            enemy_step(e, d);
            return;
        }
    }
}
static void enemy_chase_step(enemy_t *e)               // the longer way first, then the other
{
    const int dx = s_pl.x - e->x, dy = s_pl.y - e->y;
    const int d1 = abs(dx) >= abs(dy) ? (dx > 0 ? DIR_RIGHT : DIR_LEFT) : (dy > 0 ? DIR_DOWN : DIR_UP);
    const int d2 = abs(dx) >= abs(dy) ? (dy > 0 ? DIR_DOWN : DIR_UP) : (dx > 0 ? DIR_RIGHT : DIR_LEFT);
    if (!enemy_blocked(e->x + DIR_DX[d1], e->y + DIR_DY[d1])) enemy_step(e, d1);
    else if (!enemy_blocked(e->x + DIR_DX[d2], e->y + DIR_DY[d2])) enemy_step(e, d2);
}
static void enemy_attack(enemy_t *e)
{
    const int dx = s_pl.x - e->x, dy = s_pl.y - e->y;
    e->atk_dir = dx > 0 ? DIR_RIGHT : dx < 0 ? DIR_LEFT : dy > 0 ? DIR_DOWN : DIR_UP;
    e->attack_ms = s_gms;
    slash(s_pl.x, s_pl.y, e->atk_dir);
    damage_player(calc_damage(e->atk, s_pl.def));
}
static uint32_t s_enemy_ticks;
static void enemies_tick(void)
{
    s_enemy_ticks++;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &s_en[i];
        if (!e->alive) continue;
        const int dist = abs(s_pl.x - e->x) + abs(s_pl.y - e->y);
        int inc = e->type == EN_GOBLIN && dist <= GOBLIN_RAGE_RANGE ? 2 : 1;   // a goblin close by: twice as fast
        if (s_gms < e->slowed_until && (s_enemy_ticks & 1)) inc = 0;
        if ((e->move_counter += inc) < e->move_timer) continue;
        e->move_counter = 0;
        if (dist == 1) {
            enemy_attack(e);
            if (s_pl.hp <= 0) return;
        } else if (e->type == EN_BAT || dist > AGGRO_RANGE) enemy_random_step(e);
        else enemy_chase_step(e);
    }
}
static void summon_skeletons(int n)
{
    for (int k = 0; k < n; k++) {
        int slot = -1;
        for (int i = 0; i < MAX_ENEMIES && slot < 0; i++)
            if (!s_en[i].alive) slot = i;
        if (slot < 0) return;
        for (int t = 0; t < SPAWN_TRIES; t++) {
            int x, y;
            if (!random_floor_in(&s_rooms[0], &x, &y)) break;
            if (enemy_at(x, y) >= 0 || boss_at(x, y) || (s_pl.x == x && s_pl.y == y)) continue;
            init_enemy(&s_en[slot], EN_SKELETON, x, y);
            break;
        }
    }
}
static bool boss_blocked(int nx, int ny)
{
    for (int dy = 0; dy < BOSS_SIZE; dy++)
        for (int dx = 0; dx < BOSS_SIZE; dx++) {
            const int x = nx + dx, y = ny + dy;
            if (!enemy_walk(x, y) || enemy_at(x, y) >= 0 || (s_pl.x == x && s_pl.y == y)) return true;
        }
    return false;
}
static bool boss_adjacent(void)                        // beside one of its sides (not a corner)
{
    const bool cols = s_pl.x >= s_boss.x && s_pl.x < s_boss.x + BOSS_SIZE, rows = s_pl.y >= s_boss.y && s_pl.y < s_boss.y + BOSS_SIZE;
    return (cols && (s_pl.y == s_boss.y - 1 || s_pl.y == s_boss.y + BOSS_SIZE)) || (rows && (s_pl.x == s_boss.x - 1 || s_pl.x == s_boss.x + BOSS_SIZE));
}
static int boss_attack_dir(void)
{
    return s_pl.y < s_boss.y ? DIR_UP : s_pl.y >= s_boss.y + BOSS_SIZE ? DIR_DOWN : s_pl.x < s_boss.x ? DIR_LEFT : DIR_RIGHT;
}
static void boss_melee(void)
{
    s_boss.atk_dir = boss_attack_dir(), s_boss.attack_ms = s_gms;
    slash(s_pl.x, s_pl.y, s_boss.atk_dir);
    const int hits = s_boss.type == EN_DRAGON && s_boss.phase >= 3 ? 2 : 1;   // the dragon's third phase: twice
    for (int h = 0; h < hits && !s_died; h++) damage_player(calc_damage(s_boss.atk, s_pl.def));
}
static void boss_heavy(void)
{
    s_boss.atk_dir = boss_attack_dir(), s_boss.attack_ms = s_gms;
    slash(s_pl.x, s_pl.y, s_boss.atk_dir);
    damage_player(calc_damage(s_boss.atk * 2, s_pl.def));
}
static void boss_chase_step(void)
{
    int best = -1, best_d = 0x7fff;
    for (int d = 0; d < 4; d++) {
        const int nx = s_boss.x + DIR_DX[d], ny = s_boss.y + DIR_DY[d];
        if (boss_blocked(nx, ny)) continue;
        const int nd = abs(s_pl.x - nx) + abs(s_pl.y - ny);
        if (nd < best_d) best_d = nd, best = d;
    }
    if (best < 0) return;
    s_boss.px = s_boss.x, s_boss.py = s_boss.y;
    s_boss.x += DIR_DX[best], s_boss.y += DIR_DY[best];
    s_boss.move_ms = s_gms;
    if (s_boss.type == EN_GOLEM) shake(SHAKE_STOMP), beep(GLM_STOMP_FREQ, 15);
}
static void lich_bolt(void)
{
    for (int i = 0; i < MAX_BOLTS; i++)
        if (!s_bolt[i].active) {
            s_bolt[i] = (bolt_t){ true, (s_boss.x + 1) * TILE, (s_boss.y + 1) * TILE, s_pl.x, s_pl.y, calc_damage(s_boss.atk, s_pl.def), s_gms };
            beep(NOTE_A3, 50);
            return;
        }
}
static void boss_special(void)
{
    if (s_boss.type == EN_DRAGON) {                    // fire on the 3 x 3 around the player
        telegraph_t *t = telegraph(TELE_FIRE_MS, COL_HP_LOW, calc_damage(s_boss.atk, 0));
        if (!t) return;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) telegraph_add(t, s_pl.x + dx, s_pl.y + dy);
        beep(NOTE_A3, 50);
    } else if (s_boss.type == EN_LICH) {               // poison; in its third phase, skeletons every other time
        const bool summon = s_boss.phase >= 3 && s_boss.alt;
        s_boss.alt = !s_boss.alt;
        if (summon) {
            summon_skeletons(LICH_SUMMON_N);
            beep(NOTE_B3, 80);
            message("Esqueletos invocados!");
        } else {
            s_poison = LICH_POISON_STACKS;
            emit(tile_cx(s_pl.x), tile_cx(s_pl.y), COL_POTION, PART_N_HURT);
            beep(NOTE_G3, 80);
            message("Envenenado!");
        }
    } else {                                           // falling rocks; in its third phase, a stun every other time
        const bool stun = s_boss.phase >= 3 && s_boss.alt;
        s_boss.alt = !s_boss.alt;
        if (stun) {
            s_stun_until = s_gms + GOLEM_STUN_MS;
            emit(tile_cx(s_pl.x), tile_cx(s_pl.y), COL_STAIRS, PART_N_HURT);
            beep(NOTE_B3, 80);
            message("Atordoado!");
        } else {
            telegraph_t *t = telegraph(TELE_ROCK_MS, COL_STAIRS, calc_damage(s_boss.atk, 0));
            if (!t) return;
            telegraph_add(t, s_pl.x, s_pl.y);
            for (int k = 1; k < ROCK_RAIN_TILES; k++) telegraph_add(t, s_pl.x + rnd(-2, 3), s_pl.y + rnd(-2, 3));
            beep(NOTE_A3, 50);
        }
    }
}
static void boss_tick(void)
{
    if (!s_boss.active) return;
    if (s_boss.phase >= 2 && (int32_t)(s_gms - s_boss.special_at) >= 0) {
        boss_special();
        s_boss.special_at = s_gms + BOSS_SPECIAL_MS;
    }
    if (++s_boss.move_counter < s_boss.move_timer) return;
    s_boss.move_counter = 0;
    s_boss.turn++;
    if (s_boss.type == EN_DRAGON) {
        if (s_boss.turn % 4 == 0) {
            boss_special();
            return;
        }
    } else if (s_boss.type == EN_LICH) {               // it keeps away: teleports, casts bolts
        if (boss_adjacent()) {
            boss_melee();
            return;
        }
        const int turn = s_boss.turn % 4;
        if (turn == 0)
            for (int t = 0; t < SPAWN_TRIES; t++) {
                int tx, ty;
                if (!random_floor_in(&s_rooms[0], &tx, &ty)) continue;
                if (!boss_blocked(tx, ty)) {
                    s_boss.x = s_boss.px = tx, s_boss.y = s_boss.py = ty;
                    break;
                }
            }
        else if (turn == 2) lich_bolt();
        return;
    } else {                                           // the golem: a red warning turn, then a heavy blow or a step
        if (s_boss.turn % 4 == 3) {
            s_boss.color = COL_BOSS_P3;
            return;
        }
        if (s_boss.turn % 4 == 0) {
            s_boss.color = s_boss.phase >= 3 ? COL_BOSS_P3 : s_boss.phase == 2 ? COL_BOSS_P2 : COL_GOLEM;
            if (boss_adjacent()) boss_heavy();
            else boss_chase_step();
            return;
        }
    }
    if (boss_adjacent()) boss_melee();
    else boss_chase_step();
}
static void telegraphs_update(void)
{
    for (int i = 0; i < MAX_TELEGRAPHS; i++) {
        telegraph_t *t = &s_tele[i];
        if (!t->active || s_gms < t->until) continue;
        t->active = false;
        bool hit = false;
        for (int k = 0; k < t->count; k++) {
            emit(tile_cx(t->tx[k]), tile_cx(t->ty[k]), t->color, PART_N_HIT);
            hit |= s_pl.x == t->tx[k] && s_pl.y == t->ty[k];
        }
        if (hit && t->damage > 0) damage_player(t->damage);
    }
}
static void bolts_update(void)
{
    for (int i = 0; i < MAX_BOLTS; i++) {
        bolt_t *b = &s_bolt[i];
        if (!b->active || s_gms - b->start < LICH_BOLT_MS) continue;
        b->active = false;
        emit(tile_cx(b->tx), tile_cx(b->ty), COL_LICH, PART_N_HIT);
        if (s_pl.x == b->tx && s_pl.y == b->ty) damage_player(b->damage);
    }
}

// ── Combat ──

static void hurt_enemy(int ei, int dmg)
{
    enemy_t *e = &s_en[ei];
    const float cx = tile_cx(e->x), cy = tile_cx(e->y);
    e->hp -= dmg;
    e->flash_until = s_gms + HIT_FLASH_MS;
    popup(e->x, e->y, dmg, COL_HUD_TEXT);
    emit(cx, cy, e->color, PART_N_HIT);
    if (e->hp > 0) {
        beep(NOTE_E4, 30);
        return;
    }
    e->alive = false;
    s_kills++, s_floor_kills++;
    beep(NOTE_C5, 40);
    shake(SHAKE_KILL);
    emit(cx, cy, e->color, PART_N_KILL);
    s_combo = s_gms - s_last_kill <= 3000 ? s_combo + 1 : 1;   // kills within 3 s: a combo, more gold
    s_last_kill = s_gms;
    int gold = e->gold;
    if (s_combo > 1) {
        char b[48];
        gold += s_combo * 2;
        snprintf(b, sizeof(b), "Combo x%d! +%d de ouro", s_combo, gold);
        message(b);
    }
    add_gold(gold);
    gain_mana(MANA_PER_KILL);
    unlock(ACH_FIRST_KILL);
    if (rnd(0, 100) < DROP_POTION_PCT && bag_add(IT_POTION) && s_combo == 1) message("Caiu uma poção!");
    gain_xp(e->xp);
}
static void damage_boss(int dmg, int hx, int hy)
{
    if (!s_boss.active) return;
    s_boss.hp -= dmg;
    s_flash_until = s_gms + HIT_FLASH_MS;
    popup(hx, hy, dmg, COL_HUD_TEXT);
    emit(tile_cx(hx), tile_cx(hy), s_boss.color, PART_N_HIT);
    if (s_boss.hp <= 0) {                              // down: the stairs in the middle of the room
        static const tone_note_t win[] = { { NOTE_E3, 150 }, { NOTE_C5, 50 }, { NOTE_E5, 50 }, { NOTE_G5, 40 } };
        s_boss.hp = 0, s_boss.active = false;
        s_kills++, s_floor_kills++;
        shake(SHAKE_DEATH);
        emit(s_boss.x * TILE + TILE, s_boss.y * TILE + TILE, s_boss.color, PART_N_KILL);
        add_gold(GOLD_BOSS);
        gain_mana(MANA_PER_KILL);
        unlock(ACH_BOSS);
        gain_xp(s_boss.xp);
        s_tiles[MAP_H / 2][MAP_W / 2] = T_STAIRS;
        tone_melody(win, 4, 10);
        message("Surgiu a escada!");
        fh1_lights_blink(FH1_LIGHT_RED | FH1_LIGHT_YELLOW | FH1_LIGHT_BLUE | FH1_LIGHT_GREEN, 3, 150, 100);
        return;
    }
    beep(NOTE_E4, 40);
    const int pct = s_boss.hp * 100 / s_boss.max_hp, want = pct <= BOSS_PHASE3_PCT ? 3 : pct <= BOSS_PHASE2_PCT ? 2 : 1;
    if (want > s_boss.phase) {                         // enraged: redder, its specials sooner
        s_boss.phase = want;
        s_boss.color = want >= 3 ? COL_BOSS_P3 : COL_BOSS_P2;
        s_boss.special_at = s_gms + BOSS_SPECIAL_MS / 2;
        beep(NOTE_B3, 80);
        shake(SHAKE_KILL);
        s_flash_until = s_gms + PHASE_FLASH_MS;
        message("O chefe se enfureceu!");
    }
}
static void player_attack(int dir)
{
    s_pl.dir = dir, s_pl.attack_ms = s_gms;
    const int tx = s_pl.x + DIR_DX[dir], ty = s_pl.y + DIR_DY[dir];
    slash(tx, ty, dir);
    shake(SHAKE_ATTACK);
    if (boss_at(tx, ty)) {
        damage_boss(calc_damage(s_pl.atk, s_boss.def), tx, ty);
        return;
    }
    const int ei = enemy_at(tx, ty);
    if (ei < 0) beep(NOTE_A4, 25);
    else hurt_enemy(ei, calc_damage(s_pl.atk, s_en[ei].def));
}

// ── Spells (E-OS's Spells.h) ──

static const char *spell_name(int s)
{
    static const char *const n[] = { "Bola de fogo", "Onda de gelo", "Cura", "Teleporte", "Escudo" };
    return n[s];
}
static uint16_t spell_color(int s)
{
    static const uint16_t c[] = { COL_POWER, COL_SHIELD, COL_POTION, COL_PLAYER, COL_MANA };
    return c[s];
}
static int cd_seconds(int s) { return (s_cd[s] + TICK_HZ - 1) / TICK_HZ; }
static bool spell_ready(int s) { return s_pl.lvl >= SPELL_LVL[s] && s_cd[s] == 0 && s_pl.mana >= SPELL_MANA[s]; }
static bool any_spell_ready(void)
{
    for (int s = 0; s < SPELL_COUNT; s++)
        if (spell_ready(s)) return true;
    return false;
}
static bool cast_at(int s, int tx, int ty)
{
    const float pcx = tile_cx(s_pl.x), pcy = tile_cx(s_pl.y);
    switch (s) {
    case SP_FIREBOLT: {
        const int ei = enemy_at(tx, ty);
        if (ei < 0 && !boss_at(tx, ty)) {
            message("Nenhum alvo!");
            return false;
        }
        beep(NOTE_A3, 50);
        emit(tile_cx(tx), tile_cx(ty), COL_POWER, PART_N_KILL);
        if (ei >= 0) hurt_enemy(ei, FIREBOLT_DMG);
        else damage_boss(FIREBOLT_DMG, tx, ty);
        break;
    }
    case SP_FROST: {                                   // the 3 x 3 around the player: hurt and slowed
        beep(NOTE_C4, 60);
        telegraph_t *vis = telegraph(FROST_VISUAL_MS, COL_SHIELD, 0);
        bool boss_hit = false;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                const int x = s_pl.x + dx, y = s_pl.y + dy, ei = enemy_at(x, y);
                telegraph_add(vis, x, y);
                if (ei >= 0) {
                    s_en[ei].slowed_until = s_gms + FROST_SLOW_MS;
                    hurt_enemy(ei, FROST_DMG);
                }
                if (boss_at(x, y) && !boss_hit) {
                    boss_hit = true;
                    damage_boss(FROST_DMG, x, y);
                }
            }
        break;
    }
    case SP_HEAL:
        if (s_pl.hp >= s_pl.max_hp) {
            message("A vida já está cheia!");
            return false;
        }
        heal(HEAL_AMOUNT);
        beep(NOTE_E5, 40);
        emit(pcx, pcy, COL_POTION, PART_N_ITEM);
        message("Vida +10!");
        break;
    case SP_TELEPORT: {
        const bool ok = in_map(tx, ty) && s_fog[ty][tx] == FOG_VIS && player_walk(tx, ty) && tile_at(tx, ty) != T_STAIRS &&
                        enemy_at(tx, ty) < 0 && !boss_at(tx, ty) && !merchant_at(tx, ty) && abs(tx - s_pl.x) <= SPELL_RANGE &&
                        abs(ty - s_pl.y) <= SPELL_RANGE;
        if (!ok) {
            message("Não dá para ir até lá!");
            return false;
        }
        emit(pcx, pcy, COL_PLAYER, PART_N_ITEM);
        s_pl.x = s_pl.px = tx, s_pl.y = s_pl.py = ty, s_pl.dir = DIR_DOWN;
        update_fog(tx, ty);
        emit(tile_cx(tx), tile_cx(ty), COL_PLAYER, PART_N_ITEM);
        beep(NOTE_C5, 30);
        break;
    }
    case SP_SHIELD:
        s_shield_until = s_gms + SHIELD_MS;
        beep(NOTE_G4, 40);
        emit(pcx, pcy, COL_SHIELD, PART_N_ITEM);
        message("Escudo ativo!");
        break;
    default: return false;
    }
    s_pl.mana -= SPELL_MANA[s];
    s_cd[s] = SPELL_CD_S[s] * TICK_HZ;
    if (++s_casts >= ACH_MAGE_CASTS) unlock(ACH_MAGE);
    return true;
}

// ── The floors (E-OS's dungeon.ino) ──

static void spawn_merchant(void)
{
    for (int t = 0; t < SPAWN_TRIES; t++) {
        int x, y;
        if (s_room_n > 1) {
            if (!random_floor_in(&s_rooms[rnd(1, s_room_n)], &x, &y)) continue;
        } else {
            if (!random_floor_in(&s_rooms[0], &x, &y)) continue;
            if (abs(x - s_start_x) + abs(y - s_start_y) < 5) continue;
        }
        if (enemy_at(x, y) >= 0) continue;
        s_merchant = true, s_merchant_x = x, s_merchant_y = y;
        return;
    }
}
static void start_floor(void)
{
    generate_map(s_floor);
    set_position(s_start_x, s_start_y);
    update_fog(s_pl.x, s_pl.y);
    s_boss.active = false;
    if (s_boss_floor) init_boss(s_floor);
    spawn_enemies(s_floor);
    s_merchant = s_merchant_talked = false;
    if (!s_boss_floor && s_floor >= MERCHANT_MIN_FLOOR && rnd(0, 100) < MERCHANT_PCT) spawn_merchant();
    clear_effects();
    s_floor_kills = s_floor_damage = 0;
    s_tick_acc = s_status_acc = 0;
    s_held_dir = -1;
    if (s_floor >= ACH_DEEP_FLOOR) unlock(ACH_DEEP);
    if (!save_game()) message("Não foi possível salvar");
}
static void begin_floor_play(void)
{
    s_held_dir = -1;
    s_state_ms = fh1_millis();
    if (s_boss_floor) {
        beep(NOTE_G3, 100);
        s_state = ST_BOSS_INTRO;
    } else s_state = ST_PLAY;
}
static void new_game(int floor)
{
    player_init();
    memset(s_bag, 0, sizeof(s_bag));
    memset(s_cd, 0, sizeof(s_cd));
    s_spell_sel = s_casts = 0;
    s_kills = 0;
    s_floor = floor;
    s_recorded = false;
    load_achievements();
    start_floor();
    begin_floor_play();
}
static void continue_game(void)
{
    save_t s;
    if (!read_save(&s)) {
        clear_save();
        new_game(1);
        message("Jogo salvo inválido: novo jogo");
        return;
    }
    player_init();
    s_pl.hp = s.hp, s_pl.max_hp = s.max_hp, s_pl.atk = s.atk, s_pl.def = s.def, s_pl.lvl = s.lvl, s_pl.xp = s.xp;
    s_pl.xp_next = s.xp_next, s_pl.dir = s.dir, s_pl.mana = s.mana, s_pl.max_mana = s.max_mana, s_pl.gold = s.gold;
    memcpy(s_bag, s.bag, INV_SLOTS);
    memset(s_cd, 0, sizeof(s_cd));
    s_spell_sel = 0, s_casts = s.casts, s_kills = s.kills, s_floor = s.floor;
    s_recorded = false;
    load_achievements();
    start_floor();
    begin_floor_play();
}
static void record(void)                               // once a run, when it ends: the deepest floor
{
    if (s_recorded) return;
    s_recorded = true;
    s_end_flags = arcade_score(s_floor);
}
static void go_title(void)
{
    s_state = ST_TITLE;
    s_recorded = true;                                 // left half way: the run waits in its save
    s_auto = false;
    check_save();
    load_achievements();
}
static void go_level_clear(void)
{
    static const tone_note_t fanfare[] = { { NOTE_C5, 50 }, { NOTE_E5, 50 }, { NOTE_G5, 40 } };
    if (s_floor_damage == 0) unlock(ACH_UNTOUCHED);
    tone_melody(fanfare, 3, 10);
    s_state = ST_LEVEL_CLEAR;
    s_state_ms = fh1_millis();
}
static void go_game_over(void)
{
    clear_save();
    record();
    arcade_sound(FH1_SND_LOSE);
    fh1_pad_rumble(0, 160, 255, 300);
    fh1_lights_blink(FH1_LIGHT_RED, 3, 150, 100);
    s_auto = false;
    s_state = ST_GAMEOVER;
    s_state_ms = fh1_millis();
}
static void open_chest(int tx, int ty)
{
    static const tone_note_t chime[] = { { NOTE_C5, 30 }, { NOTE_E5, 30 } };
    if (bag_count() >= INV_SLOTS) {
        message("Mochila cheia!");
        return;
    }
    int it;
    if (s_key_pending && bag_count_of(IT_KEY) == 0) s_key_pending = false, it = IT_KEY;   // the locked door's key first
    else {
        const int r = rnd(0, 100);
        it = r < CHEST_POTION_TH ? IT_POTION : r < CHEST_POWER_TH ? IT_POWER : r < CHEST_SHIELD_TH ? IT_SHIELD : r < CHEST_KEY_TH ? IT_KEY : IT_MAXHP;
    }
    bag_add(it);
    s_tiles[ty][tx] = T_FLOOR;
    tone_melody(chime, 2, 10);
    emit(tile_cx(tx), tile_cx(ty), COL_CHEST, PART_N_CHEST);
    if (rnd(0, 100) < CHEST_GOLD_PCT) {
        const int g = rnd(CHEST_GOLD_MIN, CHEST_GOLD_MAX + 1);
        char b[48];
        add_gold(g);
        snprintf(b, sizeof(b), "%s +%d de ouro", item_name(it), g);
        message(b);
    } else message(item_name(it));
}
static bool use_item(int slot)                         // E-OS's applyItemEffect: false, kept
{
    const int t = s_bag[slot];
    switch (t) {
    case IT_POTION:
        if (s_pl.hp >= s_pl.max_hp) {
            message("A vida já está cheia!");
            return false;
        }
        heal(POTION_HEAL);
        message("Vida +8!");
        break;
    case IT_POWER: s_pl.atk++, message("Ataque +1!"); break;
    case IT_SHIELD: s_pl.def++, message("Defesa +1!"); break;
    case IT_KEY: message("Ande até a porta trancada"); return false;
    case IT_MAXHP: s_pl.max_hp += MAXHP_BONUS, s_pl.hp = s_pl.max_hp, message("Vida máxima +5!"); break;
    default: return false;
    }
    beep(NOTE_C5, 35);
    emit(tile_cx(s_pl.x), tile_cx(s_pl.y), item_color(t), PART_N_ITEM);
    s_bag[slot] = IT_NONE;
    return true;
}
static void try_move(int d)
{
    if (stunned()) return;
    s_pl.dir = d;
    const int nx = s_pl.x + DIR_DX[d], ny = s_pl.y + DIR_DY[d];
    if (boss_at(nx, ny) || enemy_at(nx, ny) >= 0) {
        player_attack(d);
        return;
    }
    if (merchant_at(nx, ny)) {
        if (s_merchant_talked) message("Esgotado!");
        else {
            s_merchant_talked = true;
            s_state = ST_DIALOGUE;
            beep(NOTE_C5, 100);
        }
        return;
    }
    if (tile_at(nx, ny) == T_LOCKED) {
        const int k = bag_first(IT_KEY);
        if (k >= 0) {
            s_bag[k] = IT_NONE;
            s_tiles[ny][nx] = T_DOOR;
            beep(NOTE_D5, 40);
            message("Porta aberta!");
        } else message("Trancada! Falta a chave");
        return;
    }
    if (tile_at(nx, ny) == T_LAVA) {
        damage_player(LAVA_DMG);
        message("A lava queima!");
        return;
    }
    if (!player_walk(nx, ny)) return;
    s_pl.px = s_pl.x, s_pl.py = s_pl.y;
    s_pl.x = nx, s_pl.y = ny;
    s_pl.move_ms = s_gms;
    update_fog(nx, ny);
    const uint8_t t = s_tiles[ny][nx];
    if (t == T_SWAMP) {
        if (!slowed()) message("Pântano! Mais devagar");
        s_slow_until = s_gms + SWAMP_SLOW_MS;
    } else if (t == T_FLOWER) {
        s_poison = s_poison + FLOWER_POISON_STACKS > POISON_MAX_STACKS ? POISON_MAX_STACKS : s_poison + FLOWER_POISON_STACKS;
        emit(tile_cx(nx), tile_cx(ny), COL_POTION, PART_N_POISON);
        message("Flor venenosa!");
    }
    if (t == T_STAIRS) go_level_clear();
}
static void interact(void)                             // red: the chest ahead, or a blow
{
    if (stunned()) return;
    const int tx = s_pl.x + DIR_DX[s_pl.dir], ty = s_pl.y + DIR_DY[s_pl.dir];
    if (tile_at(tx, ty) == T_CHEST) open_chest(tx, ty);
    else player_attack(s_pl.dir);
}
static bool spell_refused(int s)                       // why it cannot be cast now (a message), or false
{
    char b[48];
    if (s_pl.lvl < SPELL_LVL[s]) snprintf(b, sizeof(b), "Precisa do nível %d!", SPELL_LVL[s]);
    else if (s_cd[s] > 0) snprintf(b, sizeof(b), "Recarga: %d s", cd_seconds(s));
    else if (s_pl.mana < SPELL_MANA[s]) snprintf(b, sizeof(b), "Falta mana!");
    else return false;
    message(b);
    return true;
}
static bool trade_refused(int row)
{
    const int t = row % 4 + 1;
    if (row < 4 && s_pl.gold < BUY_PRICE[t]) message("Falta ouro!");
    else if (row < 4 && bag_count() >= INV_SLOTS) message("Mochila cheia!");
    else if (row >= 4 && bag_first(t) < 0) message("Nada para vender!");
    else return false;
    return true;
}
static void trade(int row)                             // rows 0-3 buy, 4-7 sell: potion, gem, shield, key
{
    const int t = row % 4 + 1;
    if (trade_refused(row)) return;
    if (row < 4) {
        s_pl.gold -= BUY_PRICE[t];
        bag_add(t);
        beep(NOTE_E5, 30);
        message("Comprado!");
    } else {
        s_bag[bag_first(t)] = IT_NONE;
        add_gold(SELL_PRICE[t]);
        beep(NOTE_C5, 30);
        message("Vendido!");
    }
}

// ── The panels: the bag, the spellbook, the merchant (ui_menu) ──

static void bag_menu(void)
{
    static const char *const effect[] = { NULL, "+8 vida", "+1 ataque", "+1 defesa", "porta", "+5 vida" };
    const int sel = s_menu.sel;
    memset(&s_menu, 0, sizeof(s_menu));
    s_menu.title = "Mochila";
    s_menu.n = INV_SLOTS;
    s_menu.sel = sel;
    for (int i = 0; i < INV_SLOTS; i++) {
        s_menu.items[i] = item_name(s_bag[i]);
        s_menu.notes[i] = s_bag[i] <= IT_MAXHP ? effect[s_bag[i]] : NULL;
        s_menu.colors[i] = s_bag[i] ? rgb(item_color(s_bag[i])) : 0x707070;
        if (!s_bag[i]) s_menu.off |= 1u << i;
    }
}
static void spell_menu(void)
{
    const int sel = s_menu.sel;
    memset(&s_menu, 0, sizeof(s_menu));
    snprintf(s_title, sizeof(s_title), "Magias (mana %d/%d)", s_pl.mana, s_pl.max_mana);
    s_menu.title = s_title;
    s_menu.n = SPELL_COUNT;
    s_menu.sel = sel;
    for (int s = 0; s < SPELL_COUNT; s++) {
        s_menu.items[s] = spell_name(s);
        if (s_pl.lvl < SPELL_LVL[s]) snprintf(s_notes[s], sizeof(s_notes[s]), "nível %d", SPELL_LVL[s]), s_menu.note_colors[s] = 0x707070;
        else if (s_cd[s] > 0) snprintf(s_notes[s], sizeof(s_notes[s]), "%d s", cd_seconds(s)), s_menu.note_colors[s] = 0xff5050;
        else snprintf(s_notes[s], sizeof(s_notes[s]), "%d mana", SPELL_MANA[s]), s_menu.note_colors[s] = rgb(COL_MANA);
        s_menu.notes[s] = s_notes[s];
        s_menu.colors[s] = s_pl.lvl < SPELL_LVL[s] ? 0x707070 : rgb(spell_color(s));
        if (!spell_ready(s)) s_menu.off |= 1u << s;
    }
}
static void merchant_menu(void)
{
    const int sel = s_menu.sel;
    memset(&s_menu, 0, sizeof(s_menu));
    snprintf(s_title, sizeof(s_title), "Mercador Tuna (ouro: %d)", s_pl.gold);
    s_menu.title = s_title;
    s_menu.n = TRADE_ROWS;
    s_menu.sel = sel;
    for (int r = 0; r < TRADE_ROWS; r++) {
        const int t = r % 4 + 1;
        snprintf(s_items[r], sizeof(s_items[r]), "%s %s", r < 4 ? "Comprar" : "Vender", item_name(t));
        snprintf(s_notes[r], sizeof(s_notes[r]), "%d", r < 4 ? BUY_PRICE[t] : SELL_PRICE[t]);
        s_menu.items[r] = s_items[r], s_menu.notes[r] = s_notes[r];
        s_menu.colors[r] = r < 4 ? 0x80ff80 : 0xffb040;
        s_menu.note_colors[r] = 0xffff40;
        if ((r < 4 && (s_pl.gold < BUY_PRICE[t] || bag_count() >= INV_SLOTS)) || (r >= 4 && bag_first(t) < 0)) s_menu.off |= 1u << r;
    }
}
static void open_panel(int state)
{
    s_state = state;
    s_menu.sel = 0;
    arcade_sound(FH1_SND_OPEN);
}

// ── Development: playing by itself ──

static int s_from[MAP_H * MAP_W];
static uint16_t s_queue[MAP_H * MAP_W];
static int path_step(bool to_chest)                    // the first step toward the boss, the stairs or a chest; -1: none
{
    for (int i = 0; i < MAP_H * MAP_W; i++) s_from[i] = -1;
    const int start = s_pl.y * MAP_W + s_pl.x;
    int head = 0, tail = 0, goal = -1;
    s_from[start] = start;
    s_queue[tail++] = (uint16_t)start;
    while (head < tail && goal < 0) {
        const int i = s_queue[head++], x = i % MAP_W, y = i / MAP_W;
        for (int d = 0; d < 4 && goal < 0; d++) {
            const int nx = x + DIR_DX[d], ny = y + DIR_DY[d], j = ny * MAP_W + nx;
            if (!in_map(nx, ny) || s_from[j] >= 0) continue;
            const uint8_t t = s_tiles[ny][nx];
            const bool is_goal = s_boss.active ? boss_at(nx, ny) : to_chest ? t == T_CHEST : t == T_STAIRS;
            if (is_goal) {
                s_from[j] = i, goal = j;
                break;
            }
            const bool pass = (t == T_FLOOR || t == T_DOOR || t == T_SWAMP || t == T_FLOWER || (t == T_LOCKED && bag_first(IT_KEY) >= 0)) &&
                              !merchant_at(nx, ny);
            if (!pass) continue;
            s_from[j] = i;
            s_queue[tail++] = (uint16_t)j;
        }
    }
    if (goal < 0) return -1;
    int j = goal;
    while (s_from[j] != start) j = s_from[j];
    const int jx = j % MAP_W, jy = j / MAP_W;
    for (int d = 0; d < 4; d++)
        if (s_pl.x + DIR_DX[d] == jx && s_pl.y + DIR_DY[d] == jy) return d;
    return -1;
}
static void auto_play(uint32_t now)
{
    if (now - s_auto_ms < MOVE_REPEAT_MS) return;
    s_auto_ms = now;
    const int potion = bag_first(IT_POTION);
    if (potion >= 0 && s_pl.hp * 100 < s_pl.max_hp * 40) {
        use_item(potion);
        return;
    }
    for (int d = 0; d < 4; d++)
        if (enemy_at(s_pl.x + DIR_DX[d], s_pl.y + DIR_DY[d]) >= 0 || boss_at(s_pl.x + DIR_DX[d], s_pl.y + DIR_DY[d])) {
            try_move(d);
            return;
        }
    int d = path_step(false);
    if (d < 0) d = path_step(true);
    if (d < 0) {
        try_move(rnd(0, 4));
        return;
    }
    if (tile_at(s_pl.x + DIR_DX[d], s_pl.y + DIR_DY[d]) == T_CHEST) {
        s_pl.dir = d;
        interact();
    } else try_move(d);
}

// ── Drawing (E-OS's Renderer.h) ──

#define FILL(x, y, w, h, c) lr_fill(&s_lr, x, y, w, h, c)
#define PX(x, y, c) lr_pixel(&s_lr, x, y, c)

static int lerp_px(int from, int to, uint32_t el, uint32_t dur)
{
    if (from == to || el >= dur) return to * TILE;
    return from * TILE + (int)((int32_t)((to - from) * TILE) * (int32_t)el / (int32_t)dur);
}
static void player_pos(int *x, int *y)
{
    const uint32_t el = s_gms - s_pl.move_ms;
    *x = lerp_px(s_pl.px, s_pl.x, el, MOVE_ANIM_MS), *y = lerp_px(s_pl.py, s_pl.y, el, MOVE_ANIM_MS);
}
static int step_phase(uint32_t el, uint32_t dur, int tx, int ty) { return (el < dur / 2 ? 0 : 1) ^ ((tx + ty) & 1); }
static void shadow(int sx, int y, int w)               // the floor under a sprite darkened
{
    if (y < HUD_H || y >= CH) return;
    for (int x = sx; x < sx + w; x++)
        if (x >= 0 && x < CW) PX(x, y, dim(lr_get(&s_lr, x, y)));
}
static void camera(int *cx, int *cy)                   // the player in the middle, the map's edges kept in
{
    int px, py;
    player_pos(&px, &py);
    *cx = px + TILE / 2 - CW / 2, *cy = py + TILE / 2 - VIEW_H / 2;
    if (*cx < 0) *cx = 0;
    if (*cy < 0) *cy = 0;
    if (*cx > MAP_W * TILE - CW) *cx = MAP_W * TILE - CW;
    if (*cy > MAP_H * TILE - VIEW_H) *cy = MAP_H * TILE - VIEW_H;
}
static void floor_decor(int sx, int sy, int mx, int my, uint16_t fl)   // one tile in seven: a crack, a stone, grass...
{
    const uint8_t h = (uint8_t)((mx * 131 + my * 197) ^ (mx * my));
    if (h % DECOR_1_IN) return;
    const int px = sx + 1 + (h >> 3) % 5, py = sy + 2 + (h >> 5) % 4;
    switch (h / DECOR_1_IN % 3) {
    case 0: PX(px, py, BIO_WALL_HL[s_biome]), PX(px + 1, py + 1, BIO_WALL_HL[s_biome]); break;
    case 1: PX(px, py, dim(fl)), PX(px, py + 1, dim(fl)), PX(px + 1, py + 1, dim(fl)); break;
    default:
        switch (s_biome) {
        case BIOME_CAVE: PX(px, py, BIO_WALL[BIOME_CAVE]), PX(px + 1, py, BIO_WALL_HL[BIOME_CAVE]); break;
        case BIOME_FOREST: PX(px, py + 1, dim(COL_POTION)), PX(px + 1, py, dim(COL_POTION)), PX(px + 2, py + 1, dim(COL_POTION)); break;
        case BIOME_HELL: PX(px, py, COL_LAVA_DK), PX(px + 1, py, COL_LAVA); break;
        default: PX(px, py, dim(COL_SKELETON)), PX(px + 1, py, dim(COL_SKELETON)); break;
        }
    }
}
static void draw_tile(int sx, int sy, int mx, int my, uint8_t t, uint8_t fog)
{
    if (fog == FOG_DARK) return;
    const bool dm = fog == FOG_SEEN;
    const uint32_t ms = s_gms;
    uint16_t fl = (mx + my) & 1 ? BIO_FLOOR_ALT[s_biome] : BIO_FLOOR[s_biome];
    if (dm) fl = dim(fl);
    switch (t) {
    case T_WALL:
        FILL(sx, sy, TILE, TILE, dm ? dim(BIO_WALL[s_biome]) : BIO_WALL[s_biome]);
        lr_hline(&s_lr, sx, sy, TILE, dm ? dim(BIO_WALL_HL[s_biome]) : BIO_WALL_HL[s_biome]);
        break;
    case T_SWAMP: {
        const bool bp = ((ms >> 9) + mx + my) & 1;
        FILL(sx, sy, TILE, TILE, fl);
        FILL(sx + 1, sy + 2, 6, 4, dm ? dim(COL_SWAMP) : COL_SWAMP);
        PX(sx + 2, sy + 3 + bp, dm ? dim(COL_SWAMP_DK) : COL_SWAMP_DK), PX(sx + 5, sy + 4 - bp, dm ? dim(COL_SWAMP_DK) : COL_SWAMP_DK);
        break;
    }
    case T_FLOWER:
        FILL(sx, sy, TILE, TILE, fl);
        if (dm) break;
        lr_vline(&s_lr, sx + 3, sy + 4, 3, COL_POTION);
        PX(sx + 3, sy + 2, COL_MAXHP), PX(sx + 2, sy + 3, COL_MAXHP), PX(sx + 4, sy + 3, COL_MAXHP), PX(sx + 3, sy + 3, COL_KEY);
        break;
    case T_LAVA: {
        FILL(sx, sy, TILE, TILE, dm ? dim(COL_LAVA_DK) : COL_LAVA_DK);
        if (dm) break;
        const bool ph = ((ms >> 8) + mx + my) & 1;
        PX(sx + 2, sy + (ph ? 2 : 4), COL_LAVA), PX(sx + 5, sy + (ph ? 5 : 3), COL_LAVA);
        lr_hline(&s_lr, sx + 1, sy + (ph ? 6 : 1), 3, COL_LAVA);
        break;
    }
    case T_DOOR: FILL(sx, sy, TILE, TILE, fl); break;
    case T_STAIRS: {
        const uint16_t c = dm ? dim(COL_STAIRS) : (ms >> 8) & 1 ? COL_STAIRS : COL_STAIRS_GLOW;
        FILL(sx, sy, TILE, TILE, fl);
        FILL(sx + 1, sy + 5, 6, 2, c), FILL(sx + 2, sy + 3, 4, 2, c), FILL(sx + 3, sy + 1, 2, 2, c);
        break;
    }
    case T_CHEST:
        FILL(sx, sy, TILE, TILE, fl);
        if (dm) break;
        FILL(sx + 1, sy + 2, 6, 5, COL_CHEST);
        lr_hline(&s_lr, sx + 1, sy + 3, 6, COL_BG);
        PX(sx + 4, sy + 4, COL_KEY);
        if ((((ms >> 7) + mx + my) & 7) == 0) PX(sx + 2, sy + 2, COL_SLASH);   // a glint now and then
        break;
    case T_PILLAR: {
        const uint16_t body = dm ? dim(BIO_WALL[s_biome]) : BIO_WALL[s_biome], hl = dm ? dim(BIO_WALL_HL[s_biome]) : BIO_WALL_HL[s_biome];
        FILL(sx, sy, TILE, TILE, body);
        if (tile_at(mx, my - 1) != T_PILLAR) lr_hline(&s_lr, sx, sy, TILE, COL_BG), lr_hline(&s_lr, sx, sy + 1, TILE, hl);
        if (tile_at(mx, my + 1) != T_PILLAR) lr_hline(&s_lr, sx, sy + TILE - 1, TILE, COL_BG);
        if (tile_at(mx - 1, my) != T_PILLAR) lr_vline(&s_lr, sx, sy, TILE, COL_BG);
        if (tile_at(mx + 1, my) != T_PILLAR) lr_vline(&s_lr, sx + TILE - 1, sy, TILE, COL_BG);
        break;
    }
    case T_LOCKED: {
        const uint16_t c = dm ? dim(COL_KEY) : COL_KEY;
        FILL(sx, sy, TILE, TILE, fl);
        lr_hline(&s_lr, sx + 3, sy + 1, 2, COL_WALL);
        PX(sx + 2, sy + 2, COL_WALL), PX(sx + 5, sy + 2, COL_WALL);
        FILL(sx + 2, sy + 3, 4, 4, c);
        lr_vline(&s_lr, sx + 3, sy + 4, 2, COL_BG), lr_vline(&s_lr, sx + 4, sy + 4, 2, COL_BG);
        break;
    }
    default:
        FILL(sx, sy, TILE, TILE, fl);
        if (!dm) floor_decor(sx, sy, mx, my, fl);
        break;
    }
}
static void draw_map(int ox, int oy)                   // ox, oy: a map pixel's offset on the canvas
{
    for (int my = (HUD_H - oy) / TILE - 1; my <= (CH - oy) / TILE; my++)
        for (int mx = -ox / TILE - 1; mx <= (CW - ox) / TILE; mx++)
            if (in_map(mx, my)) draw_tile(mx * TILE + ox, my * TILE + oy, mx, my, s_tiles[my][mx], s_fog[my][mx]);
}
static void draw_player(int sx, int sy, int dir)       // a knight: helmet, tunic, sword by the attack's frame, legs by the step
{
    const uint32_t ms = s_gms, mel = ms - s_pl.move_ms;
    const bool walking = mel < MOVE_ANIM_MS && (s_pl.px != s_pl.x || s_pl.py != s_pl.y);
    const int wf = step_phase(mel, MOVE_ANIM_MS, s_pl.x, s_pl.y);
    if (ms - s_pl.attack_ms < ATTACK_LUNGE_MS) sx += DIR_DX[dir] * ATTACK_LUNGE_PX, sy += DIR_DY[dir] * ATTACK_LUNGE_PX;
    shadow(sx + 2, sy + TILE - 1, SHADOW_W_SMALL);
    const int by = sy + 1 + (!walking && ((ms >> 9) & 1));
    FILL(sx + 3, by, 2, 2, COL_HUD_TEXT);
    FILL(sx + 2, by + 2, 4, 3, COL_PLAYER);
    const uint32_t ae = ms - s_pl.attack_ms;
    const int af = ae < 50 ? 1 : ae < 120 ? 2 : 0;
    if (dir == DIR_DOWN) {
        PX(sx + 3, by + 1, COL_BG), PX(sx + 4, by + 1, COL_BG);
        lr_vline(&s_lr, sx + 1, by + 2, 2, COL_WALL_HL), lr_vline(&s_lr, sx + 6, by + 2, 2, COL_WALL_HL);
        if (af == 1) lr_vline(&s_lr, sx + 6, by + 4, 3, COL_HUD_TEXT);
        else if (af == 2) lr_hline(&s_lr, sx + 2, by + 6, 6, COL_HUD_TEXT);
        else lr_vline(&s_lr, sx + 6, by + 4, 2, COL_HUD_TEXT);
    } else if (dir == DIR_UP) {
        lr_vline(&s_lr, sx + 1, by + 2, 2, COL_WALL_HL), lr_vline(&s_lr, sx + 6, by + 2, 2, COL_WALL_HL);
        if (af == 1) lr_vline(&s_lr, sx + 6, by - 2, 3, COL_HUD_TEXT);
        else if (af == 2) lr_hline(&s_lr, sx, by - 2, 6, COL_HUD_TEXT);
        else lr_vline(&s_lr, sx + 6, by - 1, 2, COL_HUD_TEXT);
    } else if (dir == DIR_RIGHT) {
        PX(sx + 4, by + 1, COL_BG);
        lr_vline(&s_lr, sx + 3, by + 2, 2, COL_WALL_HL);
        if (af == 1) lr_hline(&s_lr, sx + 4, by + 1, 3, COL_HUD_TEXT);
        else if (af == 2) lr_vline(&s_lr, sx + 7, by, 6, COL_HUD_TEXT);
        else lr_hline(&s_lr, sx + 4, by + 3, 3, COL_HUD_TEXT);
    } else {
        PX(sx + 3, by + 1, COL_BG);
        lr_vline(&s_lr, sx + 4, by + 2, 2, COL_WALL_HL);
        if (af == 1) lr_hline(&s_lr, sx + 1, by + 1, 3, COL_HUD_TEXT);
        else if (af == 2) lr_vline(&s_lr, sx - 1, by, 6, COL_HUD_TEXT);
        else lr_hline(&s_lr, sx + 1, by + 3, 3, COL_HUD_TEXT);
    }
    const int ly = sy + 6;
    if (!walking) PX(sx + 2, ly, COL_WALL_HL), PX(sx + 5, ly, COL_WALL_HL);
    else if (dir == DIR_LEFT || dir == DIR_RIGHT) {
        const int lx = dir == DIR_LEFT ? sx + 3 : sx + 4;
        if (wf == 0) PX(lx - 1, ly, COL_WALL_HL), PX(lx + 1, ly + 1, COL_WALL_HL);
        else PX(lx + 1, ly, COL_WALL_HL), PX(lx - 1, ly + 1, COL_WALL_HL);
    } else if (wf == 0) lr_vline(&s_lr, sx + 2, ly, 2, COL_WALL_HL), PX(sx + 5, ly, COL_WALL_HL);
    else PX(sx + 2, ly, COL_WALL_HL), lr_vline(&s_lr, sx + 5, ly, 2, COL_WALL_HL);
}
static void charmap(int sx, int sy, const char *const *rows, int w, int h, uint16_t body, uint16_t dark, bool flash)
{
    for (int ry = 0; ry < h; ry++)
        for (int rx = 0; rx < w; rx++) {
            uint16_t c;
            switch (rows[ry][rx]) {
            case 'B': c = body; break;
            case 'D': c = dark; break;
            case 'K': c = COL_BG; break;
            case 'E': c = COL_HP_LOW; break;
            case 'W': c = COL_SLASH; break;
            case 'S': c = COL_SKELETON; break;
            case 'G': c = COL_POTION; break;
            case 'C': c = COL_CHEST; break;
            case 'P': c = COL_PLAYER; break;
            case 'O': c = COL_LAVA; break;
            default: continue;
            }
            PX(sx + rx, sy + ry, flash ? COL_SLASH : c);
        }
}
static const char *const SPR_BAT_F0[SPR_BODY_ROWS] = { "........", ".B....B.", "BBB..BBB", ".BBEEBB.", "..BBBB..", "...BB..." };
static const char *const SPR_BAT_F1[SPR_BODY_ROWS] = { "........", "........", "........", "BBBEEBBB", ".BBBBBB.", "...BB..." };
static const char *const SPR_GOBLIN[SPR_BODY_ROWS] = { ".B....B.", "KBBBBBBK", "KBEBBEBK", "KBBBBBBK", ".KBDDBK.", ".KBBBBK." };
static const char *const SPR_SKELETON[SPR_BODY_ROWS] = { ".BBBBBB.", ".BKBBKB.", "..BBBB..", "...BB...", ".BBBBBB.", ".BDBBDB." };
static const char *const SPR_DRG_F0[BOSS_SPR_PX] = {
    "....W......W....", "....B......B....", "....BB....BB....", ".....BBBBBB.....", ".....BEBBEB.....", ".....BBBBBB.....",
    "W.....BDDB.....W", "BB....BBBB....BB", "BBB..BBBBBB..BBB", "BBBB.BBDDBB.BBBB", ".DBBBBBDDBBBBBD.", "..DDBBBDDBBBDD..",
    ".....BBBBBB.....", "......BBBB......", ".......BBB......", "....WBBB........",
};
static const char *const SPR_DRG_F1[BOSS_SPR_PX] = {
    "....W......W....", "....B......B....", "....BB....BB....", ".....BBBBBB.....", ".....BEBBEB.....", ".....BBBBBB.....",
    "......BDDB......", "......BBBB......", ".....BBBBBB.....", "BB...BBDDBB...BB", "BBB.BBBDDBBB.BBB", "WBBBBBBDDBBBBBBW",
    ".DD..BBBBBB..DD.", "......BBBB......", ".......BBB......", "....WBBB........",
};
static const char *const SPR_LICH[BOSS_SPR_PX] = {
    ".............P..", "....BBBB.....C..", "...BBBBBBBB..C..", "...BSSSSSSB..C..", "...BSGSSGSB..C..", "....BSSSSB...C..",
    "...BBBBBBBB..C..", "..BBBBBBBBBB.C..", "..BDBBBBBBDBWC..", "..BDBBBBBBDB.C..", "..BDBBBBBBDB.C..", ".BBBBBBBBBBB.C..",
    ".BBBBBBBBBBB.C..", ".BDBDBDBDBDB.C..", ".............C..", "................",
};
static const char *const SPR_GLM_F0[BOSS_SPR_PX] = {
    "....KKKKKKK.....", "...KBDBBBDBK....", "...KBOOBOOBK....", "...KBBBBBBBK....", "..KKBBBBBBBKK...", ".KBBBBBBBBBBBK..",
    ".KBDBBBDBBBDBK..", ".KBBKBBBBBKBBK..", ".KBDKBBDBBKBDK..", ".KBBKBBBBBKBBK..", ".KKK.KBBBK.KKK..", "...KBBBBBBBK....",
    "...KBBBKBBBK....", "...KBDBKBBBK....", "...KBBBKKKKK....", "...KKKKK........",
};
static const char *const SPR_GLM_F1[BOSS_SPR_PX] = {
    "....KKKKKKK.....", "...KBDBBBDBK....", "...KBOOBOOBK....", "...KBBBBBBBK....", "..KKBBBBBBBKK...", ".KBBBBBBBBBBBK..",
    ".KBDBBBDBBBDBK..", ".KBDKBBBBBKBDK..", ".KBBKBBDBBKBBK..", ".KBBKBBBBBKBBK..", ".KKK.KBBBK.KKK..", "...KBBBBBBBK....",
    "...KBBBKBBBK....", "...KBBBKBDBK....", "...KKKKKBBBK....", ".......KKKKK....",
};
static void enemy_legs(int sx, int sy, uint16_t c, bool moving, int ph)
{
    const int ly = sy + SPR_BODY_ROWS;
    if (!moving) lr_vline(&s_lr, sx + 2, ly, 2, c), lr_vline(&s_lr, sx + 5, ly, 2, c);
    else if (ph == 0) lr_vline(&s_lr, sx + 2, ly, 2, c), PX(sx + 5, ly, c);
    else PX(sx + 2, ly, c), lr_vline(&s_lr, sx + 5, ly, 2, c);
}
static uint32_t enemy_anim_ms(const enemy_t *e)         // a step lasts as long as the time between steps
{
    uint32_t d = (uint32_t)e->move_timer * MS_PER_TICK;
    if (e->type == EN_GOBLIN && abs(s_pl.x - e->x) + abs(s_pl.y - e->y) <= GOBLIN_RAGE_RANGE) d /= 2;
    return d < ENEMY_ANIM_MS ? ENEMY_ANIM_MS : d;
}
static uint32_t boss_anim_ms(void)
{
    const uint32_t d = (uint32_t)s_boss.move_timer * MS_PER_TICK;
    return d < ENEMY_ANIM_MS ? ENEMY_ANIM_MS : d;
}
static void draw_enemy(int sx, int sy, const enemy_t *e)
{
    const uint32_t ms = s_gms;
    const bool flash = ms < e->flash_until;
    const uint16_t body = flash ? COL_SLASH : e->color, dark = dim(e->color);
    if (ms - e->attack_ms < ENEMY_LUNGE_SHOW_MS && e->atk_dir >= 0) sx += DIR_DX[e->atk_dir] * ATTACK_LUNGE_PX, sy += DIR_DY[e->atk_dir] * ATTACK_LUNGE_PX;
    shadow(sx + 2, sy + TILE - 1, SHADOW_W_SMALL);
    const uint32_t am = enemy_anim_ms(e), mel = ms - e->move_ms;
    const bool moving = mel < am && (e->px != e->x || e->py != e->y);
    const int ph = step_phase(mel, am, e->x, e->y), bob = !moving && (((ms >> 9) + e->x + e->y) & 1);
    if (e->type == EN_BAT) charmap(sx, sy, (ms >> BAT_FLAP_SHIFT) & 1 ? SPR_BAT_F1 : SPR_BAT_F0, TILE, SPR_BODY_ROWS, body, dark, flash);
    else {
        charmap(sx, sy + bob, e->type == EN_GOBLIN ? SPR_GOBLIN : SPR_SKELETON, TILE, SPR_BODY_ROWS, body, dark, flash);
        enemy_legs(sx, sy, body, moving, ph);
    }
    if (e->hp < e->max_hp && sy - 2 >= HUD_H) {         // hurt: a small bar above it
        const int w = TILE * e->hp / e->max_hp;
        lr_hline(&s_lr, sx, sy - 2, w < 1 ? 1 : w, COL_HP_LOW);
    }
}
static void draw_merchant(int sx, int sy)              // a gold-robed trader, his purse blinking
{
    shadow(sx + 2, sy + TILE - 1, SHADOW_W_SMALL);
    FILL(sx + 2, sy + 3, 4, 5, COL_CHEST);
    FILL(sx + 1, sy + 1, 6, 1, COL_KEY);
    PX(sx + 3, sy, COL_KEY), PX(sx + 4, sy, COL_KEY);
    PX(sx + 3, sy + 2, COL_BG), PX(sx + 5, sy + 2, COL_BG);
    if ((s_gms >> 8) & 1) PX(sx + 7, sy + 5, COL_KEY);
}
static void draw_boss(int sx, int sy)
{
    const uint32_t ms = s_gms;
    const bool flash = ms < s_flash_until, frame = (ms >> BOSS_ANIM_SHIFT) & 1;
    const uint16_t c = flash ? COL_SLASH : s_boss.color, dk = dim(s_boss.color);
    if (ms - s_boss.attack_ms < ENEMY_LUNGE_SHOW_MS && s_boss.atk_dir >= 0)
        sx += DIR_DX[s_boss.atk_dir] * ATTACK_LUNGE_PX, sy += DIR_DY[s_boss.atk_dir] * ATTACK_LUNGE_PX;
    shadow(sx + 3, sy + BOSS_SPR_PX - 1, SHADOW_W_BOSS);
    if (s_boss.phase >= 2 && frame) lr_rect(&s_lr, sx - 1, sy - 1, BOSS_SPR_PX + 2, BOSS_SPR_PX + 2, dk);   // enraged: an aura
    if (s_boss.type == EN_DRAGON) charmap(sx, sy, frame ? SPR_DRG_F1 : SPR_DRG_F0, BOSS_SPR_PX, BOSS_SPR_PX, c, dk, flash);
    else if (s_boss.type == EN_LICH) charmap(sx, sy + frame, SPR_LICH, BOSS_SPR_PX, BOSS_SPR_PX, c, dk, flash);
    else {                                             // the golem's legs step only as it walks
        const uint32_t mel = ms - s_boss.move_ms, am = boss_anim_ms();
        const bool walking = s_boss.move_ms && mel < am && (s_boss.px != s_boss.x || s_boss.py != s_boss.y);
        const int gf = walking ? step_phase(mel, am, s_boss.x, s_boss.y) : 0;
        charmap(sx, sy, gf ? SPR_GLM_F1 : SPR_GLM_F0, BOSS_SPR_PX, BOSS_SPR_PX, c, dk, flash);
    }
}
static void draw_entities(int ox, int oy)
{
    const uint32_t ms = s_gms;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const enemy_t *e = &s_en[i];
        if (!e->alive || s_fog[e->y][e->x] != FOG_VIS) continue;   // only those in sight
        const uint32_t am = enemy_anim_ms(e), el = ms - e->move_ms;
        const int sx = lerp_px(e->px, e->x, el, am) + ox, sy = lerp_px(e->py, e->y, el, am) + oy;
        if (sx < -TILE || sx >= CW || sy < HUD_H - TILE || sy >= CH) continue;
        draw_enemy(sx, sy, e);
        if (ms < e->slowed_until && sy - 4 >= HUD_H) PX(sx + TILE / 2, sy - 4, COL_SHIELD);
    }
    if (s_merchant && s_fog[s_merchant_y][s_merchant_x] == FOG_VIS) draw_merchant(s_merchant_x * TILE + ox, s_merchant_y * TILE + oy);
    if (s_boss.active) {
        const uint32_t el = ms - s_boss.move_ms, am = boss_anim_ms();
        draw_boss(lerp_px(s_boss.px, s_boss.x, el, am) + ox, lerp_px(s_boss.py, s_boss.y, el, am) + oy);
    }
    int wx, wy;
    player_pos(&wx, &wy);
    const int px = wx + ox, py = wy + oy;
    draw_player(px, py, s_pl.dir);
    int ix = px;
    if (py - 3 >= HUD_H) {                             // what ails the player: poison, stun, slow
        if (s_poison > 0) FILL(ix, py - 3, 2, 2, COL_POTION), ix += 3;
        if (stunned()) FILL(ix, py - 3, 2, 2, COL_KEY), ix += 3;
        if (slowed()) FILL(ix, py - 3, 2, 2, COL_EMPTY_SLOT);
    }
    if (shielded()) lr_circle(&s_lr, px + TILE / 2, py + TILE / 2, TILE / 2 + 2, COL_SHIELD);
    const uint32_t lel = ms - s_levelup_at;
    if (s_levelup_at && lel < LEVELUP_FX_MS) {         // a level up: a golden ring spreading
        const int r = 2 + (int)(LEVELUP_FX_R * lel / LEVELUP_FX_MS);
        lr_circle(&s_lr, px + TILE / 2, py + TILE / 2, r, COL_KEY);
        if (r > 5) lr_circle(&s_lr, px + TILE / 2, py + TILE / 2, r - 4, COL_SLASH);
    }
}
static void draw_effects(int ox, int oy)
{
    const uint32_t ms = s_gms;
    for (int i = 0; i < MAX_TELEGRAPHS; i++)           // where a boss's blow will fall, blinking
        for (int k = 0; s_tele[i].active && k < s_tele[i].count; k++) {
            const int sx = s_tele[i].tx[k] * TILE + ox, sy = s_tele[i].ty[k] * TILE + oy;
            if ((ms >> 6) & 1) FILL(sx + 1, sy + 1, TILE - 2, TILE - 2, dim(s_tele[i].color));
            lr_rect(&s_lr, sx, sy, TILE, TILE, s_tele[i].color);
        }
    for (int i = 0; i < MAX_BOLTS; i++) {              // the lich's bolt flying to its tile
        const bolt_t *b = &s_bolt[i];
        if (!b->active) continue;
        uint32_t el = ms - b->start;
        if (el > LICH_BOLT_MS) el = LICH_BOLT_MS;
        if ((ms >> 6) & 1) lr_rect(&s_lr, b->tx * TILE + ox, b->ty * TILE + oy, TILE, TILE, COL_LICH);
        const float t = (float)el / LICH_BOLT_MS, gx = tile_cx(b->tx), gy = tile_cx(b->ty);
        const int bx = (int)(b->x0 + (gx - b->x0) * t) + ox, by = (int)(b->y0 + (gy - b->y0) * t) + oy;
        FILL(bx - 1, by - 1, 3, 3, COL_LICH), PX(bx, by, COL_SLASH);
        PX((int)(b->x0 + (gx - b->x0) * t * 0.8f) + ox, (int)(b->y0 + (gy - b->y0) * t * 0.8f) + oy, dim(COL_LICH));
    }
    for (int i = 0; i < MAX_SLASHES; i++) {            // a blow: a bright stroke across its way
        const slash_t *s = &s_slash[i];
        if (!s->active) continue;
        const int sx = s->x * TILE + ox, sy = s->y * TILE + oy;
        if (s->dir == DIR_UP || s->dir == DIR_DOWN)
            lr_hline(&s_lr, sx + 1, sy + TILE / 2, TILE - 2, COL_SLASH), lr_hline(&s_lr, sx + 2, sy + TILE / 2 + 1, TILE - 4, COL_KEY);
        else lr_vline(&s_lr, sx + TILE / 2, sy + 1, TILE - 2, COL_SLASH), lr_vline(&s_lr, sx + TILE / 2 + 1, sy + 2, TILE - 4, COL_KEY);
    }
    for (int i = 0; i < MAX_PARTICLES; i++) {
        const particle_t *p = &s_part[i];
        if (!p->active) continue;
        if (p->life > PART_BIG_LIFE) FILL((int)p->x + ox, (int)p->y + oy, 2, 2, p->color);
        else PX((int)p->x + ox, (int)p->y + oy, p->color);
    }
}
static void draw_hud(void)                             // the strip: life and mana bars, a coin (the texts come after)
{
    FILL(0, 0, CW, HUD_H, COL_BG);
    lr_rect(&s_lr, HUD_BAR_X, HUD_HP_Y, HUD_BAR_W, HUD_HP_H, COL_HUD_LINE);
    const int pct = s_pl.max_hp > 0 ? s_pl.hp * 100 / s_pl.max_hp : 0;
    uint16_t bc = pct > HP_MID_PCT ? COL_HP_FULL : pct > HP_LOW_PCT ? COL_HP_MID : COL_HP_LOW;
    if (pct <= HP_LOW_PCT && (fh1_millis() >> 7) & 1) bc = dim(COL_HP_LOW);   // low: it throbs
    const int w = (HUD_BAR_W - 2) * s_pl.hp / (s_pl.max_hp > 0 ? s_pl.max_hp : 1);
    if (w > 0) FILL(HUD_BAR_X + 1, HUD_HP_Y + 1, w, HUD_HP_H - 2, bc);
    lr_rect(&s_lr, HUD_BAR_X, HUD_MANA_Y, HUD_BAR_W, HUD_MANA_H, COL_HUD_LINE);
    const int mw = (HUD_BAR_W - 2) * s_pl.mana / (s_pl.max_mana > 0 ? s_pl.max_mana : 1);
    if (mw > 0) FILL(HUD_BAR_X + 1, HUD_MANA_Y + 1, mw, HUD_MANA_H - 2, COL_MANA);
    lr_fill_circle(&s_lr, 119, 5, 3, COL_CHEST), PX(118, 4, COL_KEY);
    lr_hline(&s_lr, 0, HUD_H - 1, CW, COL_HUD_LINE);
    if (s_boss.active) {                               // the boss's bar, under the strip
        lr_rect(&s_lr, BOSSBAR_X, BOSSBAR_Y, BOSSBAR_W, BOSSBAR_H, COL_HUD_TEXT);
        const int bw = (BOSSBAR_W - 2) * s_boss.hp / s_boss.max_hp;
        if (bw > 0) FILL(BOSSBAR_X + 1, BOSSBAR_Y + 1, bw, BOSSBAR_H - 2, s_boss.phase >= 3 ? COL_BOSS_P3 : s_boss.phase == 2 ? COL_BOSS_P2 : COL_HP_LOW);
    }
}
static void draw_minimap(void)                         // a tile a pixel, what was seen
{
    FILL(MM_X - 1, MM_Y - 1, MAP_W + 2, MAP_H + 2, COL_MM_BG);
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++) {
            if (s_fog[y][x] == FOG_DARK) continue;
            const uint8_t t = s_tiles[y][x];
            PX(MM_X + x, MM_Y + y, t == T_WALL || t == T_PILLAR ? COL_MM_WALL : t == T_STAIRS ? COL_STAIRS : t == T_CHEST ? COL_CHEST : COL_BG);
        }
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (s_en[i].alive && s_fog[s_en[i].y][s_en[i].x] == FOG_VIS) PX(MM_X + s_en[i].x, MM_Y + s_en[i].y, COL_HP_LOW);
    if (s_merchant && s_fog[s_merchant_y][s_merchant_x] == FOG_VIS) PX(MM_X + s_merchant_x, MM_Y + s_merchant_y, COL_CHEST);
    if (s_boss.active) FILL(MM_X + s_boss.x, MM_Y + s_boss.y, BOSS_SIZE, BOSS_SIZE, COL_BOSS_P3);
    PX(MM_X + s_pl.x, MM_Y + s_pl.y, (fh1_millis() >> 8) & 1 ? COL_SLASH : COL_PLAYER);
}

static int text_w(const char *s, int scale)            // in UTF-8 characters
{
    int n = 0;
    for (; *s; s++)
        if ((*s & 0xC0) != 0x80) n++;
    return n * 8 * scale;
}
static void px_fill(uint16_t *px, int w, int h, int x, int y, int bw, int bh, uint16_t c)
{
    for (int j = y < 0 ? 0 : y; j < y + bh && j < h; j++)
        for (int i = x < 0 ? 0 : x; i < x + bw && i < w; i++) px[j * w + i] = c;
}
static void px_box(uint16_t *px, int w, int h, int x, int y, int bw, int bh, uint16_t border)
{
    px_fill(px, w, h, x, y, bw, bh, border);
    px_fill(px, w, h, x + 2, y + 2, bw - 4, bh - 4, COL_PANEL_BG);
}
static void notice(uint16_t *px, int w, int h, int y, const char *s, uint16_t border, uint32_t col)   // a line in a box
{
    const int bw = text_w(s, 1) + 16, x = (w - bw) / 2;
    px_box(px, w, h, x, y, bw, 20, border);
    fh1_px_text(px, w, h, x + 8, y + 6, s, col, 1);
}
static void dim_view(void)                             // the map dimmed behind a panel, the strip kept
{
    for (int i = HUD_H * CW; i < CW * CH; i++) s_lr.px[i] = dim(s_lr.px[i]);
}

static void draw_scene(uint16_t *px, int w, int h, bool dimmed, bool cursor)
{
    int cx, cy;
    camera(&cx, &cy);
    if (s_shake >= SHAKE_MIN) {                        // E-OS shook the map and what is on it; the strip stays
        const int m = (int)(s_shake + 1.0f);
        s_shx = rnd(-m, m + 1), s_shy = rnd(-m, m + 1);
    } else s_shx = s_shy = 0;
    const int ox = -cx + s_shx, oy = HUD_H - cy + s_shy;
    lr_clip(&s_lr, 0, HUD_H, CW, VIEW_H);
    lr_clear(&s_lr, COL_BG);
    draw_map(ox, oy);
    draw_entities(ox, oy);
    draw_effects(ox, oy);
    if (cursor) {                                      // a spell's target, as a sight
        const uint16_t c = (fh1_millis() >> 7) & 1 ? COL_SLASH : spell_color(s_spell_sel);
        const int sx = s_target_x * TILE + ox, sy = s_target_y * TILE + oy;
        lr_rect(&s_lr, sx, sy, TILE, TILE, c);
        PX(sx - 1, sy - 1, c), PX(sx + TILE, sy - 1, c), PX(sx - 1, sy + TILE, c), PX(sx + TILE, sy + TILE, c);
    }
    lr_clip(&s_lr, 0, 0, CW, CH);
    draw_hud();
    draw_minimap();
    if (dimmed) dim_view();
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    char b[24];
    fh1_px_text(px, w, h, 4, 6, "HP", rgb(COL_HUD_TEXT), 1);
    snprintf(b, sizeof(b), "Andar %d", s_floor);
    fh1_px_text(px, w, h, 112, 6, b, rgb(COL_PLAYER), 1);
    snprintf(b, sizeof(b), "Nv %d", s_pl.lvl);
    fh1_px_text(px, w, h, 186, 6, b, rgb(COL_KEY), 1);
    snprintf(b, sizeof(b), "%d", s_pl.gold);
    fh1_px_text(px, w, h, 250, 6, b, rgb(COL_CHEST), 1);
    if (dimmed) return;
    for (int i = 0; i < MAX_POPUPS; i++) {             // the blows' numbers rising
        const popup_t *p = &s_pop[i];
        if (!p->active) continue;
        if (p->val) snprintf(b, sizeof(b), "-%d", p->val);
        else snprintf(b, sizeof(b), "0");
        const int x = ((int)p->x + ox) * 2 - text_w(b, 1) / 2, y = ((int)p->y + oy) * 2 - 12;
        if (y < HUD_H * 2 || y >= h - 8) continue;
        fh1_px_text(px, w, h, x + 1, y + 1, b, 0x000000, 1);
        fh1_px_text(px, w, h, x, y, b, rgb(p->color), 1);
    }
}
static void draw_messages(uint16_t *px, int w, int h, int y)   // the message (its top at y), an achievement above it
{
    const uint32_t now = fh1_millis();
    if (now < s_msg_until && s_msg[0]) notice(px, w, h, y, s_msg, COL_HUD_LINE, rgb(COL_KEY));
    if (now < s_ach_until && s_ach[0]) notice(px, w, h, y - 26, s_ach, COL_STAIRS, rgb(COL_STAIRS));
}

static void text_shadow(uint16_t *px, int w, int h, int x, int y, const char *s, uint32_t c, uint32_t shadow_c, int scale)
{
    fh1_px_text(px, w, h, x + scale, y + scale, s, shadow_c, scale);
    fh1_px_text(px, w, h, x, y, s, c, scale);
}
static void centred(uint16_t *px, int w, int h, int y, const char *s, uint32_t c, int scale)
{
    fh1_px_text(px, w, h, (w - text_w(s, scale)) / 2, y, s, c, scale);
}
static void draw_title(uint16_t *px, int w, int h)
{
    const uint32_t ms = fh1_millis();
    const int DX = 46, DY = 50;                        // E-OS's picture: two rooms, a corridor, the player, a goblin, the stairs
    lr_clear(&s_lr, COL_BG);
    lr_rect(&s_lr, DX, DY, 26, 18, COL_WALL_HL), FILL(DX + 1, DY + 1, 24, 16, COL_FLOOR);
    lr_rect(&s_lr, DX + 42, DY + 4, 26, 14, COL_WALL_HL), FILL(DX + 43, DY + 5, 24, 12, COL_FLOOR);
    FILL(DX + 26, DY + 8, 16, 3, COL_FLOOR_ALT);
    FILL(DX + 6, DY + 6, 5, 6, COL_PLAYER);
    FILL(DX + 54, DY + 8, 5, 5, COL_GOBLIN);
    if ((ms >> 9) & 1) PX(DX + 55, DY + 9, COL_HP_LOW), PX(DX + 57, DY + 9, COL_HP_LOW);
    FILL(DX + 62, DY + 12, 4, 3, (ms >> 8) & 1 ? COL_STAIRS : COL_STAIRS_GLOW);
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    text_shadow(px, w, h, (w - text_w("Masmorra", 4)) / 2, 30, "Masmorra", rgb(COL_PLAYER), 0x10506a, 4);
    char b[48];
    const long best = (long)arcade_best();
    if (best) snprintf(b, sizeof(b), "Melhor: andar %ld", best);
    else snprintf(b, sizeof(b), "Melhor: -");
    centred(px, w, h, 148, b, rgb(COL_KEY), 1);
    snprintf(b, sizeof(b), "Conquistas: %d de %d", ach_count(), ACH_COUNT);
    centred(px, w, h, 162, b, 0xa0a0a0, 1);
    const ui_t u = { px, w, h };
    const char *h1 = "{RED} golpe {YELLOW} magias {BLUE} mochila {S} pausa";
    ui_hints(&u, (w - ui_hints_width(h1)) / 2, 184, h1, 0x9098b0);
    if (s_has_save) {
        snprintf(b, sizeof(b), "{RED} continuar (andar %d)", s_save_floor);
        ui_hints(&u, (w - ui_hints_width(b)) / 2, 204, b, 0xffffff);
        const char *h3 = "{GREEN} novo jogo {BLUE} recordes {YELLOW} sair";
        ui_hints(&u, (w - ui_hints_width(h3)) / 2, 222, h3, 0xffffff);
    } else {
        const char *h2 = "{RED} jogar {BLUE} recordes {YELLOW} sair";
        ui_hints(&u, (w - ui_hints_width(h2)) / 2, 212, h2, 0xffffff);
    }
    if (s_show_records) arcade_records_draw(&u, 0, 0);
}
static void draw_level_clear(uint16_t *px, int w, int h)
{
    lr_clear(&s_lr, COL_BG);
    const int ph = (int)(fh1_millis() / 200 % 3);      // going down: three chevrons lit in turn
    for (int i = 0; i < 3; i++) {
        const uint16_t c = i == ph ? COL_STAIRS : dim(COL_STAIRS);
        const int cy = 90 + i * 6;
        lr_line(&s_lr, CW / 2 - 6, cy, CW / 2, cy + 3, c), lr_line(&s_lr, CW / 2, cy + 3, CW / 2 + 6, cy, c);
    }
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    char b[48];
    snprintf(b, sizeof(b), "Andar %d vencido!", s_floor);
    centred(px, w, h, 56, b, rgb(COL_STAIRS), 2);
    snprintf(b, sizeof(b), "Abates: %d", s_floor_kills);
    centred(px, w, h, 100, b, rgb(COL_HUD_TEXT), 1);
    snprintf(b, sizeof(b), "Nível: %d", s_pl.lvl);
    centred(px, w, h, 116, b, rgb(COL_HUD_TEXT), 1);
    const int nb = biome_for(s_floor + 1);
    if (nb != s_biome) snprintf(b, sizeof(b), "Rumo a %s...", BIOME_NAME[nb]);
    else snprintf(b, sizeof(b), "Descendo ao andar %d...", s_floor + 1);
    centred(px, w, h, 144, b, nb != s_biome ? BIOME_RGB[nb] : 0x909090, 1);
}
static void draw_dialogue(const ui_t *u, uint32_t now)
{
    const int x = 16, y = u->h - 120, bw = u->w - 32, bh = 72;   // above the messages
    ui_box(u, x, y, bw, bh);
    fh1_px_text(u->px, u->w, u->h, x + 12, y + 10, "Tuna:", rgb(COL_PLAYER), 1);
    fh1_px_text(u->px, u->w, u->h, x + 12, y + 28, "Você não parece nada bem,", 0xe0e0e0, 1);
    fh1_px_text(u->px, u->w, u->h, x + 12, y + 42, "vamos ver o que eu tenho.", 0xe0e0e0, 1);
    if ((now >> 8) & 1) ui_hints(u, x + bw - 12 - ui_hints_width("{RED}"), y + bh - 22, "{RED}", 0xffffff);
}
static void draw_panel(const ui_t *u, uint32_t now)
{
    int bw, bh;
    ui_menu_size(&s_menu, &bw, &bh);
    ui_menu_draw(u, &s_menu, (u->w - bw) / 2, (u->h - bh) / 2 + 6, now);
}
static void draw(uint16_t *px, int w, int h, uint32_t now)
{
    const ui_t u = { px, w, h };
    switch (s_state) {
    case ST_TITLE: draw_title(px, w, h); return;
    case ST_LEVEL_CLEAR: draw_level_clear(px, w, h); return;
    case ST_PLAY: draw_scene(px, w, h, false, false); break;
    case ST_TARGET:
        draw_scene(px, w, h, false, true);
        ui_hints(&u, (w - ui_hints_width("{UD}{LR} alvo {RED} lançar {YELLOW} voltar")) / 2, 222,
                 "{UD}{LR} alvo {RED} lançar {YELLOW} voltar", 0xffffff);
        break;
    case ST_BOSS_INTRO: {
        draw_scene(px, w, h, true, false);
        const int bw = 200, bh = 84, x = (w - bw) / 2, y = 74;
        ui_box(&u, x, y, bw, bh);
        centred(px, w, h, y + 14, "Chefe", rgb(COL_BOSS_P3), 3);
        centred(px, w, h, y + 54, boss_name(s_boss.type), rgb(COL_KEY), 2);
        break;
    }
    case ST_BAG:
    case ST_SPELLS:
    case ST_MERCHANT:
        if (s_state == ST_BAG) bag_menu();
        else if (s_state == ST_SPELLS) spell_menu();
        else merchant_menu();
        draw_scene(px, w, h, true, false);
        draw_panel(&u, now);
        break;
    case ST_DIALOGUE:
        draw_scene(px, w, h, true, false);
        draw_dialogue(&u, now);
        break;
    case ST_GAMEOVER: {
        draw_scene(px, w, h, true, false);
        char l0[32], l1[32];
        snprintf(l0, sizeof(l0), "Nível %d", s_pl.lvl);
        snprintf(l1, sizeof(l1), "Abates %d", s_kills);
        const arcade_end_t e = { .title = "Você caiu!", .title_rgb = 0xff5050, .lines = { l0, l1 }, .n = 2, .score = s_floor,
                                 .flags = s_end_flags, .score_label = "Andar" };
        arcade_end_draw(&u, &e, now);
        return;
    }
    }
    draw_messages(px, w, h, s_state == ST_TARGET ? h - 52 : h - 30);   // over the aim's hints
    if (arcade_paused()) arcade_pause_draw(&u, now);
}

// ── Development commands ──

static void place_beside(void)                         // the tile to the right of the player made floor, emptied
{
    const int x = s_pl.x + 1, y = s_pl.y;
    if (!in_map(x, y) || x >= MAP_W - 1) return;
    s_tiles[y][x] = T_FLOOR;
    const int ei = enemy_at(x, y);
    if (ei >= 0) s_en[ei].alive = false;
    if (merchant_at(x, y)) s_merchant = false;
    update_fog(s_pl.x, s_pl.y);
}
static void dev(const char *line)
{
    int n;
    if (sscanf(line, "floor %d", &n) == 1 && n >= 1 && n <= 99) new_game(n);
    else if (sscanf(line, "level %d", &n) == 1 && n >= 1 && n <= 50)
        while (s_pl.lvl < n) gain_xp(s_pl.xp_next - s_pl.xp);
    else if (sscanf(line, "hp %d", &n) == 1) s_pl.hp = n < 1 ? 1 : n > s_pl.max_hp ? s_pl.max_hp : n;
    else if (sscanf(line, "mana %d", &n) == 1) s_pl.mana = n < 0 ? 0 : n > s_pl.max_mana ? s_pl.max_mana : n;
    else if (sscanf(line, "gold %d", &n) == 1) s_pl.gold = n < 0 ? 0 : n;
    else if (!strcmp(line, "god")) s_god = !s_god;
    else if (!strcmp(line, "auto")) s_auto = true;
    else if (!strcmp(line, "merchant")) {
        place_beside();
        s_merchant = true, s_merchant_talked = false, s_merchant_x = s_pl.x + 1, s_merchant_y = s_pl.y;
    } else if (!strcmp(line, "chest")) {
        place_beside();
        s_tiles[s_pl.y][s_pl.x + 1] = T_CHEST;
    } else if (!strcmp(line, "log")) {
        save_t sv;
        const bool saved = read_save(&sv);
        fh1_log("masmorra: state %d floor %d hp %d/%d lvl %d atk %d def %d mana %d gold %d kills %d bag %d boss %d enemies %d "
                "casts %d save %d best %ld ach %d",
                s_state, s_floor, s_pl.hp, s_pl.max_hp, s_pl.lvl, s_pl.atk, s_pl.def, s_pl.mana, s_pl.gold, s_kills, bag_count(),
                s_boss.active ? s_boss.hp : -1, alive_count(), s_casts, saved ? (int)sv.floor : 0, (long)arcade_best(), ach_count());
    } else fh1_log("masmorra: not understood: %s", line);
}

// ── The frame ──

static void lights(void)                               // yellow: a spell can be cast; blue: low life, a potion in the bag
{
    int want = -1;
    if (s_state == ST_PLAY && !arcade_paused())
        want = (s_pl.lvl >= SPELLBOOK_LVL && any_spell_ready() ? FH1_LIGHT_YELLOW : 0) |
               (s_pl.hp * 100 <= s_pl.max_hp * HP_LOW_PCT && bag_first(IT_POTION) >= 0 ? FH1_LIGHT_BLUE : 0);
    if (want == s_lights) return;
    s_lights = want;
    if (want < 0) fh1_lights_auto();
    else fh1_lights_set((uint32_t)want);
}
static int held_dir(uint32_t keys, uint32_t edge)      // the direction held: the one just pressed first
{
    static const int key[4] = { FH1_KEY_UP, FH1_KEY_RIGHT, FH1_KEY_DOWN, FH1_KEY_LEFT };
    for (int d = 0; d < 4; d++)
        if (edge & (1u << key[d])) return d;
    if (s_held_dir >= 0 && keys & (1u << key[s_held_dir])) return s_held_dir;
    for (int d = 0; d < 4; d++)
        if (keys & (1u << key[d])) return d;
    return -1;
}
static uint32_t menu_keys(uint32_t keys, uint32_t edge, uint32_t now)   // pressed keys, up and down repeating when held
{
    const uint32_t ud = 1u << FH1_KEY_UP | 1u << FH1_KEY_DOWN;
    if (edge & ud) s_rep_ms = now;
    else if (keys & ud && now - s_rep_ms >= MENU_REPEAT_MS) {
        s_rep_ms = now;
        return edge | (keys & ud);
    }
    return edge;
}
static void play_step(uint32_t keys, uint32_t edge, float dt, uint32_t now)
{
    s_gms += (uint32_t)(dt * 1000);
    if (edge & (1u << FH1_KEY_START)) {
        arcade_pause_open();
        s_redraw = true;
        return;
    }
    if (edge & (1u << FH1_KEY_BLUE)) {
        open_panel(ST_BAG);
        return;
    }
    if (edge & (1u << FH1_KEY_YELLOW)) {
        if (s_pl.lvl >= SPELLBOOK_LVL) {
            open_panel(ST_SPELLS);
            return;
        }
        message("Magias a partir do nível 2");
        arcade_sound(FH1_SND_ERROR);
    }
    if (s_auto) auto_play(now);
    else {
        const int d = held_dir(keys, edge);
        const uint32_t rep = slowed() ? MOVE_REPEAT_MS * 2 : MOVE_REPEAT_MS;
        if (d < 0) s_held_dir = -1;
        else if (d != s_held_dir || now - s_move_ms >= rep) {
            try_move(d);
            s_held_dir = d, s_move_ms = now;
        }
        if (s_state != ST_PLAY) return;
        if (edge & (1u << FH1_KEY_RED) && !s_died) interact();
    }
    if (s_state != ST_PLAY) return;
    for (s_tick_acc += dt; s_tick_acc >= 1.0f / TICK_HZ && !s_died; s_tick_acc -= 1.0f / TICK_HZ) {
        enemies_tick();
        if (!s_died) boss_tick();
        for (int s = 0; s < SPELL_COUNT; s++)
            if (s_cd[s] > 0) s_cd[s]--;
    }
    for (s_status_acc += dt; s_status_acc >= 1.0f && !s_died; s_status_acc -= 1.0f) status_tick();
    if (!s_died) telegraphs_update();
    if (!s_died) bolts_update();
    effects_update(dt);
    if (s_died) go_game_over();
}
static void panel_keys(uint32_t keys, uint32_t edge, uint32_t now)
{
    const uint32_t press = menu_keys(keys, edge, now);
    if (s_state == ST_BAG) bag_menu();
    else if (s_state == ST_SPELLS) spell_menu();
    else merchant_menu();
    for (int k = 0; k <= FH1_KEY_R1; k++) {
        if (!(press & (1u << k))) continue;
        if (k == FH1_KEY_BLUE) {                       // blue (the bag's key) closes them too
            arcade_sound(FH1_SND_BACK);
            s_state = ST_PLAY;
            return;
        }
        const int sel = s_menu.sel, r = ui_menu_key(&s_menu, k);
        if (r == UI_BACK) {
            s_state = ST_PLAY;
            return;
        }
        if (s_state == ST_BAG) {
            if (r >= 0) use_item(r);
            else if (k == FH1_KEY_RED && s_bag[sel] == IT_NONE) message("Espaço vazio");
            bag_menu();
        } else if (s_state == ST_SPELLS) {
            if (r >= 0) {
                if (r == SP_FIREBOLT || r == SP_TELEPORT) {   // a tile to aim at first
                    s_spell_sel = r, s_target_x = s_pl.x, s_target_y = s_pl.y;
                    s_state = ST_TARGET;
                    return;
                }
                if (cast_at(r, s_pl.x, s_pl.y)) {
                    s_state = ST_PLAY;
                    return;
                }
            } else if (k == FH1_KEY_RED) spell_refused(sel);
            spell_menu();
        } else {
            if (r >= 0) trade(r);
            else if (k == FH1_KEY_RED) trade_refused(sel);
            merchant_menu();
        }
    }
}
static void target_keys(uint32_t keys, uint32_t edge, uint32_t now)
{
    const int d = held_dir(keys, edge);
    if (d < 0) s_held_dir = -1;
    else if (d != s_held_dir || now - s_move_ms >= MENU_REPEAT_MS) {
        const int nx = s_target_x + DIR_DX[d], ny = s_target_y + DIR_DY[d];
        if (in_map(nx, ny) && abs(nx - s_pl.x) <= SPELL_RANGE && abs(ny - s_pl.y) <= SPELL_RANGE) {
            s_target_x = nx, s_target_y = ny;
            beep(NOTE_F4, 25);
        }
        s_held_dir = d, s_move_ms = now;
    }
    if (edge & (1u << FH1_KEY_RED)) {
        if (cast_at(s_spell_sel, s_target_x, s_target_y)) s_state = ST_PLAY;
        else arcade_sound(FH1_SND_ERROR);
    } else if (edge & (1u << FH1_KEY_YELLOW | 1u << FH1_KEY_BLUE)) {
        arcade_sound(FH1_SND_BACK);
        s_state = ST_SPELLS;
        s_menu.sel = s_spell_sel;
    }
}

static int frame(uint16_t *px, int w, int h, uint32_t dt_ms, void *user)
{
    (void)dt_ms, (void)user;
    const uint32_t now = fh1_millis();
    char cmd[48];
    while (fh1_dev_command(cmd, sizeof(cmd))) dev(cmd), s_redraw = true;
    uint32_t keys = 0;
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) keys |= 1u << k;
    const uint32_t edge = keys & ~s_prev_keys;
    s_prev_keys = keys;
    float dt = (now - s_last_ms) / 1000.0f;
    if (dt > DT_CAP) dt = DT_CAP;
    s_last_ms = now;
    const int before = s_state;

    if (arcade_paused()) {
        for (int k = 0; k <= FH1_KEY_R1; k++) {
            if (!(edge & (1u << k))) continue;
            const int r = arcade_pause_key(k);
            if (r == ARCADE_RESTART) record(), clear_save(), new_game(1);   // the run given up: it counts
            else if (r == ARCADE_EXIT) go_title();
        }
        if (edge) s_redraw = true;
    } else switch (s_state) {
    case ST_TITLE:
        if (s_show_records) {
            if (edge) s_show_records = false, arcade_sound(FH1_SND_BACK);
        } else if (edge & (1u << FH1_KEY_RED | 1u << FH1_KEY_START)) {
            arcade_sound(FH1_SND_START);
            if (s_has_save) continue_game();
            else new_game(1);
        } else if (edge & (1u << FH1_KEY_GREEN) && s_has_save) {
            arcade_score(s_save_floor);                // the saved run given up: it counts
            arcade_sound(FH1_SND_START);
            new_game(1);
        } else if (edge & (1u << FH1_KEY_BLUE)) s_show_records = true, arcade_sound(FH1_SND_OPEN);
        else if (edge & (1u << FH1_KEY_YELLOW)) {
            arcade_sound(FH1_SND_EXIT);
            return FH1_FRAME_END;
        }
        if (edge) s_redraw = true;
        break;
    case ST_PLAY: play_step(keys, edge, dt, now); break;
    case ST_BOSS_INTRO:
        if (now - s_state_ms >= BOSS_INTRO_MS) s_state = ST_PLAY;
        break;
    case ST_LEVEL_CLEAR:
        if (now - s_state_ms >= LEVEL_CLEAR_MS) {
            const int was = s_biome;
            s_floor++;
            start_floor();
            if (s_biome != was) message(BIOME_ENTER[s_biome]);
            begin_floor_play();
        }
        break;
    case ST_GAMEOVER:
        s_gms += (uint32_t)(dt * 1000);
        effects_update(dt);
        if (now - s_state_ms > END_GUARD_MS)
            for (int k = 0; k <= FH1_KEY_R1; k++) {
                if (!(edge & (1u << k))) continue;
                const int r = arcade_end_key(k);
                if (r == ARCADE_RESTART) new_game(1);
                else if (r == ARCADE_EXIT) go_title();
            }
        break;
    case ST_BAG:
    case ST_SPELLS:
    case ST_MERCHANT:
        if (s_auto) s_state = ST_PLAY;
        else panel_keys(keys, edge, now);
        if (edge) s_redraw = true;
        break;
    case ST_TARGET:
        target_keys(keys, edge, now);
        break;
    case ST_DIALOGUE:
        if (s_auto) s_state = ST_PLAY;
        else if (edge & (1u << FH1_KEY_RED)) {
            beep(NOTE_F4, 25);
            s_state = ST_MERCHANT;
            s_menu.sel = 0;
        }
        break;
    }
    lights();

    // drawn about 30 times a second (input every frame), or at once when something changed
    const bool still = arcade_paused() || s_show_records || s_state == ST_BAG || s_state == ST_SPELLS || s_state == ST_MERCHANT;
    if (s_redraw || s_state != before || (!still && now - s_last_draw >= 33) || now - s_last_draw >= 250) {
        draw(px, w, h, now);
        s_last_draw = now;
        s_redraw = false;
        return FH1_FRAME_SHOW;
    }
    return FH1_FRAME_SAME;
}

static void closed(void *user)
{
    (void)user;
    tone_free();
    lr_free(&s_lr);
    fh1_lights_auto();
    fh1_app_exit();
}

int app_main(int argc, char *argv[])
{
    (void)argc, (void)argv;
    if (!lr_init(&s_lr, CW, CH)) {
        fh1_ui_message("Masmorra", "Sem memória.");
        return 0;
    }
    arcade_init();
    arcade_kind(ARCADE_POINTS);
    tone_set(TONE_SQUARE, 90);
    srand(fh1_millis());
    player_init();
    go_title();
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) s_prev_keys |= 1u << k;
    s_last_ms = fh1_millis();
    if (!fh1_screen_open(16, frame, closed, NULL)) {
        lr_free(&s_lr);
        fh1_ui_message("Masmorra", "Não foi possível usar a tela.");
    }
    return 0;
}

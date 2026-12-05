// Defesa da Torre: enemies walk the path from their cave to your castle; build towers on the grass beside it, upgrade
// them, sell them, call lightning down, and hold for 45 waves across nine maps (forest, ice, inferno). A port of
// E-OS's Tower Defense (github.com/emir173/esp32-console, MIT: LICENSE-EOS), its maps, rules and numbers as they are,
// drawn on a 160 x 120 canvas shown doubled (engine/lowres.c), its status strip and panels in sharp text.
//
// The D-pad or the stick moves the cursor; red builds on grass (a list of towers) or opens a tower (upgrade, sell);
// yellow calls lightning on every enemy (during a wave); green starts the next wave early (a bonus for the seconds
// left) or, once a wave is all out, calls the next one on top (a rush bonus). Start pauses. Yellow lights while
// lightning is ready, green while a wave can be called. A blow to the castle flashes red and rumbles.
//
// Development commands (fh1dev.py op dev "TEXT"): "level N" (a game from map N, 1-9), "wave N" (a game from wave N's
// map, wave N next), "money N", "hp N" (the castle), "god" (the castle takes no harm, again: harm), "auto" (it builds,
// upgrades, calls waves and lightning by itself), "log" (the counts).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fh1_sdk.h"
#include "arcade.h"
#include "levels.h"
#include "lowres.h"
#include "tone.h"
#include "ui.h"

// ── The canvas: E-OS's 14-row strip is 8 here, the map's 112 rows below it ──
#define CW 160
#define CH 120
#define HUD_H 8
#define TILE 8

// ── E-OS's numbers ──
enum { T_GRASS, T_PATH, T_TOWER, T_BASE, T_SPAWN, T_ROCK };
enum { BIOME_FOREST, BIOME_FROST, BIOME_HELL, BIOME_COUNT };
#define LEVELS_PER_BIOME 3
#define MAX_PATH 90
#define MOVE_REPEAT_MS 140

enum { TW_ARROW, TW_CANNON, TW_FROST, TW_LASER, TW_POISON, TW_COUNT };
#define MAX_TOWERS 16
static const int TOWER_COST[TW_COUNT] = { 15, 40, 25, 60, 35 };
static const int TOWER_RANGE[TW_COUNT] = { 3, 2, 2, 4, 2 };
static const int TOWER_DMG[TW_COUNT] = { 2, 8, 1, 3, 1 };
static const int TOWER_INT_MS[TW_COUNT] = { 250, 900, 500, 160, 800 };
#define TOWER_MAX_LEVEL 3
#define TOWER_MAX_RANGE 5
#define SPLASH_R TILE
#define FROST_SLOW_MS 1500
#define FROST_SLOW_FACTOR 0.5f
#define POISON_DUR_MS 2500
#define POISON_TICK_MS 500
#define POISON_TICK_DMG 1
#define LIGHTNING_COST 40
#define LIGHTNING_DMG_BASE 8
#define LIGHTNING_DMG_PER_WAVE 3
#define LIGHTNING_CD_S 15.0f

enum { EN_RUNNER, EN_SOLDIER, EN_TANK, EN_FLYER, EN_BOSS, EN_ARMORED, EN_HEALER, EN_SWARM, EN_COUNT };
#define MAX_ENEMIES 28
static const int ENEMY_HP[EN_COUNT] = { 6, 14, 35, 10, 60, 20, 22, 3 };
static const float ENEMY_SPEED[EN_COUNT] = { 1.2f, 0.8f, 0.4f, 1.0f, 0.3f, 0.5f, 0.6f, 1.7f };
static const int ENEMY_REWARD[EN_COUNT] = { 4, 7, 14, 6, 40, 12, 15, 2 };
static const int ENEMY_BASE_DMG[EN_COUNT] = { 1, 1, 3, 1, 5, 2, 1, 1 };
static const int ENEMY_ARMOR[EN_COUNT] = { 0, 0, 0, 0, 0, 2, 0, 0 };
#define ENEMY_HP_PER_WAVE 2
#define BOSS_HP_PER_WAVE 7
#define SPEED_SCALE_PER_WAVE 0.02f
#define SPEED_SCALE_MAX 1.6f
#define HEAL_RANGE_TILES 2.5f
#define HEAL_INTERVAL_MS 1200
#define HEAL_AMOUNT 4
static const float BIOME_HP_MULT[BIOME_COUNT] = { 1.0f, 1.5f, 2.0f };
static const float BIOME_SPEED_MULT[BIOME_COUNT] = { 1.0f, 0.95f, 1.2f };
static const float BIOME_FROST_POWER[BIOME_COUNT] = { 1.0f, 0.35f, 1.0f };
static const float BIOME_POISON_POWER[BIOME_COUNT] = { 1.0f, 1.0f, 0.4f };
static const int BIOME_BASE_DMG_ADD[BIOME_COUNT] = { 0, 0, 1 };

#define WAVES_PER_LEVEL 5
#define TOTAL_WAVES (LEVEL_COUNT * WAVES_PER_LEVEL)
#define MAX_WAVE_GROUPS 8
#define WAVE_BASE_COUNT 4
#define SPAWN_GAP_BASE_MS 800
#define SPAWN_GAP_STEP_MS 20
#define SPAWN_GAP_MIN_MS 340
#define SPAWN_GAP_SOLDIER_ADD 200
#define SPAWN_GAP_TANK_ADD 400
#define SPAWN_GAP_FLYER_SUB 150
#define SPAWN_GAP_SWARM_MS 160
#define SPAWN_GAP_BOSS_MS 1200
#define FIRST_WAVE_PREP_S 3.0f
#define WAVE_PREP_S 8.0f
#define EARLY_BONUS_PER_S 5
#define WAVE_BONUS_BASE 4
#define WAVE_BONUS_PER_N 1
#define LEVEL_BONUS 25
#define RUSH_BONUS 20
#define START_MONEY 45
#define START_MONEY_PER_LEVEL 60
#define BASE_HP_MAX 20
#define SELL_REFUND_PCT 60

#define TICK_HZ 60
#define FRAME_SEC (1.0f / TICK_HZ)
#define DT_CAP 0.05f
#define MAX_PARTICLES 30
#define PARTICLE_GRAVITY 35.0f
#define PART_SPEED_MIN 20.0f
#define PART_SPEED_MAX 70.0f
#define PART_LIFE_MIN 0.30f
#define PART_LIFE_MAX 0.55f
#define PART_BIG_LIFE 0.30f
#define MAX_POPUPS 8
#define POPUP_LIFE_S 0.30f
#define POPUP_RISE 20.0f
#define MAX_RAYS 16
#define RAY_LIFE_S 0.05f
#define MAX_SHOTS 12
#define SHOT_DUR_S 0.15f
#define MAX_RINGS 8
#define RING_LIFE_S 0.35f
#define RING_R_BUILD 10
#define RING_R_BOLT 7
#define SHAKE_CANNON 1.0f
#define SHAKE_BASE_HIT 2.5f
#define SHAKE_GAMEOVER 4.0f
#define SHAKE_LIGHTNING 2.0f
#define SHAKE_DECAY 0.85f
#define SHAKE_MIN 0.2f
#define PART_N_HIT 2
#define PART_N_KILL 5
#define PART_N_SPLASH 6
#define PART_N_POISON 3
#define PART_N_BUILD 8
#define PART_N_UPGRADE 8
#define PART_N_BASEHIT 5
#define END_GUARD_MS 600
#define WAVE_CLEAR_MS 2000
#define LEVEL_CLEAR_MS 2500

// E-OS's buzzer notes and lengths
#define NOTE_G3 196
#define NOTE_A3 220
#define NOTE_B3 247
#define NOTE_E4 330
#define NOTE_G4 392
#define NOTE_A4 440
#define NOTE_C5 523
#define NOTE_E5 659
#define NOTE_G5 784

// E-OS's palette (RGB565, as lowres draws)
#define COL_GRASS 0x22A4
#define COL_GRASS_ALT 0x2B05
#define COL_GRASS_DEC 0x19E3
#define COL_GRASS_LT 0x3D06
#define COL_FLOWER 0xCE59
#define COL_PATH 0x8B48
#define COL_PATH_ALT 0x7AC7
#define COL_PATH_EDGE 0x51C4
#define COL_PATH_DOT 0x9BEA
#define COL_ROCK 0x632C
#define COL_ROCK_HL 0x8C71
#define COL_ROCK_SH 0x39E7
#define COL_BASE 0xF800
#define COL_CASTLE 0x8410
#define COL_CASTLE_DK 0x4208
#define COL_CASTLE_LT 0xC618
#define COL_CAVE 0x2945
#define COL_CAVE_IN 0x0841
#define COL_TOWER_ARROW 0x07FF
#define COL_TOWER_CANNON 0xF800
#define COL_TOWER_FROST 0x001F
#define COL_TOWER_LASER 0xFD20
#define COL_TOWER_POISON 0x7FE7
#define COL_TOWER_BASE 0x4A49
#define COL_TOWER_RANGE 0x8410
#define COL_ENEMY_RUNNER 0xFFE0
#define COL_ENEMY_SOLDIER 0x91B9
#define COL_ENEMY_TANK 0x03E0
#define COL_ENEMY_FLYER 0xAEFF
#define COL_ENEMY_BOSS 0xD8A7
#define COL_ENEMY_BOSS_FR 0x5C9F
#define COL_ENEMY_BOSS_HL 0xFB00
#define COL_ENEMY_ARMORED 0x9CD3
#define COL_ENEMY_HEALER 0xFFDF
#define COL_ENEMY_SWARM 0xFB60
#define COL_HUD_BG 0x0000
#define COL_HUD_LINE 0x2104
#define COL_HP_FULL 0x07E0
#define COL_HP_MID 0xFFE0
#define COL_HP_LOW 0xF800
#define COL_MONEY 0xFFE0
#define COL_WAVE 0x07FF
#define COL_CURSOR 0xFFFF
#define COL_CURSOR_BAD 0xF800
#define COL_PANEL_BG 0x1082
#define COL_OUTLINE 0x0000
#define COL_SHADOW 0x18E3
#define COL_BG 0x0000
#define COL_RAY 0xFFFF
#define COL_SHOT_CAN 0xFC00
#define COL_SHOT_FRO 0x867F
#define COL_SLOW_MARK 0x867F
#define COL_LIGHTNING 0xFFE6
#define COL_HUD_TEXT 0xBDF7

// The lands' ground (forest, ice, inferno): towers and the strip keep their colours
static const uint16_t BIO_GRASS[] = { COL_GRASS, 0xBDFF, 0x39C7 }, BIO_GRASS_ALT[] = { COL_GRASS_ALT, 0xAD5F, 0x4208 },
                      BIO_GRASS_DEC[] = { COL_GRASS_DEC, 0x6BBF, 0x6180 }, BIO_GRASS_LT[] = { COL_GRASS_LT, 0xEF7F, 0x630C },
                      BIO_FLOWER[] = { COL_FLOWER, 0xFFFF, 0xFB00 }, BIO_PATH[] = { COL_PATH, 0x9E9F, 0x9A00 },
                      BIO_PATH_ALT[] = { COL_PATH_ALT, 0x8DFF, 0x6000 }, BIO_PATH_EDGE[] = { COL_PATH_EDGE, 0x52BF, 0x4800 },
                      BIO_PATH_DOT[] = { COL_PATH_DOT, 0xFFFF, 0xFD20 }, BIO_ROCK[] = { COL_ROCK, 0x9E7F, 0x2124 },
                      BIO_ROCK_HL[] = { COL_ROCK_HL, 0xF7FF, 0x630C }, BIO_ROCK_SH[] = { COL_ROCK_SH, 0x52BF, 0x1082 };
static const char *const BIOME_NAME[BIOME_COUNT] = { "Floresta", "Gelo", "Inferno" };
static const char *const TOWER_NAME[TW_COUNT] = { "Arqueiro", "Canhão", "Gelo", "Laser", "Veneno" };
static const uint16_t TOWER_COL[TW_COUNT] = { COL_TOWER_ARROW, COL_TOWER_CANNON, COL_TOWER_FROST, COL_TOWER_LASER, COL_TOWER_POISON };
static const uint32_t TOWER_RGB[TW_COUNT] = { 0x40ffff, 0xff6060, 0x7090ff, 0xffa640, 0x80ff40 };   // their names' (lighter)

enum { ST_TITLE, ST_SELECT, ST_PLAY, ST_TOWER_MENU, ST_TOWER_INFO, ST_WAVE_CLEAR, ST_LEVEL_CLEAR, ST_GAMEOVER, ST_VICTORY };

typedef struct { int8_t x, y; } path_tile_t;
typedef struct {
    bool active;
    int type, tx, ty, level, damage, range, interval_ms;
    float cooldown, aim_x, aim_y;
} tower_t;
typedef struct {
    bool alive;
    int type, biome, path_idx, hp, max_hp, reward;
    float x, y, speed;                 // x, y: the tile's top-left, in map pixels
    uint16_t color;
    uint64_t slow_until, poison_until, next_poison, next_heal;
} enemy_t;
typedef struct { int type, count, delay_ms; } wave_group_t;
typedef struct { float x, y, vx, vy, life; uint16_t color; bool active; } particle_t;
typedef struct { float x, y, life; int val; uint16_t color; bool active; } popup_t;
typedef struct { float x0, y0, x1, y1, life; uint16_t color; bool thick, active; } ray_t;
typedef struct { float x0, y0, x1, y1, t; uint16_t color; bool cannon, active; } shot_t;
typedef struct { float x, y, life; int max_r; uint16_t color; bool active; } ring_t;

// The map, its path
static uint8_t s_tiles[MAP_H][MAP_W];
static path_tile_t s_path[MAX_PATH];
static int s_path_len, s_spawn_x, s_spawn_y, s_base_x, s_base_y;
static float s_fly_dist = 1;
// The game
static tower_t s_tw[MAX_TOWERS];
static enemy_t s_en[MAX_ENEMIES];
static wave_group_t s_groups[MAX_WAVE_GROUPS];
static int s_n_groups, s_wave, s_level = 1, s_group_idx, s_spawn_left;
static bool s_wave_running;
static float s_prep_left, s_spawn_timer, s_lightning_cd, s_tick_acc;
static uint64_t s_ticks;
static int s_money, s_base_hp, s_towers_built, s_kills;
static bool s_base_destroyed;
// The effects
static particle_t s_part[MAX_PARTICLES];
static popup_t s_pop[MAX_POPUPS];
static ray_t s_ray[MAX_RAYS];
static shot_t s_shot[MAX_SHOTS];
static ring_t s_ring[MAX_RINGS];
static float s_shake;
static int s_ox, s_oy;                 // the shake's offset of the map this frame
// The screens
static int s_state = ST_TITLE, s_end_flags, s_cur_x = 8, s_cur_y = 8, s_sel_level = 1, s_start_level = 1;
static int s_cleared_wave, s_last_bonus, s_held_dir = -1;
static ui_menu_t s_menu;
static bool s_show_records, s_auto, s_god, s_redraw = true, s_recorded = true, s_from_l1;
static uint32_t s_state_ms, s_last_ms, s_last_draw, s_prev_keys, s_move_ms;
static int s_lights = -1;              // what the game lit (-1: the lights are the buttons')
static lr_t s_lr;

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo); }   // E-OS's random(lo, hi): lo..hi-1
static void beep(int hz, int ms) { tone_play(hz, ms); }
static int biome_of(int level)
{
    const int b = (level - 1) / LEVELS_PER_BIOME;
    return b < 0 ? 0 : b >= BIOME_COUNT ? BIOME_COUNT - 1 : b;
}
static uint64_t game_ms(void) { return s_ticks * 1000 / TICK_HZ; }   // the game's own clock: pauses and panels stop it
static uint16_t dim(uint16_t c) { return (c >> 1) & 0x7BEF; }
static uint16_t lit(uint16_t c)
{
    int r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
    r = r + 8 > 31 ? 31 : r + 8, g = g + 16 > 63 ? 63 : g + 16, b = b + 8 > 31 ? 31 : b + 8;
    return (uint16_t)(r << 11 | g << 5 | b);
}

// ── The map (E-OS's Map.h) ──

static uint8_t tile_at(int x, int y) { return x < 0 || x >= MAP_W || y < 0 || y >= MAP_H ? T_ROCK : s_tiles[y][x]; }
static bool can_build(int x, int y) { return tile_at(x, y) == T_GRASS; }

static void init_map(int level)
{
    const int li = level - 1;
    memcpy(s_tiles, LEVEL_MAPS[li], sizeof(s_tiles));
    s_path_len = 0;
    s_path[s_path_len++] = (path_tile_t){ PATH_WPS[li][0][0], PATH_WPS[li][0][1] };
    for (int w = 1; w < PATH_WP_COUNTS[li]; w++) {     // every tile between the corners, one step each
        int cx = PATH_WPS[li][w - 1][0], cy = PATH_WPS[li][w - 1][1];
        const int tx = PATH_WPS[li][w][0], ty = PATH_WPS[li][w][1];
        const int sx = (tx > cx) - (tx < cx), sy = (ty > cy) - (ty < cy);
        while ((cx != tx || cy != ty) && s_path_len < MAX_PATH) cx += sx, cy += sy, s_path[s_path_len++] = (path_tile_t){ (int8_t)cx, (int8_t)cy };
    }
    s_spawn_x = s_path[0].x, s_spawn_y = s_path[0].y;
    s_base_x = s_path[s_path_len - 1].x, s_base_y = s_path[s_path_len - 1].y;
    const float dx = (float)(s_base_x - s_spawn_x) * TILE, dy = (float)(s_base_y - s_spawn_y) * TILE;
    s_fly_dist = sqrtf(dx * dx + dy * dy);             // flyers go straight for the castle
    if (s_fly_dist < 1) s_fly_dist = 1;
}

// ── The effects (E-OS's Combat.h) ──

static void emit(float x, float y, uint16_t col, int n)
{
    for (int i = 0; i < MAX_PARTICLES && n > 0; i++) {
        particle_t *p = &s_part[i];
        if (p->active) continue;
        const float a = rnd(0, 360) * 3.14159265f / 180, v = PART_SPEED_MIN + rnd(0, (int)(PART_SPEED_MAX - PART_SPEED_MIN));
        *p = (particle_t){ x, y, cosf(a) * v, sinf(a) * v,
                           PART_LIFE_MIN + rnd(0, (int)((PART_LIFE_MAX - PART_LIFE_MIN) * 100)) / 100.0f, col, true };
        n--;
    }
}
static void popup(float x, float y, int val, uint16_t col)
{
    for (int i = 0; i < MAX_POPUPS; i++)
        if (!s_pop[i].active) {
            s_pop[i] = (popup_t){ x, y, POPUP_LIFE_S, val, col, true };
            return;
        }
}
static void ray(float x0, float y0, float x1, float y1, uint16_t col, bool thick)
{
    for (int i = 0; i < MAX_RAYS; i++)
        if (!s_ray[i].active) {
            s_ray[i] = (ray_t){ x0, y0, x1, y1, RAY_LIFE_S, col, thick, true };
            return;
        }
}
static void shot(float x0, float y0, float x1, float y1, uint16_t col, bool cannon)
{
    for (int i = 0; i < MAX_SHOTS; i++)
        if (!s_shot[i].active) {
            s_shot[i] = (shot_t){ x0, y0, x1, y1, 0, col, cannon, true };
            return;
        }
}
static void ring(float x, float y, int r, uint16_t col)
{
    for (int i = 0; i < MAX_RINGS; i++)
        if (!s_ring[i].active) {
            s_ring[i] = (ring_t){ x, y, RING_LIFE_S, r, col, true };
            return;
        }
}
static void shake(float mag) { if (mag > s_shake) s_shake = mag; }

static void effects_update(float dt)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        particle_t *p = &s_part[i];
        if (!p->active) continue;
        p->vy += PARTICLE_GRAVITY * dt, p->x += p->vx * dt, p->y += p->vy * dt;
        if ((p->life -= dt) <= 0) p->active = false;
    }
    for (int i = 0; i < MAX_POPUPS; i++)
        if (s_pop[i].active && (s_pop[i].y -= POPUP_RISE * dt, s_pop[i].life -= dt) <= 0) s_pop[i].active = false;
    for (int i = 0; i < MAX_RAYS; i++)
        if (s_ray[i].active && (s_ray[i].life -= dt) <= 0) s_ray[i].active = false;
    for (int i = 0; i < MAX_RINGS; i++)
        if (s_ring[i].active && (s_ring[i].life -= dt) <= 0) s_ring[i].active = false;
    for (int i = 0; i < MAX_SHOTS; i++) {
        shot_t *s = &s_shot[i];
        if (!s->active || (s->t += dt / SHOT_DUR_S) < 1) continue;
        s->active = false;
        if (s->cannon) emit(s->x1, s->y1, COL_SHOT_CAN, PART_N_SPLASH), ring(s->x1, s->y1, SPLASH_R, COL_SHOT_CAN);
    }
    s_shake = s_shake < SHAKE_MIN ? 0 : s_shake * powf(SHAKE_DECAY, dt * TICK_HZ);   // E-OS: x0.85 a frame at 60
}

static void effects_clear(void)
{
    memset(s_part, 0, sizeof(s_part)), memset(s_pop, 0, sizeof(s_pop)), memset(s_ray, 0, sizeof(s_ray));
    memset(s_shot, 0, sizeof(s_shot)), memset(s_ring, 0, sizeof(s_ring));
    s_shake = 0;
}

// ── Towers (E-OS's Tower.h) ──

static float tower_cx(const tower_t *t) { return t->tx * TILE + TILE / 2.0f; }
static float tower_cy(const tower_t *t) { return t->ty * TILE + TILE / 2.0f; }
static int tower_at(int x, int y)
{
    for (int i = 0; i < MAX_TOWERS; i++)
        if (s_tw[i].active && s_tw[i].tx == x && s_tw[i].ty == y) return i;
    return -1;
}
static int tower_count(void)
{
    int n = 0;
    for (int i = 0; i < MAX_TOWERS; i++) n += s_tw[i].active;
    return n;
}

static bool place_tower(int type, int x, int y)
{
    if (!can_build(x, y) || s_money < TOWER_COST[type]) return false;
    for (int i = 0; i < MAX_TOWERS; i++) {
        tower_t *t = &s_tw[i];
        if (t->active) continue;
        *t = (tower_t){ .active = true, .type = type, .tx = x, .ty = y, .level = 1, .damage = TOWER_DMG[type],
                        .range = TOWER_RANGE[type], .interval_ms = TOWER_INT_MS[type] };
        t->aim_x = tower_cx(t) + TILE, t->aim_y = tower_cy(t);   // facing right at first
        s_money -= TOWER_COST[type];
        s_towers_built++;
        s_tiles[y][x] = T_TOWER;
        return true;
    }
    return false;                                      // all sixteen built
}

static int upgrade_cost(const tower_t *t) { return TOWER_COST[t->type] * t->level; }
static bool upgrade(tower_t *t)                       // damage x1.5 (rounded), range +1 (up to 5)
{
    if (t->level >= TOWER_MAX_LEVEL || s_money < upgrade_cost(t)) return false;
    s_money -= upgrade_cost(t);
    t->level++;
    t->damage = (t->damage * 3 + 1) / 2;
    if (t->range < TOWER_MAX_RANGE) t->range++;
    return true;
}
static int sell_value(const tower_t *t)               // 60% of what it cost, its upgrades included
{
    int total = TOWER_COST[t->type];
    for (int l = 1; l < t->level; l++) total += TOWER_COST[t->type] * l;
    return total * SELL_REFUND_PCT / 100;
}
static void sell(tower_t *t)
{
    s_money += sell_value(t);
    s_tiles[t->ty][t->tx] = T_GRASS;
    t->active = false;
}

// ── Enemies (E-OS's Enemies.h) ──

static float enemy_cx(const enemy_t *e) { return e->x + TILE / 2.0f; }
static float enemy_cy(const enemy_t *e) { return e->y + TILE / 2.0f; }
static int alive_count(void)
{
    int n = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) n += s_en[i].alive;
    return n;
}
static float progress(const enemy_t *e)               // how far along: the towers aim at the furthest
{
    if (e->type == EN_FLYER) {
        const float dx = s_base_x * (float)TILE - e->x, dy = s_base_y * (float)TILE - e->y;
        return s_path_len * (1 - sqrtf(dx * dx + dy * dy) / s_fly_dist);
    }
    if (e->path_idx >= s_path_len - 1) return (float)s_path_len;
    const float d = fabsf(s_path[e->path_idx + 1].x * (float)TILE - e->x) + fabsf(s_path[e->path_idx + 1].y * (float)TILE - e->y);
    return e->path_idx + (1 - d / TILE);
}

static bool spawn_enemy(int type)
{
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &s_en[i];
        if (e->alive) continue;
        const int biome = biome_of(s_level);
        const int base_hp = ENEMY_HP[type] + (s_wave - 1) * (type == EN_BOSS ? BOSS_HP_PER_WAVE : ENEMY_HP_PER_WAVE);
        float scale = 1 + (s_wave - 1) * SPEED_SCALE_PER_WAVE;
        if (scale > SPEED_SCALE_MAX) scale = SPEED_SCALE_MAX;
        *e = (enemy_t){ .alive = true, .type = type, .biome = biome, .x = s_path[0].x * (float)TILE, .y = s_path[0].y * (float)TILE,
                        .max_hp = (int)(base_hp * BIOME_HP_MULT[biome] + 0.5f), .reward = ENEMY_REWARD[type],
                        .speed = ENEMY_SPEED[type] * scale * BIOME_SPEED_MULT[biome] };
        e->hp = e->max_hp;
        e->next_heal = type == EN_HEALER ? game_ms() + HEAL_INTERVAL_MS : 0;
        static const uint16_t col[EN_COUNT] = { COL_ENEMY_RUNNER, COL_ENEMY_SOLDIER, COL_ENEMY_TANK, COL_ENEMY_FLYER, COL_ENEMY_BOSS,
                                                COL_ENEMY_ARMORED, COL_ENEMY_HEALER, COL_ENEMY_SWARM };
        e->color = type == EN_BOSS ? (biome == BIOME_FROST ? COL_ENEMY_BOSS_FR : biome == BIOME_HELL ? COL_ENEMY_BOSS_HL : COL_ENEMY_BOSS) : col[type];
        return true;
    }
    return false;                                      // all 28 out: the queue waits
}

static void damage(enemy_t *e, int dmg, uint16_t col)
{
    dmg -= ENEMY_ARMOR[e->type];                       // armour takes a fixed share of every blow (at least 1 gets through)
    if (dmg < 1) dmg = 1;
    e->hp -= dmg;
    popup(enemy_cx(e), e->y, dmg, col);
    emit(enemy_cx(e), enemy_cy(e), e->color, PART_N_HIT);
    if (e->hp > 0) return;
    e->alive = false;
    s_kills++;
    s_money += e->reward;
    beep(NOTE_A3, 40);
    emit(enemy_cx(e), enemy_cy(e), e->color, PART_N_KILL);
}

static void base_reached(enemy_t *e)
{
    e->alive = false;
    if (!s_god) s_base_hp -= ENEMY_BASE_DMG[e->type] + BIOME_BASE_DMG_ADD[e->biome];
    beep(NOTE_G3, 80);
    shake(SHAKE_BASE_HIT);
    emit(enemy_cx(e), enemy_cy(e), COL_BASE, PART_N_BASEHIT);
    ring(enemy_cx(e), enemy_cy(e), SPLASH_R, COL_BASE);
    fh1_pad_rumble(0, 120, 200, 180);
    fh1_lights_blink(FH1_LIGHT_RED, 2, 80, 60);
    if (s_base_hp <= 0) {
        s_base_hp = 0;
        s_base_destroyed = true;
        shake(SHAKE_GAMEOVER);
    }
}

static void enemies_tick(void)
{
    s_ticks++;
    const uint64_t now = game_ms();
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &s_en[i];
        if (!e->alive) continue;
        if (e->poison_until > now && now >= e->next_poison) {   // poison: a small blow every half second
            e->next_poison = now + POISON_TICK_MS;
            emit(enemy_cx(e), e->y, COL_TOWER_POISON, 1);
            damage(e, POISON_TICK_DMG, COL_TOWER_POISON);
            if (!e->alive) continue;
        }
        if (e->type == EN_HEALER && now >= e->next_heal) {      // the healer mends the living around it
            e->next_heal = now + HEAL_INTERVAL_MS;
            const float r2 = HEAL_RANGE_TILES * TILE * HEAL_RANGE_TILES * TILE;
            for (int j = 0; j < MAX_ENEMIES; j++) {
                enemy_t *o = &s_en[j];
                if (!o->alive || o->hp >= o->max_hp) continue;
                const float dx = enemy_cx(o) - enemy_cx(e), dy = enemy_cy(o) - enemy_cy(e);
                if (dx * dx + dy * dy > r2) continue;
                if ((o->hp += HEAL_AMOUNT) > o->max_hp) o->hp = o->max_hp;
            }
        }
        const float slow = e->slow_until > now ? 1 - (1 - FROST_SLOW_FACTOR) * BIOME_FROST_POWER[e->biome] : 1;
        const float step = e->speed * slow * FRAME_SEC * TILE;   // pixels this tick
        if (e->type == EN_FLYER) {                     // it flies over everything, straight for the castle
            const float dx = s_base_x * (float)TILE - e->x, dy = s_base_y * (float)TILE - e->y, d = sqrtf(dx * dx + dy * dy);
            if (step >= d) {
                base_reached(e);
                if (s_base_hp <= 0) return;
            } else e->x += dx / d * step, e->y += dy / d * step;
            continue;
        }
        if (e->path_idx >= s_path_len - 1) {           // at the castle
            base_reached(e);
            if (s_base_hp <= 0) return;
            continue;
        }
        const float tx = s_path[e->path_idx + 1].x * (float)TILE, ty = s_path[e->path_idx + 1].y * (float)TILE;
        const float dx = tx - e->x, dy = ty - e->y;
        if (step >= fabsf(dx) + fabsf(dy)) e->x = tx, e->y = ty, e->path_idx++;
        else if (fabsf(dx) > fabsf(dy)) e->x += dx > 0 ? step : -step;
        else e->y += dy > 0 ? step : -step;
    }
}

// ── Waves (E-OS's Wave.h) ──

static void add_group(int type, int count, int gap)
{
    if (count > 0 && s_n_groups < MAX_WAVE_GROUPS) s_groups[s_n_groups++] = (wave_group_t){ type, count, gap };
}

static void build_wave(int n)                          // global wave n (1..45): the count by the wave in its map
{
    s_n_groups = 0;
    int gap = SPAWN_GAP_BASE_MS - n * SPAWN_GAP_STEP_MS;
    if (gap < SPAWN_GAP_MIN_MS) gap = SPAWN_GAP_MIN_MS;
    int fgap = gap - SPAWN_GAP_FLYER_SUB;
    if (fgap < SPAWN_GAP_MIN_MS) fgap = SPAWN_GAP_MIN_MS;
    if (n == 1) {                                      // the first: five runners, to learn
        add_group(EN_RUNNER, 5, SPAWN_GAP_BASE_MS);
        return;
    }
    const int level = (n - 1) / WAVES_PER_LEVEL + 1, wil = (n - 1) % WAVES_PER_LEVEL + 1, biome = biome_of(level);
    const int total = WAVE_BASE_COUNT + wil * 2;
    const int soldiers = wil >= 2 ? wil : 0, tanks = wil >= 2 ? (wil - 1) / 2 : 0;
    const int flyers = level >= 2 && wil >= 2 ? 1 + wil / 3 : 0, armored = biome >= 1 ? wil / 2 : 0;
    const int healers = biome >= 1 && wil >= 2 ? (biome == 2 ? 2 : 1) : 0;
    int runners = total - soldiers - tanks - flyers - armored - healers;
    if (runners < 1) runners = 1;
    const int swarms = wil >= 3 ? 5 + biome * 2 : 0, bosses = wil == WAVES_PER_LEVEL ? biome + 1 : 0;
    add_group(EN_RUNNER, runners, gap);                // light and fast first, the heavy and the bosses last
    add_group(EN_SWARM, swarms, SPAWN_GAP_SWARM_MS);
    add_group(EN_SOLDIER, soldiers, gap + SPAWN_GAP_SOLDIER_ADD);
    add_group(EN_FLYER, flyers, fgap);
    add_group(EN_ARMORED, armored, gap + SPAWN_GAP_TANK_ADD);
    add_group(EN_TANK, tanks, gap + SPAWN_GAP_TANK_ADD);
    add_group(EN_HEALER, healers, gap + SPAWN_GAP_SOLDIER_ADD);
    add_group(EN_BOSS, bosses, SPAWN_GAP_BOSS_MS);
}

static void start_wave(void)
{
    s_wave++;
    build_wave(s_wave);
    s_wave_running = true;
    s_prep_left = 0;
    s_group_idx = 0;
    s_spawn_left = s_groups[0].count;
    s_spawn_timer = 0;
    beep(NOTE_G4, 40);
}

static void spawns_tick(void)
{
    if (!s_wave_running || s_group_idx >= s_n_groups || (s_spawn_timer -= FRAME_SEC) > 0) return;
    const wave_group_t *g = &s_groups[s_group_idx];
    if (!spawn_enemy(g->type)) return;                 // no room: it tries again next tick
    s_spawn_timer = g->delay_ms / 1000.0f;
    if (--s_spawn_left <= 0 && ++s_group_idx < s_n_groups) s_spawn_left = s_groups[s_group_idx].count;
}

static bool wave_cleared(void) { return s_wave_running && s_group_idx >= s_n_groups && alive_count() == 0; }
static int wave_bonus(void) { return WAVE_BONUS_BASE + s_wave * WAVE_BONUS_PER_N; }
static bool can_call_next(void)                       // all out, some still alive, not a map's last wave
{
    return s_wave_running && s_group_idx >= s_n_groups && alive_count() > 0 && s_wave < TOTAL_WAVES && s_wave % WAVES_PER_LEVEL;
}

// ── Combat (E-OS's Combat.h) ──

static void lightning(void)                            // every enemy on the map, harder with the wave and the land
{
    beep(NOTE_B3, 100);
    shake(SHAKE_LIGHTNING);
    fh1_lights_blink(FH1_LIGHT_YELLOW, 2, 60, 40);
    const int dmg = (int)((LIGHTNING_DMG_BASE + (s_wave - 1) * LIGHTNING_DMG_PER_WAVE) * BIOME_HP_MULT[biome_of(s_level)] + 0.5f);
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &s_en[i];
        if (!e->alive) continue;
        ray(enemy_cx(e), 0, enemy_cx(e), enemy_cy(e), COL_LIGHTNING, true);
        ring(enemy_cx(e), enemy_cy(e), RING_R_BOLT, COL_LIGHTNING);
        damage(e, dmg, COL_MONEY);
    }
}

static bool in_range(const tower_t *t, const enemy_t *e)
{
    const float dx = enemy_cx(e) - tower_cx(t), dy = enemy_cy(e) - tower_cy(t), r = (float)(t->range * TILE);
    return dx * dx + dy * dy <= r * r;
}

static int find_target(const tower_t *t)              // the furthest along, in range
{
    int best = -1;
    float best_prog = -1;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!s_en[i].alive || !in_range(t, &s_en[i])) continue;
        const float p = progress(&s_en[i]);
        if (p > best_prog) best_prog = p, best = i;
    }
    return best;
}

static int find_cluster(const tower_t *t)             // the cannon's: the biggest crowd, then the furthest
{
    int best = -1, best_n = 0;
    float best_prog = -1;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const enemy_t *e = &s_en[i];
        if (!e->alive || !in_range(t, e)) continue;
        int n = 0;
        for (int j = 0; j < MAX_ENEMIES; j++) {
            const float dx = enemy_cx(&s_en[j]) - enemy_cx(e), dy = enemy_cy(&s_en[j]) - enemy_cy(e);
            n += s_en[j].alive && dx * dx + dy * dy <= SPLASH_R * SPLASH_R;
        }
        const float p = progress(e);
        if (n > best_n || (n == best_n && p > best_prog)) best_n = n, best_prog = p, best = i;
    }
    return best;
}

static void fire(tower_t *t, enemy_t *e)
{
    const float cx = tower_cx(t), cy = tower_cy(t), ex = enemy_cx(e), ey = enemy_cy(e);
    t->aim_x = ex, t->aim_y = ey;
    switch (t->type) {
    case TW_ARROW:                                     // quick, one target: a thin line
        ray(cx, cy, ex, ey, COL_RAY, false);
        beep(NOTE_A4, 20);
        damage(e, t->damage, COL_HUD_TEXT);
        break;
    case TW_CANNON:                                    // a blast a tile round where it lands
        shot(cx, cy, ex, ey, COL_SHOT_CAN, true);
        beep(NOTE_B3, 40);
        shake(SHAKE_CANNON);
        for (int i = 0; i < MAX_ENEMIES; i++) {
            enemy_t *o = &s_en[i];
            const float dx = enemy_cx(o) - ex, dy = enemy_cy(o) - ey;
            if (o->alive && dx * dx + dy * dy <= SPLASH_R * SPLASH_R) damage(o, t->damage, COL_HUD_TEXT);
        }
        break;
    case TW_FROST:                                     // slows, hurts a little
        shot(cx, cy, ex, ey, COL_SHOT_FRO, false);
        beep(NOTE_E4, 20);
        e->slow_until = game_ms() + FROST_SLOW_MS;
        damage(e, t->damage, COL_HUD_TEXT);
        break;
    case TW_LASER:                                     // far and fast: a thick line
        ray(cx, cy, ex, ey, COL_TOWER_LASER, true);
        beep(NOTE_A4, 15);
        damage(e, t->damage, COL_HUD_TEXT);
        break;
    default: {                                         // poison: harm over time (less in the inferno)
        shot(cx, cy, ex, ey, COL_TOWER_POISON, false);
        beep(NOTE_E4, 25);
        const uint64_t now = game_ms();
        if (e->poison_until <= now) e->next_poison = now + POISON_TICK_MS;   // renewing keeps its tick (no endless delay)
        e->poison_until = now + (uint32_t)(POISON_DUR_MS * BIOME_POISON_POWER[e->biome]);
        emit(ex, ey, COL_TOWER_POISON, PART_N_POISON);
        damage(e, t->damage, COL_TOWER_POISON);
        break;
    }
    }
}

static void towers_tick(void)
{
    for (int i = 0; i < MAX_TOWERS; i++) {
        tower_t *t = &s_tw[i];
        if (!t->active) continue;
        if (t->cooldown > 0) {
            t->cooldown -= FRAME_SEC;
            continue;
        }
        const int k = t->type == TW_CANNON ? find_cluster(t) : find_target(t);
        if (k < 0) continue;                           // nothing in range: ready for the first that comes
        fire(t, &s_en[k]);
        t->cooldown = t->interval_ms / 1000.0f;
    }
}

// ── The game's flow (E-OS's towerdefense.ino) ──

static void record(void)                               // once a run: the wave reached, from map 1 only (E-OS's rule)
{
    if (s_recorded) return;
    s_recorded = true;
    s_end_flags = s_from_l1 ? arcade_score(s_wave) : 0;
}

static void start_game(int level)                      // from map level: the waves count on, more money the later
{
    if (level < 1) level = 1;
    if (level > LEVEL_COUNT) level = LEVEL_COUNT;
    init_map(level);
    memset(s_tw, 0, sizeof(s_tw)), memset(s_en, 0, sizeof(s_en));
    effects_clear();
    s_ticks = 0;
    s_level = s_start_level = level;
    s_wave = (level - 1) * WAVES_PER_LEVEL;
    s_wave_running = false;
    s_prep_left = FIRST_WAVE_PREP_S;
    s_money = START_MONEY + (level - 1) * START_MONEY_PER_LEVEL;
    s_base_hp = BASE_HP_MAX;
    s_towers_built = s_kills = 0;
    s_base_destroyed = false;
    s_lightning_cd = s_tick_acc = 0;
    s_from_l1 = level == 1;
    s_recorded = false;
    s_end_flags = 0;
    s_cur_x = s_cur_y = 8;
    s_held_dir = -1;
    s_state = ST_PLAY;
}

static void next_level(void)                           // a new map: towers gone, money and counts kept
{
    s_level++;
    init_map(s_level);
    memset(s_tw, 0, sizeof(s_tw)), memset(s_en, 0, sizeof(s_en));
    effects_clear();
    s_cur_x = s_cur_y = 8;
    s_held_dir = -1;
    s_tick_acc = 0;
    s_prep_left = WAVE_PREP_S;
    s_state = ST_PLAY;
}

static void fanfare(void)
{
    static const tone_note_t notes[] = { { NOTE_C5, 50 }, { NOTE_E5, 50 }, { NOTE_G5, 40 } };
    tone_melody(notes, 3, 60);
}

// The panels: a list of towers on grass, a tower's upgrade and sale.
static char s_notes[8][16], s_title[40];

static void open_build_menu(void)
{
    memset(&s_menu, 0, sizeof(s_menu));
    snprintf(s_title, sizeof(s_title), "Construir  $%d", s_money);
    s_menu.title = s_title;
    for (int i = 0; i < TW_COUNT; i++) {
        snprintf(s_notes[i], sizeof(s_notes[i]), "$%d", TOWER_COST[i]);
        s_menu.items[i] = TOWER_NAME[i], s_menu.notes[i] = s_notes[i], s_menu.colors[i] = TOWER_RGB[i];
        if (s_money < TOWER_COST[i]) s_menu.off |= 1u << i;
    }
    s_menu.items[TW_COUNT] = "Cancelar";
    s_menu.n = TW_COUNT + 1;
    s_state = ST_TOWER_MENU;
}

static void open_tower_info(const tower_t *t)
{
    const int sel = s_state == ST_TOWER_INFO ? s_menu.sel : 0;
    memset(&s_menu, 0, sizeof(s_menu));
    snprintf(s_title, sizeof(s_title), "%s nv %d", TOWER_NAME[t->type], t->level);
    s_menu.title = s_title;
    s_menu.items[0] = "Melhorar", s_menu.items[1] = "Vender", s_menu.items[2] = "Fechar";
    if (t->level >= TOWER_MAX_LEVEL) snprintf(s_notes[0], sizeof(s_notes[0]), "máx"), s_menu.off |= 1;
    else {
        snprintf(s_notes[0], sizeof(s_notes[0]), "$%d", upgrade_cost(t));
        if (s_money < upgrade_cost(t)) s_menu.off |= 1;
    }
    snprintf(s_notes[1], sizeof(s_notes[1]), "+$%d", sell_value(t));
    s_menu.notes[0] = s_notes[0], s_menu.notes[1] = s_notes[1];
    s_menu.n = 3;
    s_menu.sel = sel;
    s_state = ST_TOWER_INFO;
}

static void try_open_panel(void)
{
    if (can_build(s_cur_x, s_cur_y)) arcade_sound(FH1_SND_OPEN), open_build_menu();
    else if (tower_at(s_cur_x, s_cur_y) >= 0) arcade_sound(FH1_SND_OPEN), open_tower_info(&s_tw[tower_at(s_cur_x, s_cur_y)]);
    else arcade_sound(FH1_SND_ERROR);                  // a rock, the path
}

static bool bolt_ready(void) { return s_wave_running && s_lightning_cd <= 0 && s_money >= LIGHTNING_COST; }
static bool green_ready(void) { return (!s_wave_running && s_prep_left > 0) || can_call_next(); }

static void try_lightning(void)
{
    if (bolt_ready() && alive_count() > 0) {
        s_money -= LIGHTNING_COST;
        s_lightning_cd = LIGHTNING_CD_S;
        lightning();
    } else arcade_sound(FH1_SND_ERROR);                // waiting, no money, or nobody there
}

static void try_green(void)
{
    if (!s_wave_running && s_prep_left > 0) {          // early: 5 for each second left
        s_money += (int)(s_prep_left * EARLY_BONUS_PER_S);
        start_wave();
    } else if (can_call_next()) {                      // the next one on top of this one
        s_money += RUSH_BONUS;
        start_wave();
    } else arcade_sound(FH1_SND_ERROR);
}

// The development "auto": the best grass for a tower's range, the strongest it can pay for, upgrades, waves early.
static void auto_play(void)
{
    if (green_ready() && (!s_wave_running || alive_count() < 6)) try_green();
    if (bolt_ready() && alive_count() >= 6) try_lightning();
    const int type = s_money >= TOWER_COST[TW_LASER] ? TW_LASER : s_money >= TOWER_COST[TW_ARROW] ? TW_ARROW : -1;
    if (type >= 0 && tower_count() < MAX_TOWERS) {
        int bx = -1, by = -1, best = 0;
        for (int y = 0; y < MAP_H; y++)
            for (int x = 0; x < MAP_W; x++) {
                if (!can_build(x, y)) continue;
                int n = 0;                             // path tiles in reach
                for (int i = 0; i < s_path_len; i++) {
                    const int dx = s_path[i].x - x, dy = s_path[i].y - y, r = TOWER_RANGE[type];
                    n += dx * dx + dy * dy <= r * r;
                }
                if (n > best) best = n, bx = x, by = y;
            }
        if (bx >= 0 && place_tower(type, bx, by)) beep(NOTE_C5, 30);
    } else if (tower_count() >= MAX_TOWERS)
        for (int i = 0; i < MAX_TOWERS; i++)
            if (s_tw[i].active && upgrade(&s_tw[i])) {
                beep(NOTE_E5, 30);
                break;
            }
}

static void play_step(uint32_t keys, uint32_t edge, float dt, uint32_t now)
{
    // The cursor: at once on a press, then every 140 ms while held (four ways)
    static const int dirs[4] = { FH1_KEY_UP, FH1_KEY_RIGHT, FH1_KEY_DOWN, FH1_KEY_LEFT };
    static const int ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
    int d = -1;
    for (int i = 0; i < 4 && d < 0; i++)
        if (edge & (1u << dirs[i])) d = i;
    for (int i = 0; i < 4 && d < 0; i++)
        if (keys & (1u << dirs[i])) d = i;
    if (d < 0) s_held_dir = -1;
    else if (d != s_held_dir || now - s_move_ms >= MOVE_REPEAT_MS) {
        const int nx = s_cur_x + ddx[d], ny = s_cur_y + ddy[d];
        if (nx >= 0 && nx < MAP_W && ny >= 0 && ny < MAP_H) s_cur_x = nx, s_cur_y = ny;
        s_held_dir = d;
        s_move_ms = now;
    }
    if (edge & (1u << FH1_KEY_RED)) try_open_panel();
    if (s_state != ST_PLAY) return;
    if (!s_wave_running && s_prep_left > 0) {          // before a wave: green starts it now
        s_prep_left -= dt;
        if (edge & (1u << FH1_KEY_GREEN)) try_green();
        else if (s_prep_left <= 0) start_wave();
    } else if (s_wave_running) {
        if (edge & (1u << FH1_KEY_YELLOW)) try_lightning();
        if (edge & (1u << FH1_KEY_GREEN)) try_green();
    }
    if (s_auto) auto_play();
    if (s_lightning_cd > 0) s_lightning_cd -= dt;
    for (s_tick_acc += dt; s_tick_acc >= FRAME_SEC; s_tick_acc -= FRAME_SEC) {   // the game at 60 ticks a second
        spawns_tick();
        enemies_tick();
        if (s_base_destroyed) break;
        towers_tick();
    }
    effects_update(dt);
    if (s_base_destroyed) {
        s_state = ST_GAMEOVER;
        s_state_ms = now;
        s_auto = false;
        record();
        arcade_sound(FH1_SND_LOSE);
        return;
    }
    if (!wave_cleared()) return;
    s_wave_running = false;
    s_state_ms = now;
    if (s_wave >= TOTAL_WAVES) {                       // the last one held: the kingdom is saved
        emit(s_base_x * TILE + TILE / 2, s_base_y * TILE + TILE / 2, COL_MONEY, PART_N_KILL);
        s_state = ST_VICTORY;
        s_auto = false;
        record();
        arcade_sound(FH1_SND_WIN);
        fh1_lights_blink(FH1_LIGHT_RED | FH1_LIGHT_YELLOW | FH1_LIGHT_BLUE | FH1_LIGHT_GREEN, 3, 150, 100);
    } else if (s_wave % WAVES_PER_LEVEL == 0) {        // a map's last wave: the next map
        s_money += s_last_bonus = wave_bonus() + LEVEL_BONUS;
        fanfare();
        fh1_lights_blink(FH1_LIGHT_RED | FH1_LIGHT_YELLOW | FH1_LIGHT_BLUE | FH1_LIGHT_GREEN, 2, 150, 100);
        s_state = ST_LEVEL_CLEAR;
    } else {
        s_cleared_wave = s_wave;
        s_money += s_last_bonus = wave_bonus();
        fanfare();
        fh1_lights_blink(FH1_LIGHT_GREEN, 1, 200, 0);
        s_state = ST_WAVE_CLEAR;
    }
}

// ── Drawing (E-OS's Renderer.h): the map's pixels moved by the shake ──

static int s_biome;
#define MX(x) ((int)(x) + s_ox)
#define MY(y) (HUD_H + (int)(y) + s_oy)

static void fill_ellipse(int cx, int cy, int rx, int ry, uint16_t col)
{
    for (int dy = -ry; dy <= ry; dy++) {
        const int hw = (int)(rx * sqrtf(1 - (float)(dy * dy) / ((ry + 0.5f) * (ry + 0.5f))) + 0.5f);
        lr_hline(&s_lr, cx - hw, cy + dy, hw * 2 + 1, col);
    }
}
static void fill_round(int x, int y, int w, int h, int r, uint16_t col)
{
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (int j = 0; j < h; j++) {
        const int dy = j < r ? r - j : j >= h - r ? j - (h - 1 - r) : 0;
        const int in = dy ? r - (int)sqrtf((float)(r * r - dy * dy) + 0.5f) : 0;
        lr_hline(&s_lr, x + in, y + j, w - 2 * in, col);
    }
}
static void round_rect(int x, int y, int w, int h, int r, uint16_t col)
{
    lr_hline(&s_lr, x + r, y, w - 2 * r, col), lr_hline(&s_lr, x + r, y + h - 1, w - 2 * r, col);
    lr_vline(&s_lr, x, y + r, h - 2 * r, col), lr_vline(&s_lr, x + w - 1, y + r, h - 2 * r, col);
    for (int k = 1; k < r; k++) {                      // the corners, a step each
        lr_pixel(&s_lr, x + k, y + r - k, col), lr_pixel(&s_lr, x + w - 1 - k, y + r - k, col);
        lr_pixel(&s_lr, x + k, y + h - 1 - r + k, col), lr_pixel(&s_lr, x + w - 1 - k, y + h - 1 - r + k, col);
    }
}
#define PX(x, y, c) lr_pixel(&s_lr, x, y, c)
#define FILL(x, y, w, h, c) lr_fill(&s_lr, x, y, w, h, c)

static bool path_like(uint8_t t) { return t == T_PATH || t == T_SPAWN || t == T_BASE; }

static void draw_grass(int sx, int sy, int mx, int my)
{
    const int b = s_biome;
    FILL(sx, sy, TILE, TILE, (mx + my) & 1 ? BIO_GRASS_ALT[b] : BIO_GRASS[b]);
    const int h = (mx * 31 + my * 17) & 31;            // a tile's own sparse tuft, flower or spark (the same every frame)
    if (h == 0) PX(sx + 2, sy + 5, BIO_GRASS_DEC[b]), PX(sx + 3, sy + 4, BIO_GRASS_LT[b]), PX(sx + 4, sy + 5, BIO_GRASS_DEC[b]);
    else if (h == 11) PX(sx + 5, sy + 2, BIO_GRASS_DEC[b]), PX(sx + 5, sy + 3, BIO_GRASS_DEC[b]);
    else if (h == 22) PX(sx + 3, sy + 3, BIO_FLOWER[b]), PX(sx + 3, sy + 4, BIO_GRASS_DEC[b]);
}

static void draw_path(int sx, int sy, int mx, int my)
{
    const int b = s_biome;
    FILL(sx, sy, TILE, TILE, (mx + my) & 1 ? BIO_PATH_ALT[b] : BIO_PATH[b]);
    const uint16_t edge = BIO_PATH_EDGE[b];            // a dark edge where it meets the grass
    if (!path_like(tile_at(mx, my - 1))) lr_hline(&s_lr, sx, sy, TILE, edge);
    if (!path_like(tile_at(mx, my + 1))) lr_hline(&s_lr, sx, sy + TILE - 1, TILE, edge);
    if (!path_like(tile_at(mx - 1, my))) lr_vline(&s_lr, sx, sy, TILE, edge);
    if (!path_like(tile_at(mx + 1, my))) lr_vline(&s_lr, sx + TILE - 1, sy, TILE, edge);
    if (((mx * 13 + my * 7) & 7) == 0) PX(sx + 2 + ((mx * 5 + my) & 3), sy + 2 + ((mx + my * 3) & 3), BIO_PATH_DOT[b]);
}

static void draw_tile(int sx, int sy, int mx, int my, uint8_t t)
{
    switch (t) {
    case T_PATH:
    case T_BASE: draw_path(sx, sy, mx, my); break;
    case T_SPAWN:                                      // the cave's mouth
        draw_path(sx, sy, mx, my);
        FILL(sx, sy, 7, TILE, COL_CAVE), FILL(sx + 1, sy + 2, 5, 6, COL_CAVE_IN);
        lr_hline(&s_lr, sx, sy, 6, COL_ROCK_HL), PX(sx + 6, sy + 1, COL_ROCK_HL);
        break;
    case T_ROCK:
        draw_grass(sx, sy, mx, my);
        fill_ellipse(sx + 4, sy + 6, 4, 1, COL_SHADOW);
        fill_round(sx + 1, sy + 2, 6, 5, 2, BIO_ROCK_SH[s_biome]), fill_round(sx + 1, sy + 2, 5, 4, 2, BIO_ROCK[s_biome]);
        lr_hline(&s_lr, sx + 2, sy + 2, 3, BIO_ROCK_HL[s_biome]), PX(sx + 2, sy + 3, BIO_ROCK_HL[s_biome]);
        break;
    default: draw_grass(sx, sy, mx, my); break;        // grass, and under a tower
    }
}

static void draw_castle(uint32_t now)                  // a stone keep with a flag, over the tile above it
{
    const int bx = MX(s_base_x * TILE), by = MY(s_base_y * TILE);
    FILL(bx, by - 6, TILE, 14, COL_CASTLE);
    lr_vline(&s_lr, bx, by - 6, 14, COL_CASTLE_LT), lr_vline(&s_lr, bx + 7, by - 6, 14, COL_CASTLE_DK);
    FILL(bx, by - 8, 2, 2, COL_CASTLE), FILL(bx + 3, by - 8, 2, 2, COL_CASTLE), FILL(bx + 6, by - 8, 2, 2, COL_CASTLE);
    lr_hline(&s_lr, bx + 1, by - 3, 6, COL_CASTLE_DK), lr_hline(&s_lr, bx + 1, by + 1, 6, COL_CASTLE_DK);
    FILL(bx + 2, by + 3, 3, 5, COL_CAVE_IN), PX(bx + 3, by + 2, COL_CAVE_IN);
    lr_vline(&s_lr, bx + 4, by - 13, 5, COL_CASTLE_LT);
    FILL(bx + 5, by - 13, (now >> 8) & 1 ? 3 : 2, 3, COL_BASE);
}

static void draw_tower(const tower_t *t, uint32_t now)
{
    const int sx = MX(t->tx * TILE), sy = MY(t->ty * TILE);
    const bool flap = (now >> 7) & 1;
    fill_ellipse(sx + 4, sy + 7, 4, 1, COL_SHADOW);    // a stone plinth
    fill_round(sx, sy + 4, 8, 4, 1, COL_OUTLINE);
    FILL(sx + 1, sy + 5, 6, 2, COL_TOWER_BASE);
    lr_hline(&s_lr, sx + 1, sy + 5, 6, COL_CASTLE_LT);
    PX(sx + 2, sy + 6, COL_CASTLE), PX(sx + 5, sy + 6, COL_CASTLE_DK);
    const uint16_t c = TOWER_COL[t->type], dk = dim(c);
    switch (t->type) {
    case TW_ARROW:                                     // a ballista with its bolt
        FILL(sx + 3, sy - 1, 2, 6, COL_OUTLINE), FILL(sx + 3, sy - 1, 2, 5, dk);
        FILL(sx, sy, 8, 3, COL_OUTLINE), lr_hline(&s_lr, sx + 1, sy + 1, 6, c);
        PX(sx + 1, sy, lit(c)), PX(sx + 6, sy, lit(c)), PX(sx + 1, sy + 2, c), PX(sx + 6, sy + 2, c);
        FILL(sx + 3, sy - 3, 2, 2, COL_OUTLINE), lr_vline(&s_lr, sx + 4, sy - 3, 3, COL_RAY), PX(sx + 4, sy - 3, 0xFFFF);
        break;
    case TW_CANNON: {                                  // a dome, its barrel turned to the last target
        const int cx = sx + TILE / 2, cy = sy + 1;
        float dx = t->aim_x - tower_cx(t), dy = t->aim_y - tower_cy(t), len = sqrtf(dx * dx + dy * dy);
        if (len < 1) dx = 1, dy = 0, len = 1;
        const int bx = (int)(cx + dx / len * 5), by = (int)(cy + 0.5f + dy / len * 5);
        lr_line(&s_lr, cx, cy - 1, bx, by - 1, COL_OUTLINE), lr_line(&s_lr, cx, cy + 2, bx, by + 2, COL_OUTLINE);
        lr_line(&s_lr, cx, cy, bx, by, COL_CASTLE_LT), lr_line(&s_lr, cx, cy + 1, bx, by + 1, COL_CASTLE_DK);
        PX(bx, by, COL_SHOT_CAN);
        lr_fill_circle(&s_lr, cx, cy, 4, COL_OUTLINE), lr_fill_circle(&s_lr, cx, cy, 3, dk), lr_fill_circle(&s_lr, cx, cy, 2, c);
        PX(cx - 1, cy - 1, COL_SHOT_CAN);
        break;
    }
    case TW_LASER:                                     // an obelisk with a glowing tip
        fill_round(sx + 1, sy - 3, 6, 8, 2, COL_OUTLINE), fill_round(sx + 2, sy - 2, 4, 6, 1, dk);
        lr_vline(&s_lr, sx + 2, sy - 2, 6, c), FILL(sx + 3, sy - 1, 2, 2, c), PX(sx + 3, sy, COL_RAY);
        FILL(sx + 3, sy - 5, 2, 2, COL_OUTLINE), PX(sx + 4, sy - 4, c), PX(sx + 3, sy - 4, COL_RAY);
        break;
    case TW_POISON:                                    // a cauldron of acid, bubbling
        fill_round(sx, sy, 8, 6, 2, COL_OUTLINE), fill_round(sx + 1, sy + 1, 6, 4, 2, dk);
        lr_hline(&s_lr, sx + 1, sy + 1, 6, c), FILL(sx + 2, sy + 1, 4, 2, c), PX(sx + 3, sy + 1, lit(c));
        PX(sx + 3, sy - 1 - flap, c), PX(sx + 5, sy - 1 - !flap, lit(c));
        break;
    default:                                           // frost: an ice crystal
        lr_fill_tri(&s_lr, sx + 4, sy - 3, sx, sy + 2, sx + 8, sy + 2, COL_OUTLINE);
        lr_fill_tri(&s_lr, sx + 4, sy + 6, sx, sy + 2, sx + 8, sy + 2, COL_OUTLINE);
        lr_fill_tri(&s_lr, sx + 4, sy - 2, sx + 1, sy + 2, sx + 7, sy + 2, c);
        lr_fill_tri(&s_lr, sx + 4, sy + 5, sx + 1, sy + 2, sx + 7, sy + 2, c);
        lr_vline(&s_lr, sx + 4, sy - 1, 5, COL_SHOT_FRO), PX(sx + 3, sy, COL_RAY), PX(sx + 5, sy + 2, dim(c));
        break;
    }
    for (int l = 1; l < t->level; l++) PX(sx + 1 + l * 2, sy + 7, COL_MONEY);   // a gold dot for each level up
}

static void draw_enemy(const enemy_t *e, uint32_t now)
{
    const int sx = MX(e->x), sy = MY(e->y), flap = (now >> 7) & 1;
    const uint16_t col = e->color, dk = dim(col), lt = lit(col), OL = COL_OUTLINE;
    int ox = sx - 1, oy = sy - 2, ow = 10, oh = 9;     // the box the frost ring and the bar go round
    switch (e->type) {
    case EN_RUNNER:                                    // a quick yellow beetle
        fill_ellipse(sx + 4, sy + 7, 4, 1, COL_SHADOW);
        fill_round(sx - 1, sy, 10, 7, 3, OL), fill_round(sx, sy + 1, 8, 5, 2, col);
        lr_hline(&s_lr, sx + 1, sy + 1, 5, lt), lr_vline(&s_lr, sx + 4, sy + 1, 4, dk);
        FILL(sx + 1, sy + 2, 2, 2, 0xFFFF), FILL(sx + 5, sy + 2, 2, 2, 0xFFFF), PX(sx + 2, sy + 3, OL), PX(sx + 6, sy + 3, OL);
        PX(sx + 2, sy - 1, OL), PX(sx + 2 - flap, sy - 2, OL), PX(sx + 5, sy - 1, OL), PX(sx + 5 + flap, sy - 2, OL);
        PX(sx + (flap ? 0 : 2), sy + 6, OL), PX(sx + (flap ? 7 : 5), sy + 6, OL);
        break;
    case EN_TANK:                                      // heavy armour on tracks
        ox = sx - 1, oy = sy - 2, ow = 11, oh = 10;
        fill_ellipse(sx + 4, sy + 7, 5, 2, COL_SHADOW);
        FILL(sx - 1, sy + 4, 11, 3, OL);
        for (int i = -1; i < 10; i++) PX(sx + i, sy + 5, (i + flap) & 1 ? COL_CASTLE : OL);
        fill_round(sx, sy, 8, 5, 2, OL), fill_round(sx + 1, sy + 1, 6, 3, 1, col), lr_hline(&s_lr, sx + 1, sy + 1, 6, lt);
        FILL(sx + 3, sy - 2, 3, 3, OL), FILL(sx + 3, sy - 1, 2, 1, dk), lr_hline(&s_lr, sx + 5, sy - 1, 3, OL);
        PX(sx + 2, sy + 2, COL_HP_LOW), PX(sx + 5, sy + 2, COL_HP_LOW);
        break;
    case EN_FLYER: {                                   // a bat, flapping
        ox = sx - 1, oy = sy - 1, ow = 11, oh = 8;
        fill_ellipse(sx + 4, sy + 7, 3, 1, COL_SHADOW);
        const int wy = sy + 2 - flap;
        if (flap) {
            lr_fill_tri(&s_lr, sx - 1, wy - 1, sx + 3, wy, sx + 3, wy + 3, OL), lr_fill_tri(&s_lr, sx + 9, wy - 1, sx + 5, wy, sx + 5, wy + 3, OL);
            lr_fill_tri(&s_lr, sx, wy, sx + 3, wy + 1, sx + 3, wy + 2, col), lr_fill_tri(&s_lr, sx + 8, wy, sx + 5, wy + 1, sx + 5, wy + 2, col);
        } else {
            lr_fill_tri(&s_lr, sx - 1, wy + 3, sx + 3, wy - 2, sx + 3, wy + 1, OL), lr_fill_tri(&s_lr, sx + 9, wy + 3, sx + 5, wy - 2, sx + 5, wy + 1, OL);
            lr_fill_tri(&s_lr, sx, wy + 2, sx + 3, wy - 1, sx + 3, wy, col), lr_fill_tri(&s_lr, sx + 8, wy + 2, sx + 5, wy - 1, sx + 5, wy, col);
        }
        fill_round(sx + 2, wy - 1, 4, 5, 1, OL), FILL(sx + 3, wy, 2, 3, dk);
        PX(sx + 3, wy, COL_HP_LOW), PX(sx + 4, wy, COL_HP_LOW), PX(sx + 3, wy + 3, OL), PX(sx + 4, wy + 3, OL);
        break;
    }
    case EN_BOSS:                                      // a horned demon with a gold crown (its land's colour)
        ox = sx - 1, oy = sy - 6, ow = 11, oh = 13;
        fill_ellipse(sx + 4, sy + 7, 5, 2, COL_SHADOW);
        fill_round(sx - 1, sy - 1, 10, 8, 3, OL), fill_round(sx, sy, 8, 6, 3, col), lr_hline(&s_lr, sx + 1, sy, 6, lt);
        lr_fill_tri(&s_lr, sx - 1, sy, sx, sy - 4, sx + 2, sy, OL), lr_fill_tri(&s_lr, sx + 8, sy, sx + 7, sy - 4, sx + 5, sy, OL);
        PX(sx, sy - 3, COL_CASTLE_LT), PX(sx + 7, sy - 3, COL_CASTLE_LT);
        FILL(sx + 1, sy - 3, 6, 2, COL_MONEY), PX(sx + 1, sy - 4, COL_MONEY), PX(sx + 4, sy - 5, COL_MONEY), PX(sx + 6, sy - 4, COL_MONEY);
        FILL(sx + 1, sy + 1, 2, 2, COL_RAY), FILL(sx + 5, sy + 1, 2, 2, COL_RAY), PX(sx + 2, sy + 2, COL_HP_LOW), PX(sx + 5, sy + 2, COL_HP_LOW);
        lr_hline(&s_lr, sx + 1, sy + 4, 6, OL), PX(sx + 2, sy + 4, 0xFFFF), PX(sx + 5, sy + 4, 0xFFFF);
        PX(sx + (flap ? 0 : 7), sy + 6, OL);
        break;
    case EN_ARMORED:                                   // plated, a big shield in front
        ox = sx - 1, oy = sy - 2, ow = 10, oh = 10;
        fill_ellipse(sx + 4, sy + 7, 4, 1, COL_SHADOW);
        fill_round(sx + 1, sy, 6, 7, 2, OL), fill_round(sx + 2, sy + 1, 4, 5, 1, col);
        lr_hline(&s_lr, sx + 2, sy + 1, 4, lt), lr_hline(&s_lr, sx + 2, sy + 3, 4, dk);
        fill_round(sx - 1, sy + 1, 3, 6, 1, OL), FILL(sx, sy + 2, 2, 4, COL_CASTLE_LT), lr_vline(&s_lr, sx, sy + 2, 4, lt);
        PX(sx + 1, sy + 3, COL_WAVE), lr_hline(&s_lr, sx + 3, sy + 2, 2, COL_HP_LOW), PX(sx + 3 + !flap, sy + 7, OL);
        break;
    case EN_HEALER: {                                  // a robed healer with a red cross, floating
        ox = sx - 1, oy = sy - 3, ow = 10, oh = 11;
        const int bob = -flap;
        fill_ellipse(sx + 4, sy + 7, 3, 1, COL_SHADOW);
        lr_fill_tri(&s_lr, sx + 4, sy - 2 + bob, sx, sy + 6, sx + 8, sy + 6, OL);
        lr_fill_tri(&s_lr, sx + 4, sy - 1 + bob, sx + 1, sy + 5, sx + 7, sy + 5, col);
        lr_fill_circle(&s_lr, sx + 4, sy - 1 + bob, 2, OL), lr_fill_circle(&s_lr, sx + 4, sy - 1 + bob, 1, col);
        lr_vline(&s_lr, sx + 4, sy + 1, 3, COL_HP_LOW), lr_hline(&s_lr, sx + 3, sy + 2, 3, COL_HP_LOW);
        PX(sx + (flap ? 1 : 6), sy - 2, lit(COL_HP_MID));
        break;
    }
    case EN_SWARM:                                     // a small amber bug, in crowds
        ox = sx + 1, oy = sy + 1, ow = 6, oh = 6;
        fill_ellipse(sx + 4, sy + 6, 2, 1, COL_SHADOW);
        fill_round(sx + 2, sy + 2, 4, 3, 1, OL), FILL(sx + 3, sy + 3, 2, 1, col), PX(sx + 3, sy + 2, lt);
        PX(sx + 2 - flap, sy + 5, OL), PX(sx + 5 + flap, sy + 5, OL), PX(sx + 2, sy + 1, OL), PX(sx + 5, sy + 1, OL);
        break;
    default: {                                         // the soldier: helmet, shield and spear
        ox = sx - 1, oy = sy - 4, ow = 10, oh = 12;
        fill_ellipse(sx + 4, sy + 7, 4, 1, COL_SHADOW);
        fill_round(sx + 1, sy + 2, 6, 5, 2, OL), fill_round(sx + 2, sy + 2, 4, 4, 1, col), lr_hline(&s_lr, sx + 2, sy + 2, 4, lt);
        fill_round(sx + 1, sy - 3, 6, 5, 2, OL), fill_round(sx + 2, sy - 3, 4, 4, 1, COL_CASTLE_LT);
        lr_hline(&s_lr, sx + 2, sy - 1, 4, COL_HUD_BG), lr_vline(&s_lr, sx + 4, sy - 5, 2, COL_HP_LOW);
        FILL(sx - 1, sy + 2, 2, 5, OL), PX(sx, sy + 3, COL_WAVE), PX(sx, sy + 4, 0xFFFF);
        const int spy = sy + flap;
        lr_vline(&s_lr, sx + 7, spy - 4, 9, OL), lr_vline(&s_lr, sx + 6, spy - 4, 8, COL_CASTLE_LT), PX(sx + 6, spy - 5, 0xFFFF);
        PX(sx + 2 + !flap, sy + 7, OL), PX(sx + 5 - !flap, sy + 7, OL);
        break;
    }
    }
    const uint64_t t = game_ms();
    if (e->slow_until > t) round_rect(ox, oy, ow, oh, 3, COL_SLOW_MARK);   // frost: an icy ring round it
    if (e->poison_until > t) PX(sx + (flap ? 2 : 5), oy - 1, COL_TOWER_POISON), PX(sx + (flap ? 3 : 4), oy - 2, lit(COL_TOWER_POISON));
    if (e->hp < e->max_hp) {                           // hurt: a small bar over it
        int w = ow * e->hp / e->max_hp;
        if (w < 1) w = 1;
        lr_hline(&s_lr, ox, oy - 3, ow, OL), lr_hline(&s_lr, ox, oy - 3, w, COL_HP_LOW);
    }
}

static void draw_effects(void)
{
    for (int i = 0; i < MAX_SHOTS; i++) {
        const shot_t *s = &s_shot[i];
        if (!s->active) continue;
        const int x = MX(s->x0 + (s->x1 - s->x0) * s->t), y = MY(s->y0 + (s->y1 - s->y0) * s->t);
        if (s->cannon) lr_fill_circle(&s_lr, x, y, 2, s->color);
        else FILL(x - 1, y - 1, 2, 2, s->color);
    }
    for (int i = 0; i < MAX_RAYS; i++) {
        const ray_t *r = &s_ray[i];
        if (!r->active) continue;
        lr_line(&s_lr, MX(r->x0), MY(r->y0), MX(r->x1), MY(r->y1), r->color);
        if (r->thick) lr_line(&s_lr, MX(r->x0) + 1, MY(r->y0), MX(r->x1) + 1, MY(r->y1), dim(r->color));
    }
    for (int i = 0; i < MAX_RINGS; i++) {
        const ring_t *g = &s_ring[i];
        if (g->active) lr_circle(&s_lr, MX(g->x), MY(g->y), (int)(g->max_r * (1 - g->life / RING_LIFE_S)) + 1, g->color);
    }
    for (int i = 0; i < MAX_PARTICLES; i++) {
        const particle_t *p = &s_part[i];
        if (!p->active) continue;
        if (p->life > PART_BIG_LIFE) FILL(MX(p->x), MY(p->y), 2, 2, p->color);
        else PX(MX(p->x), MY(p->y), p->color);
    }
    for (int i = 0; i < MAX_POPUPS; i++) {             // "-3" rising
        const popup_t *p = &s_pop[i];
        if (!p->active) continue;
        char b[8];
        snprintf(b, sizeof(b), "-%d", p->val);
        lr_text(&s_lr, MX(p->x) - 4, MY(p->y) - 6, b, p->color, 1);
    }
}

static void draw_cursor(uint32_t now)
{
    const int sx = MX(s_cur_x * TILE), sy = MY(s_cur_y * TILE), ti = tower_at(s_cur_x, s_cur_y);
    if (ti >= 0) lr_circle(&s_lr, sx + TILE / 2, sy + TILE / 2, s_tw[ti].range * TILE, COL_TOWER_RANGE);   // its reach
    if ((now >> 7) & 1) return;                        // blinking
    lr_rect(&s_lr, sx, sy, TILE, TILE, can_build(s_cur_x, s_cur_y) || ti >= 0 ? COL_CURSOR : COL_CURSOR_BAD);
}

static int text_w(const char *s, int scale)            // in UTF-8 characters
{
    int n = 0;
    for (; *s; s++)
        if ((*s & 0xC0) != 0x80) n++;
    return n * 8 * scale;
}

// The strip: a heart and the castle's bar, the money, the map and the wave, the lightning (lit when ready).
static void draw_hud_canvas(void)
{
    lr_fill(&s_lr, 0, 0, CW, HUD_H, COL_HUD_BG);
    const int hx = 2, hy = 1;
    FILL(hx + 1, hy, 2, 2, COL_HP_LOW), FILL(hx + 4, hy, 2, 2, COL_HP_LOW), FILL(hx, hy + 1, 7, 2, COL_HP_LOW);
    FILL(hx + 1, hy + 3, 5, 1, COL_HP_LOW), FILL(hx + 2, hy + 4, 3, 1, COL_HP_LOW), PX(hx + 3, hy + 5, COL_HP_LOW);
    lr_rect(&s_lr, 12, 1, 40, 6, COL_HUD_LINE);
    const int pct = s_base_hp * 100 / BASE_HP_MAX, w = 38 * s_base_hp / BASE_HP_MAX;
    if (w > 0) FILL(13, 2, w, 4, pct > 50 ? COL_HP_FULL : pct > 25 ? COL_HP_MID : COL_HP_LOW);
    const uint16_t bc = bolt_ready() ? COL_MONEY : COL_HUD_LINE;
    const int bx = 152, by = 0;
    PX(bx + 1, by, bc), PX(bx, by + 1, bc), PX(bx + 1, by + 1, bc), PX(bx, by + 2, bc), PX(bx - 1, by + 3, bc);
    PX(bx, by + 3, bc), PX(bx + 1, by + 3, bc), PX(bx, by + 4, bc), PX(bx, by + 5, bc), PX(bx, by + 6, bc);
    lr_hline(&s_lr, 0, HUD_H - 1, CW, COL_HUD_LINE);
}

static void draw_hud_text(uint16_t *px, int w, int h)
{
    char m[16], wv[24];
    snprintf(m, sizeof(m), "$%d", s_money);
    const int disp = s_wave_running ? s_wave : s_wave < TOTAL_WAVES ? s_wave + 1 : s_wave;   // before a wave: the next
    snprintf(wv, sizeof(wv), "Fase %d  %d/%d", s_level, disp, TOTAL_WAVES);
    fh1_px_text(px, w, h, 116, 4, m, 0xffff40, 1);
    fh1_px_text(px, w, h, 290 - text_w(wv, 1), 4, wv, 0x40ffff, 1);
}

static void draw_scene(uint16_t *px, int w, int h, uint32_t now, bool cursor)
{
    s_biome = biome_of(s_level);
    if (s_shake >= SHAKE_MIN) {                        // E-OS moved the whole frame; here the map below the strip
        const int m = (int)(s_shake + 1);
        s_ox = rnd(-m, m + 1), s_oy = rnd(-m, m + 1);
    } else s_ox = s_oy = 0;
    lr_clip(&s_lr, 0, HUD_H, CW, CH - HUD_H);
    lr_clear(&s_lr, COL_BG);
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++) draw_tile(MX(x * TILE), MY(y * TILE), x, y, s_tiles[y][x]);
    draw_castle(now);
    for (int i = 0; i < MAX_TOWERS; i++)
        if (s_tw[i].active) draw_tower(&s_tw[i], now);
    for (int pass = 0; pass < 2; pass++)               // those on the ground, then the flyers over them
        for (int i = 0; i < MAX_ENEMIES; i++)
            if (s_en[i].alive && (s_en[i].type == EN_FLYER) == pass) draw_enemy(&s_en[i], now);
    draw_effects();
    if (cursor) draw_cursor(now);
    lr_clip(&s_lr, 0, 0, CW, CH);
    draw_hud_canvas();
    const bool prep = s_state == ST_PLAY && !s_wave_running && s_prep_left > 0;
    if (prep) FILL(0, CH - 10, CW, 10, COL_PANEL_BG);  // the countdown's strip
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    draw_hud_text(px, w, h);
    const ui_t u = { px, w, h };
    if (prep) {
        char b[32];
        snprintf(b, sizeof(b), "Onda %d em %d", s_wave + 1, (int)s_prep_left + 1);
        fh1_px_text(px, w, h, 8, 226, b, 0x40ffff, 1);
        if ((now >> 8) & 1) ui_hints(&u, 312 - ui_hints_width("{GREEN} começar"), 224, "{GREEN} começar", 0xffff40);
    } else if (s_state == ST_PLAY && can_call_next() && (now >> 8) & 1)
        ui_hints(&u, 312 - ui_hints_width("{GREEN} próxima"), 224, "{GREEN} próxima", 0xffff40);
}

static void banner(const ui_t *u, int y, int bh, const char *l0, uint32_t c0, const char *l1, uint32_t c1, const char *l2, uint32_t c2)
{
    const int bw = 260, x = (u->w - bw) / 2;
    ui_box(u, x, y, bw, bh);
    fh1_px_text(u->px, u->w, u->h, x + (bw - text_w(l0, 1)) / 2, y + 12, l0, c0, 1);
    if (l1) fh1_px_text(u->px, u->w, u->h, x + (bw - text_w(l1, 1)) / 2, y + 28, l1, c1, 1);
    if (l2) fh1_px_text(u->px, u->w, u->h, x + (bw - text_w(l2, 1)) / 2, y + 44, l2, c2, 1);
}

static void text_shadow(uint16_t *px, int w, int h, int x, int y, const char *s, uint32_t rgb, uint32_t shadow, int scale)
{
    fh1_px_text(px, w, h, x + scale, y + scale, s, shadow, scale);
    fh1_px_text(px, w, h, x, y, s, rgb, scale);
}

static void draw_title(uint16_t *px, int w, int h)
{
    lr_clear(&s_lr, COL_BG);
    const int DX = 34, DY = 56;                        // E-OS's picture: a path, enemies on it, a tower firing, the castle
    FILL(DX, DY + 6, 92, 8, COL_PATH), lr_hline(&s_lr, DX, DY + 6, 92, COL_PATH_EDGE), lr_hline(&s_lr, DX, DY + 13, 92, COL_PATH_EDGE);
    FILL(DX + 24, DY + 6, 8, 8, COL_PATH_ALT), FILL(DX + 56, DY + 6, 8, 8, COL_PATH_ALT);
    lr_fill_tri(&s_lr, DX + 10, DY + 7, DX + 7, DY + 12, DX + 13, DY + 12, COL_ENEMY_RUNNER);
    FILL(DX + 26, DY + 8, 5, 5, COL_ENEMY_SOLDIER), FILL(DX + 44, DY + 7, 7, 6, COL_ENEMY_TANK);
    lr_hline(&s_lr, DX + 33, DY - 4, 3, COL_ENEMY_FLYER), lr_hline(&s_lr, DX + 38, DY - 4, 3, COL_ENEMY_FLYER);
    FILL(DX + 36, DY - 5, 2, 3, COL_ENEMY_FLYER);
    FILL(DX + 66, DY - 4, 6, 3, COL_CASTLE_DK), FILL(DX + 68, DY - 8, 2, 4, COL_TOWER_ARROW);
    lr_fill_tri(&s_lr, DX + 69, DY - 11, DX + 66, DY - 8, DX + 72, DY - 8, COL_TOWER_ARROW);
    lr_line(&s_lr, DX + 69, DY - 6, DX + 48, DY + 9, COL_RAY);
    FILL(DX + 88, DY + 2, 6, 12, COL_CASTLE), FILL(DX + 89, DY - 1, 1, 3, COL_CASTLE_LT), FILL(DX + 90, DY - 1, 3, 2, COL_BASE);
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    text_shadow(px, w, h, (w - text_w("Defesa", 3)) / 2, 18, "Defesa", 0x40ffff, 0x10506a, 3);
    text_shadow(px, w, h, (w - text_w("da Torre", 3)) / 2, 48, "da Torre", 0x40ffff, 0x10506a, 3);
    char b[40];
    const long best = (long)arcade_best();
    if (best) snprintf(b, sizeof(b), "Melhor: onda %ld de %d", best, TOTAL_WAVES);
    else snprintf(b, sizeof(b), "Melhor: -");
    fh1_px_text(px, w, h, (w - text_w(b, 1)) / 2, 160, b, 0xffdc28, 1);
    const ui_t u = { px, w, h };
    const char *h1 = "{RED} torre {YELLOW} raio {GREEN} onda {S} pausa";
    ui_hints(&u, (w - ui_hints_width(h1)) / 2, 182, h1, 0x9098b0);
    const char *h2 = "{RED} jogar {GREEN} fases {BLUE} recordes {YELLOW} sair";
    ui_hints(&u, (w - ui_hints_width(h2)) / 2, 212, h2, 0xffffff);
    if (s_show_records) arcade_records_draw(&u, 0, 0);
}

static void draw_select(uint16_t *px, int w, int h)   // nine maps in a row, the chosen one drawn small
{
    static const uint16_t land[BIOME_COUNT] = { COL_HP_FULL, COL_ENEMY_FLYER, COL_TOWER_LASER };
    static const uint32_t land_rgb[BIOME_COUNT] = { 0x00ff00, 0xa8dcff, 0xffa640 };
    const int b = biome_of(s_sel_level);
    lr_clear(&s_lr, COL_BG);
    for (int i = 0; i < LEVEL_COUNT; i++) {
        const int bi = biome_of(i + 1), bx = 26 + i * 12 + bi * 2, by = 26;
        if (i == s_sel_level - 1) FILL(bx - 1, by - 1, 11, 11, land[bi]);
        else lr_rect(&s_lr, bx, by, 9, 9, land[bi]);
    }
    const int PS = 3, PVW = MAP_W * PS, PVH = MAP_H * PS, PVX = (CW - PVW) / 2, PVY = 44;
    lr_rect(&s_lr, PVX - 1, PVY - 1, PVW + 2, PVH + 2, COL_HUD_LINE);
    for (int gy = 0; gy < MAP_H; gy++)
        for (int gx = 0; gx < MAP_W; gx++) {
            const uint8_t t = LEVEL_MAPS[s_sel_level - 1][gy][gx];
            FILL(PVX + gx * PS, PVY + gy * PS, PS, PS, t == T_ROCK ? BIO_ROCK[b] : t == T_BASE ? COL_BASE : t == T_SPAWN ? COL_CAVE_IN
                                                     : t == T_PATH ? BIO_PATH[b] : BIO_GRASS[b]);
        }
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    fh1_px_text(px, w, h, (w - text_w("Escolha a fase", 1)) / 2, 10, "Escolha a fase", 0x40ffff, 1);
    char t[48];
    snprintf(t, sizeof(t), "Fase %d: %s", s_sel_level, BIOME_NAME[b]);
    fh1_px_text(px, w, h, (w - text_w(t, 1)) / 2, 34, t, land_rgb[b], 1);
    for (int i = 0; i < LEVEL_COUNT; i++) {
        const int bi = biome_of(i + 1), bx = (26 + i * 12 + bi * 2) * 2;
        const char d[2] = { (char)('1' + i), 0 };
        fh1_px_text(px, w, h, bx + 5, 26 * 2 + 5, d, i == s_sel_level - 1 ? 0x000000 : land_rgb[bi], 1);
    }
    fh1_px_text(px, w, h, (w - text_w(LEVEL_TITLE[s_sel_level - 1], 1)) / 2, (PVY + PVH) * 2 + 10, LEVEL_TITLE[s_sel_level - 1], 0xc0c0c0, 1);
    const ui_t u = { px, w, h };
    const char *hint = "{LR} fase {RED} jogar {YELLOW} voltar";
    ui_hints(&u, (w - ui_hints_width(hint)) / 2, 222, hint, 0xffffff);
}

static void draw_panel(const ui_t *u, uint32_t now)    // the list beside the cursor, on the side away from it
{
    int bw, bh;
    ui_menu_size(&s_menu, &bw, &bh);
    const int x = s_cur_x < MAP_W / 2 ? u->w - bw - 8 : 8, y = 26;
    ui_menu_draw(u, &s_menu, x, y, now);
    const int ti = tower_at(s_cur_x, s_cur_y);
    if (s_state != ST_TOWER_INFO || ti < 0) return;
    char st[40];
    snprintf(st, sizeof(st), "Dano %d  Alcance %d", s_tw[ti].damage, s_tw[ti].range);
    const int sw = text_w(st, 1) + 16;
    ui_box(u, x, y + bh + 4, sw, 20);
    fh1_px_text(u->px, u->w, u->h, x + 8, y + bh + 10, st, 0xc0c0c0, 1);
}

static void draw(uint16_t *px, int w, int h, uint32_t now)
{
    const ui_t u = { px, w, h };
    switch (s_state) {
    case ST_TITLE: draw_title(px, w, h); break;
    case ST_SELECT: draw_select(px, w, h); break;
    case ST_PLAY: draw_scene(px, w, h, now, true); break;
    case ST_TOWER_MENU:
    case ST_TOWER_INFO:
        draw_scene(px, w, h, now, true);
        draw_panel(&u, now);
        break;
    case ST_WAVE_CLEAR: {
        draw_scene(px, w, h, now, false);
        char l0[32], l1[32];
        snprintf(l0, sizeof(l0), "Onda %d vencida!", s_cleared_wave);
        snprintf(l1, sizeof(l1), "Bônus: +$%d", s_last_bonus);
        banner(&u, 88, 48, l0, 0x40ffff, l1, 0xffff40, NULL, 0);
        break;
    }
    case ST_LEVEL_CLEAR: {
        draw_scene(px, w, h, now, false);
        char l0[32], l1[32], l2[40];
        snprintf(l0, sizeof(l0), "Fase %d vencida!", s_level);
        snprintf(l1, sizeof(l1), "Bônus: +$%d", s_last_bonus);
        const int nb = biome_of(s_level + 1);
        if (s_level < LEVEL_COUNT && nb != biome_of(s_level)) snprintf(l2, sizeof(l2), ">> Reino: %s <<", BIOME_NAME[nb]);
        else snprintf(l2, sizeof(l2), "Novo mapa...");
        banner(&u, 80, 64, l0, 0xffff40, l1, 0xc0c0c0, l2, nb != biome_of(s_level) ? 0xff5050 : 0x40ffff);
        break;
    }
    case ST_GAMEOVER:
    case ST_VICTORY: {
        draw_scene(px, w, h, now, false);
        char l0[32], l1[32], l2[32];
        const bool won = s_state == ST_VICTORY;
        if (won) snprintf(l0, sizeof(l0), "Reino salvo!");
        else snprintf(l0, sizeof(l0), "Onda %d de %d", s_wave, TOTAL_WAVES);
        snprintf(l1, sizeof(l1), "Torres: %d", s_towers_built);
        snprintf(l2, sizeof(l2), "Abates: %d", s_kills);
        const arcade_end_t e = { .title = won ? "Vitória!" : "O castelo caiu!", .title_rgb = won ? 0xffdc28 : 0xff5050,
                                 .lines = { l0, l1, l2, s_from_l1 ? NULL : "(recorde: só da fase 1)" }, .n = s_from_l1 ? 3 : 4,
                                 .score = s_wave, .flags = s_end_flags, .score_label = "Onda" };
        arcade_end_draw(&u, &e, now);
        break;
    }
    }
    if (arcade_paused()) arcade_pause_draw(&u, now);
}

// ── Development commands ──

static void dev(const char *line)
{
    int n;
    if (sscanf(line, "level %d", &n) == 1 && n >= 1 && n <= LEVEL_COUNT) start_game(n);
    else if (sscanf(line, "wave %d", &n) == 1 && n >= 1 && n <= TOTAL_WAVES) {
        start_game((n - 1) / WAVES_PER_LEVEL + 1);
        s_wave = n - 1;
    } else if (sscanf(line, "money %d", &n) == 1) s_money = n;
    else if (sscanf(line, "hp %d", &n) == 1) s_base_hp = n;
    else if (!strcmp(line, "god")) s_god = !s_god;
    else if (!strcmp(line, "auto")) s_auto = true;
    else if (!strcmp(line, "log"))
        fh1_log("torre: state %d level %d wave %d running %d money %d hp %d towers %d kills %d enemies %d cursor %d %d best %ld",
                s_state, s_level, s_wave, s_wave_running, s_money, s_base_hp, tower_count(), s_kills, alive_count(), s_cur_x,
                s_cur_y, (long)arcade_best());
    else fh1_log("torre: not understood: %s", line);
}

// ── The frame ──

static void lights(void)                               // yellow: lightning ready; green: a wave can be called
{
    int want = -1;
    if (s_state == ST_PLAY && !arcade_paused())
        want = (bolt_ready() && alive_count() > 0 ? FH1_LIGHT_YELLOW : 0) | (green_ready() ? FH1_LIGHT_GREEN : 0);
    if (want == s_lights) return;
    s_lights = want;
    if (want < 0) fh1_lights_auto();
    else fh1_lights_set((uint32_t)want);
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
            if (r == ARCADE_RESTART) record(), start_game(s_start_level);
            else if (r == ARCADE_EXIT) record(), s_state = ST_TITLE;
        }
        if (edge) s_redraw = true;
    } else switch (s_state) {
    case ST_TITLE:
        if (s_show_records) {
            if (edge) s_show_records = false, arcade_sound(FH1_SND_BACK);
        } else if (edge & (1u << FH1_KEY_RED | 1u << FH1_KEY_START)) arcade_sound(FH1_SND_START), start_game(1);
        else if (edge & (1u << FH1_KEY_GREEN)) arcade_sound(FH1_SND_OPEN), s_state = ST_SELECT;
        else if (edge & (1u << FH1_KEY_BLUE)) s_show_records = true, arcade_sound(FH1_SND_OPEN);
        else if (edge & (1u << FH1_KEY_YELLOW)) {
            arcade_sound(FH1_SND_EXIT);
            return FH1_FRAME_END;
        }
        if (edge) s_redraw = true;
        break;
    case ST_SELECT:
        if (edge & (1u << FH1_KEY_LEFT | 1u << FH1_KEY_RIGHT)) {
            s_sel_level = (s_sel_level - 1 + (edge & (1u << FH1_KEY_RIGHT) ? 1 : LEVEL_COUNT - 1)) % LEVEL_COUNT + 1;
            arcade_sound(FH1_SND_MOVE);
        } else if (edge & (1u << FH1_KEY_RED | 1u << FH1_KEY_START)) arcade_sound(FH1_SND_START), start_game(s_sel_level);
        else if (edge & (1u << FH1_KEY_YELLOW)) arcade_sound(FH1_SND_BACK), s_state = ST_TITLE;
        if (edge) s_redraw = true;
        break;
    case ST_PLAY:
        if (edge & (1u << FH1_KEY_START)) {
            arcade_pause_open();
            s_redraw = true;
            break;
        }
        play_step(keys, edge, dt, now);
        break;
    case ST_TOWER_MENU:                                // the game waits while a list is open
    case ST_TOWER_INFO:
        for (int k = 0; k <= FH1_KEY_R1 && (s_state == ST_TOWER_MENU || s_state == ST_TOWER_INFO); k++) {
            if (!(edge & (1u << k))) continue;
            const int r = ui_menu_key(&s_menu, k);
            const int ti = tower_at(s_cur_x, s_cur_y);
            if (r == UI_BACK) s_state = ST_PLAY;
            else if (s_state == ST_TOWER_MENU && r >= 0) {
                if (r < TW_COUNT && place_tower(r, s_cur_x, s_cur_y)) {
                    beep(NOTE_C5, 30);
                    const int k2 = tower_at(s_cur_x, s_cur_y);
                    emit(tower_cx(&s_tw[k2]), tower_cy(&s_tw[k2]), COL_TOWER_BASE, PART_N_BUILD);
                    ring(tower_cx(&s_tw[k2]), tower_cy(&s_tw[k2]), RING_R_BUILD, COL_TOWER_BASE);
                } else if (r < TW_COUNT) arcade_sound(FH1_SND_ERROR);   // all sixteen built
                s_state = ST_PLAY;
            } else if (s_state == ST_TOWER_INFO && r >= 0 && ti >= 0) {
                tower_t *t = &s_tw[ti];
                if (r == 0 && upgrade(t)) {
                    beep(NOTE_E5, 30);
                    emit(tower_cx(t), tower_cy(t), COL_MONEY, PART_N_UPGRADE);
                    ring(tower_cx(t), tower_cy(t), RING_R_BUILD, COL_MONEY);
                    open_tower_info(t);                // its new numbers
                } else if (r == 1) {
                    emit(tower_cx(t), tower_cy(t), COL_MONEY, PART_N_BUILD);
                    sell(t);
                    beep(NOTE_C5, 30);
                    s_state = ST_PLAY;
                } else if (r == 2) s_state = ST_PLAY;
            }
        }
        if (edge) s_redraw = true;
        break;
    case ST_WAVE_CLEAR:
    case ST_LEVEL_CLEAR:
        effects_update(dt);
        if (now - s_state_ms >= (s_state == ST_WAVE_CLEAR ? WAVE_CLEAR_MS : LEVEL_CLEAR_MS)) {
            if (s_state == ST_LEVEL_CLEAR) next_level();
            else s_prep_left = WAVE_PREP_S, s_state = ST_PLAY;
        }
        break;
    case ST_GAMEOVER:
    case ST_VICTORY:
        effects_update(dt);
        if (now - s_state_ms > END_GUARD_MS)
            for (int k = 0; k <= FH1_KEY_R1; k++) {
                if (!(edge & (1u << k))) continue;
                const int r = arcade_end_key(k);
                if (r == ARCADE_RESTART) start_game(s_start_level);
                else if (r == ARCADE_EXIT) s_state = ST_TITLE;
            }
        break;
    }
    lights();

    // drawn about 30 times a second (input every frame), or at once when something changed
    const bool still = arcade_paused() || s_show_records || s_state == ST_SELECT;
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
    if (s_state != ST_TITLE && s_state != ST_SELECT) record();   // left in the middle of a run: it counts
    tone_free();
    lr_free(&s_lr);
    fh1_lights_auto();
    fh1_app_exit();
}

int app_main(int argc, char *argv[])
{
    (void)argc, (void)argv;
    if (!lr_init(&s_lr, CW, CH)) {
        fh1_ui_message("Defesa da Torre", "Sem memória.");
        return 0;
    }
    arcade_init();
    tone_set(TONE_SQUARE, 90);
    srand(fh1_millis());
    init_map(1);
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) s_prev_keys |= 1u << k;
    s_last_ms = fh1_millis();
    if (!fh1_screen_open(16, frame, closed, NULL)) {
        lr_free(&s_lr);
        fh1_ui_message("Defesa da Torre", "Não foi possível usar a tela.");
    }
    return 0;
}

// Corrida 7: three laps of a ring road against two cars, seen from just behind your own (a Mode 7 floor,
// engine/mode7.c). A port of E-OS's Mode7 Racing (github.com/emir173/esp32-console, MIT: LICENSE-EOS), its track,
// physics, rivals and numbers as they are; drawn at the screen's full resolution (its 160 x 128 doubled), the
// status strip below the road, sharp text.
//
// Red or up: gas; yellow or down: brake; left and right (or the stick, by how far it leans): steer. Start pauses.
// The records are each user's best laps (arcade.c, as times). The button lights are the start lights.
//
// Development commands (fh1dev.py op dev "TEXT"): "auto" (your car drives itself, as the rivals do; "manual" gives it
// back), "lap N" (laps
// done), "at X Y DEG" (your car there, facing DEG), "finish" (the race ends now), "log" (where everyone is).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fh1_sdk.h"
#include "arcade.h"
#include "mode7.h"
#include "tone.h"
#include "ui.h"

#ifdef PC_HOST
#define map_alloc(n) malloc(n)
#define map_release(p) free(p)
#else
#include "esp_heap_caps.h"
#define map_alloc(n) heap_caps_malloc((n), MALLOC_CAP_SPIRAM)
#define map_release(p) heap_caps_free(p)
#endif

#define PI 3.14159265f
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

// ── The screen: the road view above, the status strip below ──
#define VIEW_W 320
#define VIEW_H 204
#define HORIZON 74                     // E-OS's 38 doubled, less a little: its road was 106 rows, ours 204
#define HUD_Y VIEW_H
#define CAR_BASE (VIEW_H - 4)          // the bottom of your car (E-OS: two rows above the road's end)

// ── E-OS's numbers ──
#define MAP_W 200                      // the track, in world units (a cell each)
#define MAP_H 200
#define ROAD_W 11
#define NUM_POSTS 36
#define NUM_CP 8
#define NUM_AI 2
#define TOTAL_LAPS 3
#define ACCEL 16.0f
#define BRAKE_FORCE 32.0f
#define DRAG 4.0f
#define STEER_RATE 1.2f
#define MAX_SPEED 30.0f
#define GRASS_SLOW 12.0f
#define MOTOR_GAS_HZ 205
#define MOTOR_IDLE_HZ 165
#define AI_NORMAL 30.0f
#define AI_FAST 36.0f
#define AI_SLOW 24.0f
#define CAM_H 15.0f                    // E-OS's camera: 15 high, rows at 40 px focus; the width 90 degrees
#define FOCAL_ROWS 40.0f
#define MAX_DEPTH 120.0f

// The map has a margin of grass round E-OS's 200 x 200 (seen past its edge): world (x, y) is cell (x + OFF, y + OFF).
#define MW 256
#define OFF 28

// The palette's colours: grass (checks), road, kerb; road and kerb change with the row (stripes).
enum { C_GRASS_A, C_GRASS_B, C_ROAD, C_EDGE, C_COUNT };
#define COL_SKY_TOP RGB(100, 180, 255)
#define COL_SKY_BOT RGB(60, 130, 220)
#define COL_HILL RGB(70, 95, 130)
#define COL_ROAD_A RGB(90, 90, 100)
#define COL_ROAD_B RGB(80, 80, 90)
#define COL_GRASS_A RGB(40, 160, 50)
#define COL_GRASS_B RGB(35, 140, 42)
#define COL_EDGE_A RGB(255, 60, 60)
#define COL_EDGE_B RGB(255, 255, 255)
#define COL_CAR_BODY RGB(255, 40, 40)
#define COL_TYRE RGB(15, 15, 15)
#define COL_GLASS RGB(30, 30, 40)
#define COL_HUD_BG RGB(20, 20, 30)
#define COL_HUD_LINE RGB(60, 60, 80)
#define DARKEN(c) ((uint16_t)(((c) >> 1) & 0x7BEF))

// E-OS's buzzer notes
#define NOTE_G3 196
#define NOTE_A4 440
#define NOTE_C5 523
#define NOTE_D5 587
#define NOTE_E5 659
#define NOTE_G5 784

typedef struct { float x, y; } vec2;
typedef struct { float x, y, angle, speed; } racer_t;

enum { ST_TITLE, ST_COUNTDOWN, ST_RACING, ST_FINISH };

static uint8_t *s_cells;               // MW x MW
static const uint16_t PAL[C_COUNT] = { COL_GRASS_A, COL_GRASS_B, COL_ROAD_A, COL_EDGE_A };
static vec2 s_posts[NUM_POSTS];
static vec2 s_cp[NUM_CP];
static float s_cp_r;

static const uint16_t AI_COL[NUM_AI] = { RGB(40, 120, 255), RGB(255, 200, 40) };
static racer_t s_player, s_ai[NUM_AI];
static int s_ai_cp[NUM_AI], s_ai_lap[NUM_AI], s_cp_next, s_lap;

static int s_state = ST_TITLE, s_count, s_end_flags, s_finish_pos;
static bool s_show_records, s_auto, s_braking;
static float s_steer, s_travel, s_title_t;
static uint32_t s_race_ms, s_lap_start, s_last_lap, s_race_best, s_state_ms, s_last_ms, s_last_draw, s_prev_keys;
static uint32_t s_motor_ms, s_bump_ms, s_go_ms, s_lights_ms;
static int s_motor_voice = -1;
static bool s_redraw = true;

// ── The track (E-OS's buildTrack, buildCheckpoints, buildPosts) ──

static float wob(float rad) { return 1.0f + 0.15f * sinf(3.0f * rad); }

static vec2 track_point(float rad)
{
    const float w = wob(rad);
    return (vec2){ MAP_W / 2.0f + (MAP_W / 2.0f - 26) * w * cosf(rad), MAP_H / 2.0f + (MAP_H / 2.0f - 26) * w * sinf(rad) };
}

static uint8_t *cell(int x, int y) { return &s_cells[(y + OFF) * MW + x + OFF]; }

static bool on_road(float x, float y)
{
    int mx = (int)x, my = (int)y;
    mx = mx < 0 ? 0 : mx >= MAP_W ? MAP_W - 1 : mx;
    my = my < 0 ? 0 : my >= MAP_H ? MAP_H - 1 : my;
    return *cell(mx, my) >= C_ROAD;
}

static void build_track(void)
{
    memset(s_cells, 0, MW * MW);
    for (int deg = 0; deg < 360; deg++) {
        const vec2 m = track_point(deg * PI / 180.0f);
        for (int dy = -ROAD_W; dy <= ROAD_W; dy++)
            for (int dx = -ROAD_W; dx <= ROAD_W; dx++) {
                const int x = (int)(m.x + dx), y = (int)(m.y + dy);
                if (x >= 0 && x < MAP_W && y >= 0 && y < MAP_H && sqrtf((float)(dx * dx + dy * dy)) <= ROAD_W)
                    *cell(x, y) = C_ROAD;
            }
    }
    // the kerb: road with grass beside it (E-OS found it each pixel; here once)
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++) {
            if (*cell(x, y) < C_ROAD) continue;
            const int x0 = x > 0 ? x - 1 : 0, x1 = x < MAP_W - 1 ? x + 1 : MAP_W - 1;
            const int y0 = y > 0 ? y - 1 : 0, y1 = y < MAP_H - 1 ? y + 1 : MAP_H - 1;
            if (*cell(x0, y) < C_ROAD || *cell(x1, y) < C_ROAD || *cell(x, y0) < C_ROAD || *cell(x, y1) < C_ROAD)
                *cell(x, y) = C_EDGE;
        }
    // the grass: checks of 4, on and past the edge alike
    for (int y = 0; y < MW; y++)
        for (int x = 0; x < MW; x++) {
            uint8_t *c = &s_cells[y * MW + x];
            if (*c < C_ROAD) *c = (((x - OFF + 10000) / 4 + (y - OFF + 10000) / 4) & 1) ? C_GRASS_A : C_GRASS_B;
        }
    for (int i = 0; i < NUM_CP; i++) s_cp[i] = track_point(-PI / 2 + i * 2 * PI / NUM_CP);
    s_cp_r = ROAD_W + 4;
    const float edge = ROAD_W + 3, ra = MAP_W / 2.0f - 26, rb = MAP_H / 2.0f - 26;
    for (int i = 0; i < NUM_POSTS; i++) {
        const float rad = i * 2 * PI / NUM_POSTS, w = wob(rad);
        s_posts[i] = (vec2){ MAP_W / 2.0f + (ra * w + edge) * cosf(rad), MAP_H / 2.0f + (rb * w + edge) * sinf(rad) };
    }
}

// ── The race (E-OS's Race.h) ──

// The checkpoints in turn; true when the start line closed a lap.
static bool advance_cp(const racer_t *r, int *next, int *lap)
{
    const float dx = r->x - s_cp[*next].x, dy = r->y - s_cp[*next].y;
    if (dx * dx + dy * dy >= s_cp_r * s_cp_r) return false;
    const bool lapped = *next == 0;
    *next = (*next + 1) % NUM_CP;
    if (lapped) ++*lap;
    return lapped;
}

static int cp_progress(int next) { return next == 0 ? NUM_CP : next; }

static int race_position(void)
{
    int pos = 1;
    const vec2 cp = s_cp[s_cp_next];
    const float pd = (s_player.x - cp.x) * (s_player.x - cp.x) + (s_player.y - cp.y) * (s_player.y - cp.y);
    for (int i = 0; i < NUM_AI; i++) {
        if (s_ai_lap[i] > s_lap) { pos++; continue; }
        if (s_ai_lap[i] != s_lap) continue;
        const int ap = cp_progress(s_ai_cp[i]), pp = cp_progress(s_cp_next);
        if (ap > pp) { pos++; continue; }
        if (ap == pp) {
            const float ax = s_ai[i].x - cp.x, ay = s_ai[i].y - cp.y;
            if (ax * ax + ay * ay < pd) pos++;
        }
    }
    return pos;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static float wrap_angle(float a)
{
    while (a > PI) a -= 2 * PI;
    while (a < -PI) a += 2 * PI;
    return a;
}

// ── Physics (E-OS's Player.h) ──

static void player_physics(racer_t *p, float dt, bool gas, bool brake, float steer)
{
    steer = clampf(steer, -1, 1);
    p->speed += gas ? ACCEL * dt : -DRAG * dt;
    if (brake) p->speed -= BRAKE_FORCE * dt;
    p->speed = clampf(p->speed, 0, MAX_SPEED);
    p->angle = wrap_angle(p->angle + steer * STEER_RATE * (p->speed / MAX_SPEED + 0.3f) * dt);
    p->x += cosf(p->angle) * p->speed * dt;
    p->y += sinf(p->angle) * p->speed * dt;
    if (!on_road(p->x, p->y)) {
        p->speed -= GRASS_SLOW * dt;
        if (p->speed < 0) p->speed = 0;
    }
    p->x = clampf(p->x, 1, MAP_W - 2);
    p->y = clampf(p->y, 1, MAP_H - 2);
}

// Where to aim: a little ahead on the road's middle line (the rivals', and your car's when it drives itself).
static float aim_angle(const racer_t *r)
{
    const vec2 t = track_point(atan2f(r->y - MAP_H / 2.0f, r->x - MAP_W / 2.0f) + 0.20f);
    return wrap_angle(atan2f(t.y - r->y, t.x - r->x) - r->angle);
}

static void ai_update(racer_t *r, int *next, int *lap, float dt)
{
    advance_cp(r, next, lap);
    r->angle = wrap_angle(r->angle + aim_angle(r) * 3.0f * dt);
    float target = AI_NORMAL;                          // rubber band: faster when far from you, slower when close
    const float d = sqrtf((r->x - s_player.x) * (r->x - s_player.x) + (r->y - s_player.y) * (r->y - s_player.y));
    if (d > 15) target = AI_FAST;
    if (d < 5) target = AI_SLOW;
    r->speed += (target - r->speed) * 2.0f * dt;
    r->x = clampf(r->x + cosf(r->angle) * r->speed * dt, 1, MAP_W - 2);
    r->y = clampf(r->y + sinf(r->angle) * r->speed * dt, 1, MAP_H - 2);
}

// You and a rival too close: both pushed apart, you slowed; true when it happened.
static bool bump(racer_t *p, racer_t *ai)
{
    float dx = p->x - ai->x, dy = p->y - ai->y;
    const float d2 = dx * dx + dy * dy;
    if (d2 >= 16.0f) return false;
    float d = sqrtf(d2);
    if (d < 0.001f) dx = 1, dy = 0, d = 1;
    const float push = 4.0f - d;
    p->x += dx / d * push, p->y += dy / d * push;
    ai->x = clampf(ai->x - dx / d * push * 0.5f, 1, MAP_W - 2);
    ai->y = clampf(ai->y - dy / d * push * 0.5f, 1, MAP_H - 2);
    p->speed *= 0.6f;
    return true;
}

// ── Sound: E-OS's buzzer (a square wave), the motor a hum of short notes; the system's for the menus ──

static void beep(int hz, int ms) { tone_play(hz, ms); }

static void motor_off(void)
{
    if (s_motor_voice >= 0) fh1_sfx_stop(s_motor_voice);
    s_motor_voice = -1;
}

static void motor(bool gas, uint32_t now)
{
    if (s_player.speed <= 1.0f) {
        motor_off();
        return;
    }
    if (now - s_motor_ms < 50) return;
    s_motor_ms = now;
    const int hz = (gas ? MOTOR_GAS_HZ : MOTOR_IDLE_HZ) + (int)(s_player.speed / MAX_SPEED * 3) * 5 + (int)(now / 40 % 3) * 6;
    tone_set(TONE_SQUARE, 45);
    s_motor_voice = tone_play(hz, 60);
    tone_set(TONE_SQUARE, 90);
}

// ── States ──

static void start_race(uint32_t now)
{
    s_player = (racer_t){ s_cp[0].x, s_cp[0].y, 0, 0 };
    s_lap = 0, s_cp_next = 1;
    s_last_lap = s_race_best = 0;
    s_end_flags = 0;
    for (int i = 0; i < NUM_AI; i++) {
        s_ai[i] = (racer_t){ s_player.x - 8.0f * (i + 1), s_player.y + i, 0, 0 };
        s_ai_lap[i] = 0, s_ai_cp[i] = 1;
    }
    s_steer = 0, s_braking = false;
    s_count = 3;
    s_state_ms = now;
    s_state = ST_COUNTDOWN;
    s_go_ms = 0;
    beep(NOTE_A4, 50);
    fh1_lights_set(FH1_LIGHT_RED);
}

static void to_title(void)
{
    motor_off();
    s_state = ST_TITLE;
    s_auto = false;
    fh1_lights_auto();
}

static void finish_race(uint32_t now)
{
    motor_off();
    s_auto = false;
    s_finish_pos = race_position();
    s_state = ST_FINISH;
    s_state_ms = now;
    static const tone_note_t triad[] = { { NOTE_C5, 50 }, { NOTE_E5, 50 }, { NOTE_G5, 40 } };
    tone_melody(triad, 3, 10);
    fh1_lights_auto();
}

// A lap closed: its time, the user's table (each lap is a run: the records are the best laps), the race's best.
static void lap_done(void)
{
    s_last_lap = s_race_ms - s_lap_start;
    s_lap_start = s_race_ms;
    if (!s_race_best || s_last_lap < s_race_best) s_race_best = s_last_lap;
    s_end_flags |= arcade_score((int32_t)s_last_lap);
    beep(NOTE_D5, 40);
}

// ── Drawing ──

static void fill(uint16_t *px, int x0, int y0, int x1, int y1, uint16_t c)   // [x0, x1) x [y0, y1) in the view
{
    if (x0 < 0) x0 = 0;
    if (y0 < HORIZON) y0 = HORIZON;
    if (x1 > VIEW_W) x1 = VIEW_W;
    if (y1 > VIEW_H) y1 = VIEW_H;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) px[y * VIEW_W + x] = c;
}

static m7_cam_t camera(float x, float y, float angle)
{
    return (m7_cam_t){ .x = x + OFF, .y = y + OFF, .angle = angle, .height = CAM_H * FOCAL_ROWS * 2 / (VIEW_W / 2),
                       .focal = VIEW_W / 2, .horizon = HORIZON, .far = MAX_DEPTH, .fog_from = 1e9f, .fog = COL_SKY_BOT };
}

// A row of the road: the stripes go by as you drive (one each 5 units), and far rows are darker (E-OS's).
static void row_colours(uint16_t *pal, int n, int row, float depth, void *user)
{
    (void)row, (void)user;
    const bool stripe = ((int)((depth + s_travel) * 0.2f)) & 1;
    pal[C_ROAD] = stripe ? COL_ROAD_A : COL_ROAD_B;
    pal[C_EDGE] = stripe ? COL_EDGE_A : COL_EDGE_B;
    if (depth > 60.0f)
        for (int i = 0; i < n; i++) pal[i] = DARKEN(pal[i]);
    if (depth > 90.0f)
        for (int i = 0; i < n; i++) pal[i] = DARKEN(pal[i]);
}

// The red and white posts beside the road.
static void draw_posts(uint16_t *px, const m7_cam_t *c)
{
    for (int i = 0; i < NUM_POSTS; i++) {
        float sx, sy, k, depth;
        if (!m7_project(c, VIEW_W, s_posts[i].x + OFF, s_posts[i].y + OFF, 0, &sx, &sy, &k, &depth) || depth < 3) continue;
        if (sx < -8 || sx >= VIEW_W + 8) continue;
        const int base = (int)clampf(sy, HORIZON, VIEW_H - 1);
        const int ph = (int)clampf(k * 0.5f * 7.0f, 4, 64), pw = (int)clampf(k * 0.9f, 2, 8);
        for (int y = base - ph < HORIZON ? HORIZON : base - ph; y <= base; y++)
            fill(px, (int)sx - pw / 2, y, (int)sx - pw / 2 + pw, y + 1, ((y / 6) & 1) ? COL_EDGE_A : COL_EDGE_B);
    }
}

// A rival's car, seen from behind, its size by its distance.
static void draw_ai(uint16_t *px, const m7_cam_t *c, const racer_t *ai, uint16_t col)
{
    float fx, fy, k, depth;
    if (!m7_project(c, VIEW_W, ai->x + OFF, ai->y + OFF, 0, &fx, &fy, &k, &depth) || depth < 5) return;
    const float kx = k, ky = k * 0.5f;                 // E-OS's widths by 80/tz, heights by 40/tz (doubled)
    const int sx = (int)fx, sy = (int)clampf(fy, HORIZON + 10, VIEW_H - 1);
    const int cw = (int)clampf(kx * 5.0f, 6, 36), ch = (int)clampf(ky * 3.0f, 4, 16);
    const int tw = (int)clampf(kx * 1.3f, 2, 8), cab_w = (int)clampf(kx * 2.8f, 4, 20);
    fill(px, sx - cw / 2, sy - ch, sx - cw / 2 + tw, sy + 1, COL_TYRE);
    fill(px, sx - cw / 2 + tw, sy - ch, sx + cw / 2 - tw + 1, sy + 1, col);
    fill(px, sx + cw / 2 - tw + 1, sy - ch, sx + cw / 2 + 1, sy + 1, COL_TYRE);
    const int cab_h = (int)clampf(ky * 2.5f, 2, 10), cab_top = sy - ch - cab_h;
    fill(px, sx - cab_w / 2, cab_top, sx + cab_w / 2 + 1, cab_top + 2, col);
    fill(px, sx - cab_w / 2, cab_top + 2, sx + cab_w / 2 + 1, sy - ch, COL_GLASS);
    const int sp = cab_top - (int)clampf(ky * 1.5f, 2, 12);    // the spoiler, on two legs
    fill(px, sx - cw / 2, sp, sx + cw / 2 + 1, sp + 2, DARKEN(col));
    fill(px, sx - cab_w / 2, sp + 2, sx - cab_w / 2 + 2, cab_top, RGB(100, 100, 100));
    fill(px, sx + cab_w / 2 - 1, sp + 2, sx + cab_w / 2 + 1, cab_top, RGB(100, 100, 100));
}

// Your car: E-OS's, its pixels doubled; it leans with the steering, its lights brighten when you brake.
static void pbox(uint16_t *px, int cx, int dx0, int dy0, int dx1, int dy1, uint16_t c)
{
    fill(px, cx + dx0 * 2, CAR_BASE + dy0 * 2, cx + dx1 * 2 + 2, CAR_BASE + dy1 * 2 + 2, c);
}

static void draw_player(uint16_t *px, float steer, bool braking)
{
    const int cx = VIEW_W / 2 + (int)(steer * 24.0f);
    pbox(px, cx, -12, -6, -7, -1, COL_TYRE);
    pbox(px, cx, 7, -6, 12, -1, COL_TYRE);
    pbox(px, cx, -8, -5, 8, -1, COL_CAR_BODY);
    const uint16_t tail = braking ? RGB(255, 50, 50) : RGB(100, 0, 0);
    pbox(px, cx, -7, -4, -4, -4, tail);
    pbox(px, cx, 4, -4, 7, -4, tail);
    pbox(px, cx, -5, -10, 5, -8, COL_GLASS);
    pbox(px, cx, -5, -7, 5, -6, COL_CAR_BODY);
    pbox(px, cx, -10, -11, 10, -11, RGB(220, 220, 220));
    pbox(px, cx, -6, -10, -6, -10, RGB(100, 100, 100));
    pbox(px, cx, 6, -10, 6, -10, RGB(100, 100, 100));
}

static int text_w(const char *s, int scale)            // in UTF-8 characters
{
    int n = 0;
    for (; *s; s++)
        if ((*s & 0xC0) != 0x80) n++;
    return n * 8 * scale;
}

static void text(uint16_t *px, int w, int h, int x, int y, const char *s, uint32_t rgb, int scale)
{
    fh1_px_text(px, w, h, x, y, s, rgb, scale);
}

static void text_shadow(uint16_t *px, int w, int h, int x, int y, const char *s, uint32_t rgb, int scale)
{
    fh1_px_text(px, w, h, x + scale, y + scale, s, 0x000000, scale);
    fh1_px_text(px, w, h, x, y, s, rgb, scale);
}

// The road view from (x, y) facing angle: sky and hills, the floor, the posts; the cars when racing.
static void draw_world(uint16_t *px, int w, int h, float x, float y, float angle, bool cars)
{
    const m7_cam_t c = camera(x, y, angle);
    const m7_map_t m = { .cells = s_cells, .w = MW, .h = MW, .cell = 1, .wrap = false, .outside = C_GRASS_A,
                         .palette = PAL, .colours = C_COUNT };
    m7_sky(px, w, h, 0, 0, VIEW_W, &c, COL_SKY_TOP, RGB(60, 130, 255), COL_HILL, 26);
    m7_floor(px, w, h, 0, 0, VIEW_W, VIEW_H, &c, &m, row_colours, NULL);
    draw_posts(px, &c);
    if (!cars) return;
    int order[NUM_AI];                                  // the far one first
    float d[NUM_AI];
    for (int i = 0; i < NUM_AI; i++) {
        order[i] = i;
        d[i] = (s_ai[i].x - x) * (s_ai[i].x - x) + (s_ai[i].y - y) * (s_ai[i].y - y);
    }
    if (NUM_AI == 2 && d[1] > d[0]) order[0] = 1, order[1] = 0;
    for (int i = 0; i < NUM_AI; i++) draw_ai(px, &c, &s_ai[order[i]], AI_COL[order[i]]);
    draw_player(px, s_steer, s_braking);
}

static void time_text(char *b, int n, uint32_t ms)
{
    arcade_format((int32_t)ms, b, n);
}

// The strip below the road: speed (and its bar), lap and place, the last lap and your best.
static void draw_hud(uint16_t *px, int w, int h)
{
    for (int y = HUD_Y; y < h; y++)
        for (int x = 0; x < w; x++) px[y * w + x] = y == HUD_Y ? COL_HUD_LINE : COL_HUD_BG;
    char b[40];
    const int pct = (int)clampf(s_player.speed / MAX_SPEED * 100, 0, 100);
    snprintf(b, sizeof(b), "%d%%", pct);
    text(px, w, h, 8 + (70 - text_w(b, 1)) / 2, HUD_Y + 7, b, 0x50ff50, 1);
    const int bar = pct * 70 / 100;
    for (int y = HUD_Y + 21; y < HUD_Y + 27; y++)
        for (int x = 0; x < 70; x++) px[y * w + 8 + x] = x < bar ? RGB(80, 255, 80) : RGB(30, 50, 30);
    const int shown = s_lap + 1 < TOTAL_LAPS ? s_lap + 1 : TOTAL_LAPS;
    snprintf(b, sizeof(b), "Volta %d/%d", shown, TOTAL_LAPS);
    text(px, w, h, 96, HUD_Y + 7, b, 0xffdc50, 1);
    const int pos = race_position();
    snprintf(b, sizeof(b), "Posição %d/%d", pos, NUM_AI + 1);
    text(px, w, h, 96, HUD_Y + 20, b, pos == 1 ? 0xffdc00 : 0xc8c8c8, 1);
    char t[24];
    time_text(t, sizeof(t), s_last_lap);
    snprintf(b, sizeof(b), "Última %s", s_last_lap ? t : "-:--.--");
    text(px, w, h, w - 8 - text_w(b, 1), HUD_Y + 7, b, 0xb4b4b4, 1);
    const int32_t best = arcade_best();
    time_text(t, sizeof(t), (uint32_t)best);
    snprintf(b, sizeof(b), "Melhor %s", best ? t : "-:--.--");
    text(px, w, h, w - 8 - text_w(b, 1), HUD_Y + 20, b, 0xff64ff, 1);
}

static void draw_title(uint16_t *px, int w, int h, uint32_t now)
{
    // the track goes by behind the title: a camera along its middle line
    const vec2 p = track_point(s_title_t), q = track_point(s_title_t + 0.01f);
    draw_world(px, w, h, p.x, p.y, atan2f(q.y - p.y, q.x - p.x), false);
    for (int y = HUD_Y; y < h; y++)
        for (int x = 0; x < w; x++) px[y * w + x] = y == HUD_Y ? COL_HUD_LINE : COL_HUD_BG;
    text_shadow(px, w, h, (w - text_w("CORRIDA 7", 4)) / 2, 22, "CORRIDA 7", 0xffc800, 4);
    char b[48], t[24];
    const int32_t best = arcade_best();
    time_text(t, sizeof(t), (uint32_t)best);
    snprintf(b, sizeof(b), "Melhor volta: %s", best ? t : "-:--.--");
    text_shadow(px, w, h, (w - text_w(b, 1)) / 2, 66, b, 0xffff00, 1);
    const ui_t u = { px, w, h };
    const char *hints = "{RED} correr {BLUE} recordes {YELLOW} sair";
    ui_hints(&u, (w - ui_hints_width(hints)) / 2, HUD_Y + 12, hints, 0xffffff);
    (void)now;
    if (s_show_records) arcade_records_draw(&u, 0, 0);
}

static void draw(uint16_t *px, int w, int h, uint32_t now)
{
    const ui_t u = { px, w, h };
    if (s_state == ST_TITLE) draw_title(px, w, h, now);
    else {
        draw_world(px, w, h, s_player.x, s_player.y, s_player.angle, true);
        draw_hud(px, w, h);
    }
    if (s_state == ST_COUNTDOWN || (s_go_ms && now - s_go_ms < 600 && s_state == ST_RACING)) {
        char b[8];
        if (s_state == ST_COUNTDOWN) snprintf(b, sizeof(b), "%d", s_count);
        else snprintf(b, sizeof(b), "JÁ!");
        const uint32_t col = s_state != ST_COUNTDOWN ? 0x50ff50 : s_count == 1 ? 0xff3030 : 0xffff00;
        text_shadow(px, w, h, (w - text_w(b, 5)) / 2, 70, b, col, 5);
    }
    if (s_state == ST_FINISH) {
        static const char *const place[] = { "1º", "2º", "3º" };
        char l0[40], l1[40], t[24];
        snprintf(l0, sizeof(l0), "Chegou em %s de %d", place[s_finish_pos - 1], NUM_AI + 1);
        time_text(t, sizeof(t), s_race_ms);
        snprintf(l1, sizeof(l1), "Tempo total: %s", t);
        const arcade_end_t e = { .title = s_finish_pos == 1 ? "Vitória!" : "Chegada", .title_rgb = s_finish_pos == 1 ? 0xffd23f : 0xff5050,
                                 .lines = { l0, l1 }, .n = 2, .score = (int32_t)s_race_best, .flags = s_end_flags,
                                 .score_label = "Melhor volta" };
        arcade_end_draw(&u, &e, now);
    }
    if (arcade_paused()) arcade_pause_draw(&u, now);
}

// ── Development commands ──

static void dev(const char *line, uint32_t now)
{
    int n;
    float x, y, a;
    if (!strcmp(line, "auto")) s_auto = true;
    else if (!strcmp(line, "manual")) s_auto = false;
    else if (sscanf(line, "lap %d", &n) == 1) s_lap = n;
    else if (sscanf(line, "at %f %f %f", &x, &y, &a) == 3) s_player.x = x, s_player.y = y, s_player.angle = a * PI / 180;
    else if (!strcmp(line, "finish") && s_state == ST_RACING) finish_race(now);
    else if (!strcmp(line, "log")) {
        int32_t r[ARCADE_RECORDS];
        const int nr = arcade_records(r);
        char rec[ARCADE_RECORDS * 12] = "";
        for (int i = 0; i < nr; i++) snprintf(rec + strlen(rec), sizeof(rec) - strlen(rec), " %ld", (long)r[i]);
        fh1_log("corrida7: state %d lap %d cp %d pos %d speed %d at %d %d race %lu last %lu best %lu records%s",
                s_state, s_lap, s_cp_next, race_position(), (int)s_player.speed, (int)s_player.x, (int)s_player.y,
                (unsigned long)s_race_ms, (unsigned long)s_last_lap, (unsigned long)s_race_best, rec);
        for (int i = 0; i < NUM_AI; i++)
            fh1_log("corrida7: rival %d lap %d cp %d at %d %d", i, s_ai_lap[i], s_ai_cp[i], (int)s_ai[i].x, (int)s_ai[i].y);
    } else fh1_log("corrida7: not understood: %s", line);
}

// ── The frame ──

static void race_step(uint32_t keys, float dt, uint32_t ms, uint32_t now)
{
    bool gas = keys & (1u << FH1_KEY_RED | 1u << FH1_KEY_UP);
    bool brake = keys & (1u << FH1_KEY_YELLOW | 1u << FH1_KEY_DOWN);
    float steer = (keys & (1u << FH1_KEY_RIGHT) ? 1.0f : 0.0f) - (keys & (1u << FH1_KEY_LEFT) ? 1.0f : 0.0f);
    fh1_pad_t pad;
    if (fh1_pad(0, &pad)) {                            // a stick steers by how far it leans (E-OS's 15% dead zone)
        const float jx = clampf(pad.lx / 512.0f, -1, 1);
        if (fabsf(jx) >= 0.15f) steer = jx;
        if (pad.ly < -0.3f * 512) gas = true;
    }
    if (s_auto) {
        gas = true, brake = false;
        steer = clampf(aim_angle(&s_player) * 3.0f, -1, 1);
    }
    s_steer = steer, s_braking = brake;
    s_race_ms += ms;
    player_physics(&s_player, dt, gas, brake, steer);
    s_travel += s_player.speed * dt;
    if (s_travel >= 10) s_travel -= 10 * (int)(s_travel / 10);
    motor(gas, now);
    if (advance_cp(&s_player, &s_cp_next, &s_lap)) {
        lap_done();
        if (s_lap >= TOTAL_LAPS) {
            finish_race(now);
            return;
        }
    }
    for (int i = 0; i < NUM_AI; i++) ai_update(&s_ai[i], &s_ai_cp[i], &s_ai_lap[i], dt);
    for (int i = 0; i < NUM_AI; i++)
        if (bump(&s_player, &s_ai[i]) && now - s_bump_ms >= 120) {
            s_bump_ms = now;
            beep(NOTE_G3, 50);
        }
    s_player.x = clampf(s_player.x, 1, MAP_W - 2);
    s_player.y = clampf(s_player.y, 1, MAP_H - 2);
}

static int frame(uint16_t *px, int w, int h, uint32_t dt_ms, void *user)
{
    (void)dt_ms, (void)user;
    const uint32_t now = fh1_millis();
    char cmd[48];
    while (fh1_dev_command(cmd, sizeof(cmd))) dev(cmd, now), s_redraw = true;
    uint32_t keys = 0;
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) keys |= 1u << k;
    const uint32_t edge = keys & ~s_prev_keys;
    s_prev_keys = keys;
    const uint32_t ms = now - s_last_ms;
    s_last_ms = now;
    const float dt = clampf(ms / 1000.0f, 0.001f, 0.05f);
    const int before = s_state;

    if (arcade_paused()) {
        for (int k = 0; k <= FH1_KEY_R1; k++) {
            if (!(edge & (1u << k))) continue;
            const int r = arcade_pause_key(k);
            if (r == ARCADE_RESUME && s_state == ST_COUNTDOWN) s_state_ms = now;   // the count goes on from where it was
            if (r == ARCADE_RESTART) start_race(now);
            else if (r == ARCADE_EXIT) to_title();
        }
        if (edge) s_redraw = true;
    } else switch (s_state) {
    case ST_TITLE:
        s_title_t += dt * 0.12f;
        if (s_title_t > 2 * PI) s_title_t -= 2 * PI;
        if (s_show_records) {
            if (edge) s_show_records = false, arcade_sound(FH1_SND_BACK);
        } else if (edge & (1u << FH1_KEY_RED | 1u << FH1_KEY_START)) arcade_sound(FH1_SND_START), start_race(now);
        else if (edge & (1u << FH1_KEY_BLUE)) s_show_records = true, arcade_sound(FH1_SND_OPEN);
        else if (edge & (1u << FH1_KEY_YELLOW)) {
            arcade_sound(FH1_SND_EXIT);
            return FH1_FRAME_END;
        }
        if (edge) s_redraw = true;
        break;
    case ST_COUNTDOWN:
        if (edge & (1u << FH1_KEY_START)) {
            arcade_pause_open();
            s_redraw = true;
            break;
        }
        if (now - s_state_ms >= 1000) {                // 3, 2, 1: the lights fill up; then green, and go
            s_state_ms = now;
            if (--s_count <= 0) {
                s_state = ST_RACING;
                s_race_ms = s_lap_start = 0;
                s_go_ms = s_lights_ms = now;
                beep(NOTE_E5, 40);
                fh1_lights_set(FH1_LIGHT_GREEN);
            } else {
                beep(NOTE_A4, 50);
                fh1_lights_set(s_count == 2 ? FH1_LIGHT_RED | FH1_LIGHT_YELLOW : FH1_LIGHT_RED | FH1_LIGHT_YELLOW | FH1_LIGHT_BLUE);
            }
        }
        break;
    case ST_RACING:
        if (edge & (1u << FH1_KEY_START)) {
            motor_off();
            arcade_pause_open();
            s_redraw = true;
            break;
        }
        if (s_lights_ms && now - s_lights_ms >= 600) s_lights_ms = 0, fh1_lights_auto();
        race_step(keys, dt, ms > 100 ? 100 : ms, now);
        break;
    case ST_FINISH:
        if (now - s_state_ms > 600)
            for (int k = 0; k <= FH1_KEY_R1; k++) {
                if (!(edge & (1u << k))) continue;
                const int r = arcade_end_key(k);
                if (r == ARCADE_RESTART) start_race(now);
                else if (r == ARCADE_EXIT) to_title();
            }
        break;
    }

    // drawn about 30 times a second (input every frame), or at once when something changed
    const bool moving = !arcade_paused() && s_state != ST_FINISH && !s_show_records;
    if (s_redraw || s_state != before || (moving && now - s_last_draw >= 33) || now - s_last_draw >= 250) {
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
    motor_off();
    tone_free();
    map_release(s_cells);
    s_cells = NULL;
    fh1_lights_auto();
    fh1_app_exit();
}

int app_main(int argc, char *argv[])
{
    (void)argc, (void)argv;
    s_cells = map_alloc(MW * MW);
    if (!s_cells) {
        fh1_ui_message("Corrida 7", "Sem memória.");
        return 0;
    }
    build_track();
    arcade_kind(ARCADE_TIME);
    arcade_init();
    tone_set(TONE_SQUARE, 90);
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) s_prev_keys |= 1u << k;
    s_last_ms = fh1_millis();
    if (!fh1_screen_open(16, frame, closed, NULL)) {
        map_release(s_cells);
        s_cells = NULL;
        fh1_ui_message("Corrida 7", "Não foi possível usar a tela.");
    }
    return 0;
}

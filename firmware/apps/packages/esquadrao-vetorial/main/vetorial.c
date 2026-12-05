// Esquadrão Vetorial: wireframe shapes fly at you from every side of space; turn to find them (the radar shows
// where) and shoot them down before they reach you. A port of E-OS's Wireframe 3D (github.com/emir173/esp32-console,
// MIT: LICENSE-EOS), its rules and numbers as they are, its 3D in engine/w3d.c, drawn on a 160 x 120 canvas shown
// doubled (engine/lowres.c), its status strip in sharp text. Its second screen's radar is a corner of the view.
//
// The D-pad or the stick turns (a stick by how far it leans); red fires (held: as fast as the gun allows). Start
// pauses. A shape that reaches you shakes a controller that can rumble and flashes the red light.
//
// Development commands (fh1dev.py op dev "TEXT"): "auto" (it aims at the nearest and fires), "god" (no harm, again:
// harm), "hp N", "kills N" (the wave follows), "log" (the counts).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fh1_sdk.h"
#include "arcade.h"
#include "lowres.h"
#include "tone.h"
#include "ui.h"
#include "w3d.h"

// ── The canvas: the view above, the status strip below ──
#define CW 160
#define CH 120
#define FIELD_H 110                    // E-OS's 116 rows of view, here 110: the strip is 10 (20 on the screen)

// ── E-OS's numbers ──
#define MAX_STARS 30
#define MAX_OBJECTS 8
#define MAX_BULLETS 6
#define MAX_BOOMS 6
#define MAX_DUST 20
#define FOCAL 80.0f
#define NEAR_CLIP 1.0f
#define SPAWN_DIST_MIN 30.0f
#define SPAWN_DIST_RANGE 20.0f
#define OBJ_BASE_SPEED 3.75f
#define BULLET_SPEED 37.5f
#define BULLET_LIFETIME 1.6f
#define COLLIDE_DIST 3.0f
#define DESPAWN_DIST 60.0f
#define SHOOT_CD 0.4f
#define SPAWN_BASE_INT 1.6f
#define SPAWN_WAVE_DEC 0.12f
#define SPAWN_MIN_INT 0.6f
#define HIT_FLASH_DUR 0.24f
#define BOOM_DUR 0.6f
#define DUST_SPEED 7.5f
#define DUST_Z_RESET 40.0f
#define CAM_YAW_SPEED 1.5f
#define CAM_PITCH_SPEED 1.0f
#define CAM_PITCH_MAX 0.5f
#define INITIAL_HP 5
#define INITIAL_SPAWN_T 2.4f
#define PI 3.14159265f

#define COL_BG LR_RGB(2, 2, 8)
#define COL_WIRE_CYAN LR_RGB(0, 255, 255)
#define COL_WIRE_GREEN LR_RGB(0, 255, 80)
#define COL_WIRE_RED LR_RGB(255, 60, 60)
#define COL_WIRE_GOLD LR_RGB(255, 200, 40)
#define COL_BULLET LR_RGB(255, 255, 100)
#define COL_HIT LR_RGB(255, 100, 100)
#define COL_CROSS LR_RGB(0, 255, 0)
#define COL_HUD_BG LR_RGB(0, 0, 20)
#define COL_BOOM LR_RGB(255, 180, 40)
#define COL_RADAR LR_RGB(20, 70, 70)
#define COL_RADAR_DOT LR_RGB(120, 255, 255)

// E-OS's buzzer notes
#define NOTE_G3 196
#define NOTE_A4 440
#define NOTE_C5 523
#define NOTE_D5 587
#define NOTE_E5 659
#define NOTE_G5 784

// ── The shapes (E-OS's meshes) ──
static const float CUBE_V[8][3] = { { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 },
                                    { -1, -1, 1 },  { 1, -1, 1 },  { 1, 1, 1 },  { -1, 1, 1 } };
static const uint8_t CUBE_E[12][2] = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 },
                                       { 6, 7 }, { 7, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
static const float PYR_V[5][3] = { { 0, -1.5f, 0 }, { -1, 0.5f, -1 }, { 1, 0.5f, -1 }, { 1, 0.5f, 1 }, { -1, 0.5f, 1 } };
static const uint8_t PYR_E[8][2] = { { 0, 1 }, { 0, 2 }, { 0, 3 }, { 0, 4 }, { 1, 2 }, { 2, 3 }, { 3, 4 }, { 4, 1 } };
static const float DIAM_V[6][3] = { { 0, -1.5f, 0 }, { 0, 1.5f, 0 }, { -1, 0, -1 }, { 1, 0, -1 }, { 1, 0, 1 }, { -1, 0, 1 } };
static const uint8_t DIAM_E[12][2] = { { 0, 2 }, { 0, 3 }, { 0, 4 }, { 0, 5 }, { 1, 2 }, { 1, 3 },
                                       { 1, 4 }, { 1, 5 }, { 2, 3 }, { 3, 4 }, { 4, 5 }, { 5, 2 } };
enum { OBJ_CUBE, OBJ_PYRAMID, OBJ_DIAMOND };
static const w3_mesh_t MESH[3] = { { CUBE_V, 8, CUBE_E, 12 }, { PYR_V, 5, PYR_E, 8 }, { DIAM_V, 6, DIAM_E, 12 } };
static const uint16_t MESH_COL[3] = { COL_WIRE_CYAN, COL_WIRE_GREEN, COL_WIRE_GOLD };

enum { ST_TITLE, ST_PLAY, ST_GAMEOVER };

typedef struct { int x, y; uint8_t bright; } star_t;
typedef struct { w3_vec pos, vel, prev; float rot, rot_speed, scale; int type, hp; float hit_t; bool active; } object_t;
typedef struct { w3_vec pos, vel; float life; bool active; } bullet_t;
typedef struct { w3_vec pos; float t; bool active; } boom_t;

static star_t s_stars[MAX_STARS];
static object_t s_obj[MAX_OBJECTS];
static bullet_t s_bul[MAX_BULLETS];
static boom_t s_boom[MAX_BOOMS];
static w3_vec s_dust[MAX_DUST];
static int s_score, s_hp, s_kills, s_wave;
static float s_spawn_t, s_shoot_cd, s_yaw, s_pitch;

static int s_state = ST_TITLE, s_end_flags;
static bool s_show_records, s_auto, s_god, s_redraw = true, s_recorded = true;
static uint32_t s_state_ms, s_last_ms, s_last_draw, s_prev_keys;
static lr_t s_lr;

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo); }   // E-OS's random(lo, hi): lo..hi-1
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static void beep(int hz, int ms) { tone_play(hz, ms); }

static w3_cam_t camera(void)
{
    return (w3_cam_t){ .pos = w3(0, 0, 0), .yaw = s_yaw, .pitch = s_pitch, .focal = FOCAL, .near = NEAR_CLIP,
                       .cx = CW / 2, .cy = FIELD_H / 2 };
}

// ── Setting up ──

static void dust_reset(w3_vec *d, float z) { *d = w3((float)rnd(-40, 40), (float)rnd(-20, 20), z); }

static void reset_game(void)
{
    s_score = s_kills = s_wave = 0;
    s_hp = INITIAL_HP;
    s_spawn_t = INITIAL_SPAWN_T;
    s_shoot_cd = s_yaw = s_pitch = 0;
    s_recorded = false;
    memset(s_obj, 0, sizeof(s_obj)), memset(s_bul, 0, sizeof(s_bul)), memset(s_boom, 0, sizeof(s_boom));
    for (int i = 0; i < MAX_DUST; i++) dust_reset(&s_dust[i], (float)rnd(5, 50));
}

// The run's score into the user's table, once: at its end, or when it is left (E-OS kept a run left half way).
static void record(void)
{
    if (s_recorded) return;
    s_recorded = true;
    s_end_flags = arcade_score(s_score);
}

// ── Spawning, explosions (E-OS's) ──

static void spawn(void)
{
    for (int i = 0; i < MAX_OBJECTS; i++) {
        object_t *o = &s_obj[i];
        if (o->active) continue;
        *o = (object_t){ .active = true, .type = rnd(0, 3), .scale = 1.0f + rnd(0, 100) / 100.0f,
                         .rot = rnd(0, 628) / 100.0f, .rot_speed = 0.5f + rnd(0, 125) / 100.0f };
        // somewhere 30 to 50 away, any side, a little above or below; heading near you
        const float dist = SPAWN_DIST_MIN + rnd(0, (int)(SPAWN_DIST_RANGE * 10)) / 10.0f;
        const float h = rnd(0, 628) / 100.0f, v = rnd(-30, 30) * PI / 180.0f;
        o->pos = w3(sinf(h) * cosf(v) * dist, sinf(v) * dist * 0.5f, cosf(h) * cosf(v) * dist);
        o->prev = o->pos;
        const w3_vec target = w3((float)rnd(-8, 8), (float)rnd(-4, 4), (float)rnd(-8, 8));
        o->vel = w3_mul(w3_norm(w3_sub(target, o->pos)), OBJ_BASE_SPEED + rnd(0, 100) / 20.0f + s_wave * 0.5f);
        o->hp = o->type == OBJ_CUBE ? 2 : o->type == OBJ_PYRAMID ? 1 : 3;
        return;
    }
}

static void boom(w3_vec p)
{
    for (int i = 0; i < MAX_BOOMS; i++)
        if (!s_boom[i].active) {
            s_boom[i] = (boom_t){ p, 0, true };
            return;
        }
}

static void game_over(uint32_t now)
{
    s_hp = 0;
    s_state = ST_GAMEOVER;
    s_state_ms = now;
    s_auto = false;
    record();
    arcade_sound(FH1_SND_LOSE);
}

// ── Updates (E-OS's, by the frame's time) ──

static void objects_update(float dt, uint32_t now)
{
    for (int i = 0; i < MAX_OBJECTS; i++) {
        object_t *o = &s_obj[i];
        if (!o->active) continue;
        o->prev = o->pos;
        o->rot += o->rot_speed * dt;
        if (o->hit_t > 0 && (o->hit_t -= dt) < 0) o->hit_t = 0;
        o->pos = w3_add(o->pos, w3_mul(o->vel, dt));
        if (w3_seg_dist2(o->prev, o->pos) < COLLIDE_DIST * COLLIDE_DIST && !s_god) {   // it reached you
            o->active = false;
            s_hp--;
            boom(o->pos);
            beep(NOTE_G3, 100);
            fh1_pad_rumble(0, 120, 200, 180);
            fh1_lights_blink(FH1_LIGHT_RED, 2, 80, 60);
            if (s_hp <= 0) {
                game_over(now);
                return;
            }
            continue;
        }
        if (w3_len(o->pos) > DESPAWN_DIST) o->active = false;
    }
}

static void bullets_update(float dt)
{
    for (int i = 0; i < MAX_BULLETS; i++) {
        bullet_t *b = &s_bul[i];
        if (!b->active) continue;
        if (b->life <= 0) {
            b->active = false;
            continue;
        }
        const w3_vec before = b->pos;
        const float step = dt < b->life ? dt : b->life;
        b->pos = w3_add(b->pos, w3_mul(b->vel, step));
        b->life -= step;
        for (int j = 0; j < MAX_OBJECTS; j++) {         // the shot's path against the shape's, both moving
            object_t *o = &s_obj[j];
            if (!o->active) continue;
            const w3_vec end = w3_add(o->prev, w3_mul(w3_sub(o->pos, o->prev), dt > 0 ? step / dt : 0));
            const float r = o->scale * 2.0f;
            if (w3_seg_dist2(w3_sub(before, o->prev), w3_sub(b->pos, end)) >= r * r) continue;
            b->active = false;
            o->hp--;
            o->hit_t = HIT_FLASH_DUR;
            if (o->hp <= 0) {
                o->active = false;
                boom(o->pos);
                s_score += o->type == OBJ_DIAMOND ? 150 : o->type == OBJ_CUBE ? 100 : 75;
                s_kills++;
                beep(NOTE_D5, 40);
            } else beep(NOTE_A4, 25);
            break;
        }
        if (b->life <= 0) b->active = false;
    }
}

static void spawning(float dt)
{
    if (s_kills / 10 > s_wave) {                       // every ten down: the next wave, faster and more at once
        s_wave = s_kills / 10;
        static const tone_note_t fanfare[] = { { NOTE_C5, 50 }, { NOTE_E5, 50 }, { NOTE_G5, 40 } };
        tone_melody(fanfare, 3, 10);
        fh1_lights_blink(FH1_LIGHT_RED | FH1_LIGHT_YELLOW | FH1_LIGHT_BLUE | FH1_LIGHT_GREEN, 1, 150, 0);
    }
    if ((s_spawn_t -= dt) > 0) return;
    int active = 0;
    for (int i = 0; i < MAX_OBJECTS; i++) active += s_obj[i].active;
    if (active < (3 + s_wave < MAX_OBJECTS ? 3 + s_wave : MAX_OBJECTS)) spawn();
    s_spawn_t = SPAWN_BASE_INT - s_wave * SPAWN_WAVE_DEC > SPAWN_MIN_INT ? SPAWN_BASE_INT - s_wave * SPAWN_WAVE_DEC : SPAWN_MIN_INT;
}

static void fire(void)
{
    if (s_shoot_cd > 0) return;
    const w3_vec dir = w3_rot_y(w3_rot_x(w3(0, 0, 1), s_pitch), s_yaw);
    for (int i = 0; i < MAX_BULLETS; i++)
        if (!s_bul[i].active) {
            s_bul[i] = (bullet_t){ w3(0, 0, 0), w3_mul(dir, BULLET_SPEED), BULLET_LIFETIME, true };
            s_shoot_cd = SHOOT_CD;
            beep(NOTE_A4 + rnd(-3, 4) * 5, 25);         // E-OS's ±15 Hz, in 5 Hz steps (fewer tones kept)
            return;
        }
}

static void booms_update(float dt)
{
    for (int i = 0; i < MAX_BOOMS; i++)
        if (s_boom[i].active && (s_boom[i].t += dt) > BOOM_DUR) s_boom[i].active = false;
}

static void dust_update(float dt)
{
    for (int i = 0; i < MAX_DUST; i++)
        if ((s_dust[i].z -= DUST_SPEED * dt) < 1.0f) dust_reset(&s_dust[i], DUST_Z_RESET + rnd(0, 10));
}

// ── Drawing (E-OS's Renderer.h on the canvas) ──

static void line_lr(void *t, int x0, int y0, int x1, int y1, uint16_t c) { lr_line(t, x0, y0, x1, y1, c); }

// A point on the view (false: behind, or off it).
static bool point(const w3_cam_t *c, w3_vec p, int *sx, int *sy)
{
    return w3_project(c, w3_view(c, p), sx, sy) && *sx >= 0 && *sx < CW && *sy >= 0 && *sy < FIELD_H;
}

static void draw_stars(void)
{
    for (int i = 0; i < MAX_STARS; i++) {
        int sx = (s_stars[i].x - (int)(s_yaw * 30)) % CW, sy = (s_stars[i].y - (int)(s_pitch * 20)) % FIELD_H;
        if (sx < 0) sx += CW;
        if (sy < 0) sy += FIELD_H;
        const int b = s_stars[i].bright;
        lr_pixel(&s_lr, sx, sy, LR_RGB(b, b, b + 30));
    }
}

static void draw_dust(const w3_cam_t *c)
{
    for (int i = 0; i < MAX_DUST; i++) {
        int sx, sy;
        if (!point(c, s_dust[i], &sx, &sy)) continue;
        const int b = (int)clampf(600.0f / s_dust[i].z, 10, 80);
        lr_pixel(&s_lr, sx, sy, LR_RGB(b / 2, b / 2, b));
    }
}

static void draw_objects(const w3_cam_t *c)
{
    for (int i = 0; i < MAX_OBJECTS; i++) {
        const object_t *o = &s_obj[i];
        if (!o->active) continue;
        w3_mesh(c, &MESH[o->type], o->pos, o->rot, o->scale, o->hit_t > 0 ? COL_HIT : MESH_COL[o->type], line_lr, &s_lr);
        int hx, hy;                                    // its hits left, above it
        if (w3_project(c, w3_view(c, w3_add(o->pos, w3(0, -o->scale * 2.0f, 0))), &hx, &hy))
            for (int h = 0; h < o->hp; h++) lr_fill(&s_lr, hx - o->hp * 2 + h * 4, hy, 3, 2, COL_WIRE_RED);
    }
}

static void draw_bullets(const w3_cam_t *c)
{
    for (int i = 0; i < MAX_BULLETS; i++) {
        int sx, sy;
        if (s_bul[i].active && w3_project(c, w3_view(c, s_bul[i].pos), &sx, &sy)) lr_fill_circle(&s_lr, sx, sy, 2, COL_BULLET);
    }
}

static void draw_booms(const w3_cam_t *c)
{
    for (int i = 0; i < MAX_BOOMS; i++) {
        const boom_t *b = &s_boom[i];
        int sx, sy;
        if (!b->active || !w3_project(c, w3_view(c, b->pos), &sx, &sy)) continue;
        const int r = 3 + (int)(b->t * 12.5f);
        lr_circle(&s_lr, sx, sy, r, b->t < 0.24f ? COL_BOOM : b->t < 0.4f ? COL_WIRE_RED : LR_RGB(100, 40, 20));
        if (b->t < 0.32f) lr_circle(&s_lr, sx, sy, r / 2, COL_BOOM);
    }
}

static void draw_crosshair(void)
{
    const int cx = CW / 2, cy = FIELD_H / 2;
    lr_hline(&s_lr, cx - 6, cy, 4, COL_CROSS), lr_hline(&s_lr, cx + 3, cy, 4, COL_CROSS);
    lr_vline(&s_lr, cx, cy - 6, 4, COL_CROSS), lr_vline(&s_lr, cx, cy + 3, 4, COL_CROSS);
    lr_pixel(&s_lr, cx, cy, COL_CROSS);
}

// The radar (E-OS's second screen), in the view's top right: you in the middle facing up, each shape by its
// direction and distance (out to 50), nearer ones bigger; a sweep going round.
static void draw_radar(uint32_t now)
{
    const int cx = CW - 15, cy = 15, r = 12;
    lr_circle(&s_lr, cx, cy, r, COL_RADAR), lr_circle(&s_lr, cx, cy, r / 2, COL_RADAR);
    lr_hline(&s_lr, cx - r, cy, r * 2, COL_RADAR), lr_vline(&s_lr, cx, cy - r, r * 2, COL_RADAR);
    const float sweep = (now % 3000) / 3000.0f * 2 * PI;
    lr_line(&s_lr, cx, cy, cx + (int)(sinf(sweep) * r), cy - (int)(cosf(sweep) * r), LR_RGB(40, 140, 140));
    lr_fill_tri(&s_lr, cx, cy - 2, cx - 2, cy + 2, cx + 2, cy + 2, COL_CROSS);
    for (int i = 0; i < MAX_OBJECTS; i++) {
        const object_t *o = &s_obj[i];
        if (!o->active) continue;
        const w3_vec rel = w3_norm(w3_rot_y(o->pos, -s_yaw));
        const float d = w3_len(o->pos), k = d / 50.0f * r > r ? r : d / 50.0f * r;
        const int x = (int)clampf(cx + rel.x * k, cx - r + 2, cx + r - 2), y = (int)clampf(cy - rel.z * k, cy - r + 2, cy + r - 2);
        const int sz = d < 20 ? 3 : d < 35 ? 2 : 1;
        lr_fill(&s_lr, x - sz / 2, y - sz / 2, sz, sz, COL_RADAR_DOT);
    }
}

static int text_w(const char *s, int scale)            // in UTF-8 characters
{
    int n = 0;
    for (; *s; s++)
        if ((*s & 0xC0) != 0x80) n++;
    return n * 8 * scale;
}

// The strip: the score, the lives (red squares), the wave and the shapes shot down.
static void draw_hud(uint16_t *px, int w, int h)
{
    char b[32];
    snprintf(b, sizeof(b), "%d", s_score);
    lr_fill(&s_lr, 0, FIELD_H, CW, CH - FIELD_H, COL_HUD_BG);
    lr_hline(&s_lr, 0, FIELD_H, CW, LR_RGB(40, 40, 80));
    const int lives_x = (8 + text_w(b, 1)) / 2 + 4;
    for (int i = 0; i < s_hp; i++) lr_fill(&s_lr, lives_x + i * 8, FIELD_H + 3, 5, 5, COL_WIRE_RED);
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    fh1_px_text(px, w, h, 8, FIELD_H * 2 + 6, b, 0xb4b4c8, 1);
    char k[24];
    snprintf(k, sizeof(k), "Abates %d", s_kills);
    fh1_px_text(px, w, h, w - 8 - text_w(k, 1), FIELD_H * 2 + 6, k, 0xb4b4b4, 1);
    snprintf(b, sizeof(b), "Onda %d", s_wave + 1);
    fh1_px_text(px, w, h, w - 8 - text_w(k, 1) - 16 - text_w(b, 1), FIELD_H * 2 + 6, b, 0x64ff64, 1);
}

static void draw_play(uint16_t *px, int w, int h, uint32_t now)
{
    const w3_cam_t c = camera();
    lr_clear(&s_lr, COL_BG);
    draw_stars();
    draw_dust(&c);
    draw_objects(&c);
    draw_bullets(&c);
    draw_booms(&c);
    draw_crosshair();
    draw_radar(now);
    draw_hud(px, w, h);
}

static void text_shadow(uint16_t *px, int w, int h, int x, int y, const char *s, uint32_t rgb, uint32_t shadow, int scale)
{
    fh1_px_text(px, w, h, x + scale, y + scale, s, shadow, scale);
    fh1_px_text(px, w, h, x, y, s, rgb, scale);
}

static void draw_title(uint16_t *px, int w, int h, uint32_t now)
{
    lr_clear(&s_lr, COL_BG);
    draw_stars();
    const w3_cam_t c = { .focal = FOCAL, .near = NEAR_CLIP, .cx = CW / 2, .cy = FIELD_H / 2 };
    w3_mesh(&c, &MESH[OBJ_CUBE], w3(0, 0.6f, 8.5f), now * 0.00125f, 1.7f, COL_WIRE_CYAN, line_lr, &s_lr);
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    text_shadow(px, w, h, (w - text_w("Esquadrão", 3)) / 2, 14, "Esquadrão", 0x00ffff, 0x145078, 3);
    text_shadow(px, w, h, (w - text_w("Vetorial", 3)) / 2, 44, "Vetorial", 0x00ffff, 0x145078, 3);
    char b[40];
    snprintf(b, sizeof(b), "Seu melhor: %ld", (long)arcade_best());
    fh1_px_text(px, w, h, (w - text_w(b, 1)) / 2, 192, b, 0xffff00, 1);
    const ui_t u = { px, w, h };
    const char *hints = "{RED} jogar {BLUE} recordes {YELLOW} sair";
    ui_hints(&u, (w - ui_hints_width(hints)) / 2, 214, hints, 0xffffff);
    if (s_show_records) arcade_records_draw(&u, 0, 0);
}

static void draw(uint16_t *px, int w, int h, uint32_t now)
{
    const ui_t u = { px, w, h };
    if (s_state == ST_TITLE) draw_title(px, w, h, now);
    else draw_play(px, w, h, now);
    if (s_state == ST_GAMEOVER) {
        char l0[32], l1[32];
        snprintf(l0, sizeof(l0), "Abates: %d", s_kills);
        snprintf(l1, sizeof(l1), "Onda %d", s_wave + 1);
        const arcade_end_t e = { .title = "Fim de jogo", .title_rgb = 0xff5050, .lines = { l0, l1 }, .n = 2,
                                 .score = s_score, .flags = s_end_flags };
        arcade_end_draw(&u, &e, now);
    }
    if (arcade_paused()) arcade_pause_draw(&u, now);
}

// ── Development commands ──

static void dev(const char *line)
{
    int n;
    if (!strcmp(line, "auto")) s_auto = true;
    else if (!strcmp(line, "god")) s_god = !s_god;
    else if (sscanf(line, "hp %d", &n) == 1) s_hp = n;
    else if (sscanf(line, "kills %d", &n) == 1) s_kills = n;
    else if (!strcmp(line, "log")) {
        int alive = 0;
        for (int i = 0; i < MAX_OBJECTS; i++) alive += s_obj[i].active;
        fh1_log("vetorial: state %d score %d kills %d wave %d hp %d shapes %d yaw %d pitch %d best %ld", s_state, s_score,
                s_kills, s_wave + 1, s_hp, alive, (int)(s_yaw * 57.3f), (int)(s_pitch * 57.3f), (long)arcade_best());
    } else fh1_log("vetorial: not understood: %s", line);
}

// ── The frame ──

static float wrap_angle(float a)
{
    while (a > PI) a -= 2 * PI;
    while (a < -PI) a += 2 * PI;
    return a;
}

static void play_step(uint32_t keys, float dt, uint32_t now)
{
    float jx = (keys & (1u << FH1_KEY_RIGHT) ? 1.0f : 0.0f) - (keys & (1u << FH1_KEY_LEFT) ? 1.0f : 0.0f);
    float jy = (keys & (1u << FH1_KEY_DOWN) ? 1.0f : 0.0f) - (keys & (1u << FH1_KEY_UP) ? 1.0f : 0.0f);
    fh1_pad_t pad;
    if (fh1_pad(0, &pad)) {                            // a stick turns by how far it leans (E-OS's 15% dead zone)
        const float sx = clampf(pad.lx / 512.0f, -1, 1), sy = clampf(pad.ly / 512.0f, -1, 1);
        if (fabsf(sx) >= 0.15f) jx = sx;
        if (fabsf(sy) >= 0.15f) jy = sy;
    }
    bool firing = keys & (1u << FH1_KEY_RED);
    if (s_auto) {                                      // towards the nearest shape, firing
        float best = 1e9f;
        for (int i = 0; i < MAX_OBJECTS; i++) {
            const object_t *o = &s_obj[i];
            if (!o->active || w3_len(o->pos) >= best) continue;
            const float yaw = atan2f(o->pos.x, o->pos.z), pitch = -atan2f(o->pos.y, sqrtf(o->pos.x * o->pos.x + o->pos.z * o->pos.z));
            // not one already past (god lets them through) nor one too high or low to aim at
            if (w3_dot(o->pos, o->vel) > 0 || fabsf(pitch) > CAM_PITCH_MAX) continue;
            best = w3_len(o->pos);
            jx = clampf(wrap_angle(yaw - s_yaw) * 4, -1, 1), jy = clampf(-(pitch - s_pitch) * 4, -1, 1);
        }
        firing = true;
    }
    s_yaw = wrap_angle(s_yaw + jx * CAM_YAW_SPEED * dt);
    s_pitch = clampf(s_pitch - jy * CAM_PITCH_SPEED * dt, -CAM_PITCH_MAX, CAM_PITCH_MAX);
    if (s_shoot_cd > 0 && (s_shoot_cd -= dt) < 0) s_shoot_cd = 0;
    if (firing) fire();
    objects_update(dt, now);
    if (s_state != ST_PLAY) return;
    bullets_update(dt);
    spawning(dt);
    booms_update(dt);
    dust_update(dt);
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
    const float dt = clampf((now - s_last_ms) / 1000.0f, 0.001f, 0.05f);
    s_last_ms = now;
    const int before = s_state;

    if (arcade_paused()) {
        dust_update(dt);                               // (E-OS's dust drifts on while paused)
        for (int k = 0; k <= FH1_KEY_R1; k++) {
            if (!(edge & (1u << k))) continue;
            const int r = arcade_pause_key(k);
            if (r == ARCADE_RESTART) record(), reset_game();
            else if (r == ARCADE_EXIT) record(), s_state = ST_TITLE;
        }
        if (edge) s_redraw = true;
    } else switch (s_state) {
    case ST_TITLE:
        if (s_show_records) {
            if (edge) s_show_records = false, arcade_sound(FH1_SND_BACK);
        } else if (edge & (1u << FH1_KEY_RED | 1u << FH1_KEY_START)) {
            arcade_sound(FH1_SND_START);
            reset_game();
            s_state = ST_PLAY;
        } else if (edge & (1u << FH1_KEY_BLUE)) s_show_records = true, arcade_sound(FH1_SND_OPEN);
        else if (edge & (1u << FH1_KEY_YELLOW)) {
            arcade_sound(FH1_SND_EXIT);
            return FH1_FRAME_END;
        }
        if (edge) s_redraw = true;
        break;
    case ST_PLAY:
        if (edge & (1u << FH1_KEY_START)) {
            arcade_pause_open();
            s_redraw = true;
            break;
        }
        play_step(keys, dt, now);
        break;
    case ST_GAMEOVER:
        if (now - s_state_ms > 600)
            for (int k = 0; k <= FH1_KEY_R1; k++) {
                if (!(edge & (1u << k))) continue;
                const int r = arcade_end_key(k);
                if (r == ARCADE_RESTART) reset_game(), s_state = ST_PLAY;
                else if (r == ARCADE_EXIT) s_state = ST_TITLE;
            }
        break;
    }

    // drawn about 30 times a second (input every frame), or at once when something changed
    const bool moving = !s_show_records && s_state != ST_GAMEOVER;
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
    if (s_state != ST_TITLE) record();
    tone_free();
    lr_free(&s_lr);
    fh1_lights_auto();
    fh1_app_exit();
}

int app_main(int argc, char *argv[])
{
    (void)argc, (void)argv;
    if (!lr_init(&s_lr, CW, CH)) {
        fh1_ui_message("Esquadrão Vetorial", "Sem memória.");
        return 0;
    }
    srand(fh1_millis());
    for (int i = 0; i < MAX_STARS; i++)
        s_stars[i] = (star_t){ rnd(0, CW), rnd(0, FIELD_H), (uint8_t)rnd(40, 160) };
    arcade_init();
    tone_set(TONE_SQUARE, 90);
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) s_prev_keys |= 1u << k;
    s_last_ms = fh1_millis();
    if (!fh1_screen_open(16, frame, closed, NULL)) {
        lr_free(&s_lr);
        fh1_ui_message("Esquadrão Vetorial", "Não foi possível usar a tela.");
    }
    return 0;
}

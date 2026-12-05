// Ataque Galáctico: a ship at the bottom of a starfield against waves of enemy ships, a boss every fifth wave,
// power-ups left by what you shoot down. A port of E-OS's Galactic Strike (github.com/emir173/esp32-console, MIT:
// LICENSE-EOS), its rules, waves and numbers as they are, drawn on a 160 x 120 canvas shown doubled
// (engine/lowres.c), its status strip in sharp text.
//
// The D-pad or the stick moves (a stick by how far it leans); red fires (held: as fast as the gun allows). Start
// pauses. A hit shakes a controller that can rumble and flashes the red light.
//
// Development commands (fh1dev.py op dev "TEXT"): "wave N" (wave N next), "power triple|shield|life", "hp N",
// "god" (no harm, again: harm), "auto" (it flies itself: under the nearest enemy, firing), "log" (the counts).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fh1_sdk.h"
#include "arcade.h"
#include "lowres.h"
#include "tone.h"
#include "ui.h"

// ── The canvas: the field above, the status strip below ──
#define CW 160
#define CH 120
#define PLAY_H 110                     // E-OS's 116 rows of field, here 110: the strip is 10 (20 on the screen)

// ── E-OS's numbers ──
#define MAX_P_BULLETS 16
#define MAX_E_BULLETS 24
#define MAX_ENEMIES 12
#define MAX_STARS 40
#define MAX_EXPLOSIONS 8
#define MAX_POWERUPS 3
#define SHIP_W 9
#define SHIP_H 10
#define SHOOT_COOLDOWN 0.267f
#define SHIP_SPEED 75.0f

#define COL_BG LR_RGB(5, 5, 15)
#define COL_STAR_DIM LR_RGB(60, 60, 80)
#define COL_STAR_BRI LR_RGB(180, 180, 220)
#define COL_STAR_GOLD LR_RGB(255, 220, 100)
#define COL_SHIP_A LR_RGB(80, 200, 255)
#define COL_SHIP_B LR_RGB(40, 130, 200)
#define COL_SHIP_ENG LR_RGB(255, 150, 40)
#define COL_BULLET_P LR_RGB(255, 255, 100)
#define COL_BULLET_E LR_RGB(255, 80, 80)
#define COL_EN_BASIC LR_RGB(220, 60, 60)
#define COL_EN_FAST LR_RGB(255, 180, 40)
#define COL_EN_TANK LR_RGB(100, 200, 100)
#define COL_EN_BOSS LR_RGB(200, 60, 200)
#define COL_BOOM_A LR_RGB(255, 200, 60)
#define COL_BOOM_B LR_RGB(255, 100, 40)
#define COL_BOOM_C LR_RGB(255, 60, 20)
#define COL_PWR_TRIPLE LR_RGB(255, 255, 100)
#define COL_PWR_SHIELD LR_RGB(80, 200, 255)
#define COL_PWR_LIFE LR_RGB(255, 80, 80)
#define COL_HUD_BG LR_RGB(0, 0, 30)
#define COL_WHITE LR_RGB(255, 255, 255)

// E-OS's buzzer notes
#define NOTE_G3 196
#define NOTE_C4 262
#define NOTE_G4 392
#define NOTE_A4 440
#define NOTE_D5 587
#define NOTE_E5 659
#define NOTE_G5 784

enum { ST_TITLE, ST_PLAY, ST_GAMEOVER };
enum { EN_BASIC, EN_FAST, EN_TANK, EN_BOSS };
enum { PWR_TRIPLE, PWR_SHIELD, PWR_LIFE };

typedef struct { float x, y, speed; uint8_t layer; } star_t;
typedef struct { float x, y, vx, vy; bool active; } bullet_t;
typedef struct { float x, y, elapsed; bool active; } boom_t;
typedef struct { float x, y, vx, vy; int hp, max_hp; float shoot_t, shoot_every; int type; bool active; } enemy_t;
typedef struct { float x, y; int type; bool active; } power_t;
typedef struct { float x, y; int hp, max_hp; float cooldown, triple, shield, invinc; int score; } ship_t;

static star_t s_stars[MAX_STARS];
static bullet_t s_pb[MAX_P_BULLETS], s_eb[MAX_E_BULLETS];
static enemy_t s_en[MAX_ENEMIES];
static boom_t s_boom[MAX_EXPLOSIONS];
static power_t s_pw[MAX_POWERUPS];
static ship_t s_ship;
static int s_wave, s_wave_spawned, s_wave_size;
static float s_wave_timer, s_anim_t;
static bool s_wave_on;

static int s_state = ST_TITLE, s_end_flags;
static bool s_show_records, s_auto, s_god, s_redraw = true, s_recorded = true;
static uint32_t s_state_ms, s_last_ms, s_last_draw, s_prev_keys;
static lr_t s_lr;

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo); }   // E-OS's random(lo, hi): lo..hi-1
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int anim_frame(void) { return (int)(s_anim_t * 30.0f); }
static void beep(int hz, int ms) { tone_play(hz, ms); }

// ── Setting up ──

static void stars_init(void)
{
    for (int i = 0; i < MAX_STARS; i++) {
        star_t *s = &s_stars[i];
        s->x = (float)rnd(0, CW), s->y = (float)rnd(0, CH);
        s->layer = (uint8_t)rnd(0, 3);
        s->speed = 9.0f + s->layer * 12.0f;
    }
}

static void stars_update(float dt)
{
    for (int i = 0; i < MAX_STARS; i++) {
        s_stars[i].y += s_stars[i].speed * dt;
        if (s_stars[i].y > CH) s_stars[i].y = 0, s_stars[i].x = (float)rnd(0, CW);
    }
}

static void reset_game(void)
{
    s_recorded = false;
    s_ship = (ship_t){ .x = CW / 2, .y = PLAY_H - 12, .hp = 5, .max_hp = 5, .invinc = 3.0f };
    s_wave = 0, s_wave_timer = 3.0f, s_wave_spawned = 0, s_wave_size = 4, s_wave_on = true;
    s_anim_t = 0;
    memset(s_pb, 0, sizeof(s_pb)), memset(s_eb, 0, sizeof(s_eb)), memset(s_en, 0, sizeof(s_en));
    memset(s_boom, 0, sizeof(s_boom)), memset(s_pw, 0, sizeof(s_pw));
}

// ── Shots, explosions, power-ups (E-OS's Projectiles.h, Player.h) ──

static void boom(float x, float y)
{
    for (int i = 0; i < MAX_EXPLOSIONS; i++)
        if (!s_boom[i].active) {
            s_boom[i] = (boom_t){ x, y, 0, true };
            return;
        }
}

static void power_drop(float x, float y)                // a quarter of the time
{
    if (rnd(0, 100) > 25) return;
    for (int i = 0; i < MAX_POWERUPS; i++)
        if (!s_pw[i].active) {
            s_pw[i] = (power_t){ x, y, rnd(0, 3), true };
            return;
        }
}

static void fire_enemy(float x, float y, float vx, float vy)
{
    for (int i = 0; i < MAX_E_BULLETS; i++)
        if (!s_eb[i].active) {
            s_eb[i] = (bullet_t){ x, y + 5, vx, vy, true };
            return;
        }
}

static void fire_player(void)
{
    if (s_ship.cooldown > 0) return;
    s_ship.cooldown = SHOOT_COOLDOWN;
    for (int i = 0; i < MAX_P_BULLETS; i++)
        if (!s_pb[i].active) {
            s_pb[i] = (bullet_t){ s_ship.x, s_ship.y - 5, 0, -120.0f, true };
            break;
        }
    if (s_ship.triple > 0)                             // two more, to the sides
        for (int s = 0; s < 2; s++)
            for (int i = 0; i < MAX_P_BULLETS; i++)
                if (!s_pb[i].active) {
                    s_pb[i] = (bullet_t){ s_ship.x, s_ship.y - 3, s ? 45.0f : -45.0f, -105.0f, true };
                    break;
                }
    beep(NOTE_A4, 25);
}

static void bullets_update(float dt)
{
    for (int i = 0; i < MAX_P_BULLETS; i++) {
        bullet_t *b = &s_pb[i];
        if (!b->active) continue;
        b->x += b->vx * dt, b->y += b->vy * dt;
        if (b->y < -5 || b->x < -5 || b->x > CW + 5) b->active = false;
    }
    for (int i = 0; i < MAX_E_BULLETS; i++) {
        bullet_t *b = &s_eb[i];
        if (!b->active) continue;
        b->x += b->vx * dt, b->y += b->vy * dt;
        if (b->y < -5 || b->y > CH + 5 || b->x < -5 || b->x > CW + 5) b->active = false;
    }
}

// The run's score into the user's table, once: at its end, or when it is left (E-OS kept a run left half way).
static void record(void)
{
    if (s_recorded) return;
    s_recorded = true;
    s_end_flags = arcade_score(s_ship.score);
}

static void game_over(uint32_t now)
{
    record();
    s_state = ST_GAMEOVER;
    s_state_ms = now;
    s_auto = false;
    arcade_sound(FH1_SND_LOSE);
}

// The ship hit (by a shot or a ship): a life gone, three seconds unharmed; false when it was the last.
static bool ship_hit(uint32_t now)
{
    s_ship.hp--;
    s_ship.invinc = 3.0f;
    boom(s_ship.x, s_ship.y);
    beep(NOTE_G3, 100);
    fh1_pad_rumble(0, 120, 200, 180);
    fh1_lights_blink(FH1_LIGHT_RED, 2, 80, 60);
    if (s_ship.hp > 0) return true;
    game_over(now);
    return false;
}

static int enemy_w(const enemy_t *e) { return e->type == EN_BOSS ? 16 : 8; }

static void collisions(float dt, uint32_t now)
{
    for (int b = 0; b < MAX_P_BULLETS; b++) {
        if (!s_pb[b].active) continue;
        for (int i = 0; i < MAX_ENEMIES; i++) {
            enemy_t *e = &s_en[i];
            if (!e->active) continue;
            const float ew = (float)enemy_w(e), eh = e->type == EN_BOSS ? 12 : 8;
            if (fabsf(s_pb[b].x - e->x) >= ew / 2 || fabsf(s_pb[b].y - e->y) >= eh / 2) continue;
            s_pb[b].active = false;
            if (--e->hp <= 0) {
                e->active = false;
                boom(e->x, e->y);
                s_ship.score += e->type == EN_BOSS ? 500 : e->type == EN_TANK ? 100 : e->type == EN_FAST ? 75 : 50;
                beep(NOTE_D5, 40);
                power_drop(e->x, e->y);
            } else beep(NOTE_A4, 20);
            break;
        }
    }
    if (s_ship.invinc <= 0 && !s_god)
        for (int b = 0; b < MAX_E_BULLETS; b++) {
            if (!s_eb[b].active) continue;
            if (fabsf(s_eb[b].x - s_ship.x) >= SHIP_W / 2 + 2 || fabsf(s_eb[b].y - s_ship.y) >= SHIP_H / 2 + 2) continue;
            s_eb[b].active = false;
            if (s_ship.shield > 0) {                   // the shield takes it, a second of it
                s_ship.shield -= 1.0f;
                beep(NOTE_G4, 30);
            } else if (!ship_hit(now)) return;
            break;
        }
    if (s_ship.invinc <= 0 && !s_god)
        for (int i = 0; i < MAX_ENEMIES; i++) {
            const enemy_t *e = &s_en[i];
            if (!e->active) continue;
            if (fabsf(e->x - s_ship.x) < enemy_w(e) / 2 + SHIP_W / 2 && fabsf(e->y - s_ship.y) < 8) {
                if (!ship_hit(now)) return;
                break;
            }
        }
    for (int i = 0; i < MAX_POWERUPS; i++) {
        power_t *p = &s_pw[i];
        if (!p->active) continue;
        p->y += 24.0f * dt;
        if (p->y > CH + 10) {
            p->active = false;
            continue;
        }
        if (fabsf(p->x - s_ship.x) >= 8 || fabsf(p->y - s_ship.y) >= 8) continue;
        p->active = false;
        switch (p->type) {
        case PWR_TRIPLE: s_ship.triple = 10.0f, beep(NOTE_E5, 40); break;
        case PWR_SHIELD: s_ship.shield = 10.0f, beep(NOTE_D5, 40); break;
        default:
            if (s_ship.hp < s_ship.max_hp) s_ship.hp++;
            beep(NOTE_G5, 40);
        }
    }
}

static void booms_update(float dt)
{
    for (int i = 0; i < MAX_EXPLOSIONS; i++)
        if (s_boom[i].active && (s_boom[i].elapsed += dt) > 0.4f) s_boom[i].active = false;
}

// ── Enemies and waves (E-OS's Enemies.h) ──

static void spawn(int type)
{
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &s_en[i];
        if (e->active) continue;
        *e = (enemy_t){ .active = true, .type = type, .x = (float)rnd(15, CW - 15), .y = -10, .vx = rnd(0, 2) ? 9.0f : -9.0f };
        switch (type) {
        case EN_BASIC: e->vy = 18, e->hp = 1, e->shoot_every = 3; break;
        case EN_FAST: e->vy = 36, e->hp = 1, e->shoot_every = 4; break;
        case EN_TANK: e->vy = 12, e->hp = 3, e->shoot_every = 2; break;
        default: e->x = CW / 2, e->vy = 6, e->hp = 15, e->shoot_every = 1; break;
        }
        e->max_hp = e->hp;
        e->shoot_t = e->shoot_every;
        return;
    }
}

static void enemies_update(float dt)
{
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &s_en[i];
        if (!e->active) continue;
        e->x += e->vx * dt, e->y += e->vy * dt;
        if (e->x < 10 || e->x > CW - 10) e->vx = -e->vx;
        if (e->type == EN_BOSS && e->y > 40) e->vy = 0, e->y = 40;
        if (e->y > CH + 15) {
            e->active = false;
            continue;
        }
        e->shoot_t -= dt;
        if (e->shoot_t > 0 || e->y >= s_ship.y) continue;
        e->shoot_t = e->shoot_every;                    // at the ship: the boss three at once, spread
        float dx = s_ship.x - e->x, dy = s_ship.y - e->y;
        const float len = sqrtf(dx * dx + dy * dy);
        if (len > 1) dx /= len, dy /= len;
        if (e->type == EN_BOSS)
            for (int s = -1; s <= 1; s++) {
                const float a = s * 0.3f;
                fire_enemy(e->x, e->y, (dx * cosf(a) - dy * sinf(a)) * 45.0f, (dx * sinf(a) + dy * cosf(a)) * 45.0f);
            }
        else {
            const float v = e->type == EN_FAST ? 54.0f : 36.0f;
            fire_enemy(e->x, e->y, dx * v, dy * v);
            beep(NOTE_C4, 25);
        }
    }
}

static void waves_update(float dt)
{
    if (!s_wave_on || (s_wave_timer -= dt) > 0) return;
    if (s_wave_spawned < s_wave_size) {
        if ((s_wave + 1) % 5 == 0 && s_wave_spawned == 0) spawn(EN_BOSS);
        else {
            const int r = rnd(0, 100);
            spawn(r < 50 ? EN_BASIC : r < 80 ? EN_FAST : EN_TANK);
        }
        s_wave_spawned++;
        s_wave_timer = (40.0f + rnd(0, 30)) / 30.0f;
        return;
    }
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (s_en[i].active) return;
    s_wave++;                                           // all down: the next wave in 3 s, one more ship (up to 10)
    s_wave_spawned = 0;
    s_wave_size = 4 + s_wave < 10 ? 4 + s_wave : 10;
    s_wave_timer = 3.0f;
    beep(NOTE_E5, 40);
}

// ── Drawing (E-OS's Renderer.h on the canvas) ──

static void draw_stars(void)
{
    static const uint16_t col[3] = { COL_STAR_DIM, COL_STAR_BRI, COL_STAR_GOLD };
    for (int i = 0; i < MAX_STARS; i++) lr_pixel(&s_lr, (int)s_stars[i].x, (int)s_stars[i].y, col[s_stars[i].layer]);
}

static void draw_ship_at(int sx, int sy)
{
    lr_fill_tri(&s_lr, sx, sy - 3, sx - 6, sy + 4, sx + 6, sy + 4, COL_SHIP_A);       // wings
    lr_tri(&s_lr, sx, sy - 3, sx - 6, sy + 4, sx + 6, sy + 4, COL_SHIP_B);
    lr_fill(&s_lr, sx - 1, sy - 6, 3, 10, COL_SHIP_B);                                 // body, its nose
    lr_pixel(&s_lr, sx, sy - 7, COL_SHIP_A);
    lr_fill(&s_lr, sx - 1, sy - 2, 3, 3, LR_RGB(200, 230, 255));                       // cockpit, a glint
    lr_pixel(&s_lr, sx, sy - 1, COL_WHITE);
    lr_vline(&s_lr, sx - 6, sy, 3, LR_RGB(255, 80, 80));                               // guns on the wing tips
    lr_vline(&s_lr, sx + 6, sy, 3, LR_RGB(255, 80, 80));
    const int f = anim_frame();
    if (f % 3) {                                                                       // the engine's flame
        const int fh = 2 + f % 2;
        lr_fill(&s_lr, sx - 1, sy + 4, 3, fh, COL_SHIP_ENG);
        lr_pixel(&s_lr, sx, sy + 4 + fh, LR_RGB(255, 255, 100));
    }
}

static void draw_ship(void)
{
    if (s_ship.invinc > 0 && ((int)(s_ship.invinc * 10.0f) % 2)) return;   // blinking while unharmed
    const int sx = (int)s_ship.x, sy = (int)s_ship.y;
    draw_ship_at(sx, sy);
    if (s_ship.shield > 0) {
        lr_circle(&s_lr, sx, sy, 8, LR_RGB(60, 160, 255));
        if (anim_frame() % 4 < 2) lr_circle(&s_lr, sx, sy, 9, LR_RGB(30, 100, 200));
    }
}

static void draw_bullets(void)
{
    for (int i = 0; i < MAX_P_BULLETS; i++)
        if (s_pb[i].active) lr_fill(&s_lr, (int)s_pb[i].x - 1, (int)s_pb[i].y - 1, 2, 3, COL_BULLET_P);
    for (int i = 0; i < MAX_E_BULLETS; i++)
        if (s_eb[i].active) lr_fill_circle(&s_lr, (int)s_eb[i].x, (int)s_eb[i].y, 2, COL_BULLET_E);
}

static void draw_enemies(void)
{
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const enemy_t *e = &s_en[i];
        if (!e->active) continue;
        const int sx = (int)e->x, sy = (int)e->y;
        switch (e->type) {
        case EN_BASIC:
            lr_fill_tri(&s_lr, sx, sy + 4, sx - 4, sy - 3, sx + 4, sy - 3, COL_EN_BASIC);
            lr_pixel(&s_lr, sx - 1, sy, COL_WHITE), lr_pixel(&s_lr, sx + 1, sy, COL_WHITE);
            break;
        case EN_FAST:
            lr_fill_tri(&s_lr, sx, sy + 3, sx - 3, sy - 3, sx + 3, sy - 3, COL_EN_FAST);
            lr_pixel(&s_lr, sx, sy, COL_WHITE);
            break;
        case EN_TANK:
            lr_fill(&s_lr, sx - 4, sy - 4, 9, 8, COL_EN_TANK);
            lr_rect(&s_lr, sx - 4, sy - 4, 9, 8, LR_RGB(60, 150, 60));
            lr_fill(&s_lr, sx - 1, sy + 2, 3, 3, LR_RGB(200, 200, 200));
            break;
        default:
            lr_fill(&s_lr, sx - 8, sy - 6, 17, 12, COL_EN_BOSS);
            lr_rect(&s_lr, sx - 8, sy - 6, 17, 12, LR_RGB(150, 40, 150));
            lr_fill(&s_lr, sx - 4, sy - 3, 3, 3, LR_RGB(255, 80, 80));
            lr_fill(&s_lr, sx + 2, sy - 3, 3, 3, LR_RGB(255, 80, 80));
            lr_fill(&s_lr, sx - 8, sy - 9, 16 * e->hp / e->max_hp, 2, LR_RGB(255, 60, 60));   // its health
            lr_rect(&s_lr, sx - 8, sy - 9, 16, 2, LR_RGB(100, 100, 100));
        }
    }
}

static void draw_booms(void)
{
    for (int i = 0; i < MAX_EXPLOSIONS; i++) {
        if (!s_boom[i].active) continue;
        const int f = (int)(s_boom[i].elapsed * 30.0f), r = 3 + f;
        const uint16_t c = f < 4 ? COL_BOOM_A : f < 8 ? COL_BOOM_B : COL_BOOM_C;
        lr_circle(&s_lr, (int)s_boom[i].x, (int)s_boom[i].y, r, c);
        if (f < 6) lr_fill_circle(&s_lr, (int)s_boom[i].x, (int)s_boom[i].y, r / 2, c);
    }
}

static const uint16_t PWR_COL[3] = { COL_PWR_TRIPLE, COL_PWR_SHIELD, COL_PWR_LIFE };

static void draw_powers(void)
{
    for (int i = 0; i < MAX_POWERUPS; i++)
        if (s_pw[i].active) {
            lr_fill(&s_lr, (int)s_pw[i].x - 4, (int)s_pw[i].y - 4, 9, 9, PWR_COL[s_pw[i].type]);
            lr_rect(&s_lr, (int)s_pw[i].x - 4, (int)s_pw[i].y - 4, 9, 9, COL_WHITE);
        }
}

// Their letters, sharp, over the canvas shown (T triple, S shield, + a life).
static void draw_power_letters(uint16_t *px, int w, int h)
{
    static const char *const L[3] = { "T", "S", "+" };
    for (int i = 0; i < MAX_POWERUPS; i++)
        if (s_pw[i].active) fh1_px_text(px, w, h, (int)s_pw[i].x * 2 - 3, (int)s_pw[i].y * 2 - 3, L[s_pw[i].type], 0, 1);
}

static int text_w(const char *s, int scale)            // in UTF-8 characters
{
    int n = 0;
    for (; *s; s++)
        if ((*s & 0xC0) != 0x80) n++;
    return n * 8 * scale;
}

// The strip: the score, the lives (red squares), the power-ups running, the wave.
static void draw_hud(uint16_t *px, int w, int h)
{
    char b[32];
    snprintf(b, sizeof(b), "%d", s_ship.score);
    lr_fill(&s_lr, 0, PLAY_H, CW, CH - PLAY_H, COL_HUD_BG);
    lr_hline(&s_lr, 0, PLAY_H, CW, LR_RGB(40, 40, 80));
    const int lives_x = (8 + text_w(b, 1)) / 2 + 4;
    for (int i = 0; i < s_ship.hp; i++) lr_fill(&s_lr, lives_x + i * 7, PLAY_H + 3, 5, 5, LR_RGB(255, 60, 60));
    const int pw_x = lives_x + s_ship.max_hp * 7 + 4;
    if (s_ship.triple > 0) lr_fill(&s_lr, pw_x, PLAY_H + 3, 3, 5, COL_PWR_TRIPLE);
    if (s_ship.shield > 0) lr_fill(&s_lr, pw_x + 5, PLAY_H + 3, 3, 5, COL_PWR_SHIELD);
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    fh1_px_text(px, w, h, 8, PLAY_H * 2 + 6, b, 0xb4b4c8, 1);
    snprintf(b, sizeof(b), "Onda %d", s_wave + 1);
    fh1_px_text(px, w, h, w - 8 - text_w(b, 1), PLAY_H * 2 + 6, b, 0x64ff64, 1);
}

static void draw_play(uint16_t *px, int w, int h)
{
    lr_clear(&s_lr, COL_BG);
    draw_stars();
    draw_bullets();
    draw_enemies();
    draw_ship();
    draw_booms();
    draw_powers();
    draw_hud(px, w, h);
    draw_power_letters(px, w, h);
}

static void text_shadow(uint16_t *px, int w, int h, int x, int y, const char *s, uint32_t rgb, uint32_t shadow, int scale)
{
    fh1_px_text(px, w, h, x + scale, y + scale, s, shadow, scale);
    fh1_px_text(px, w, h, x, y, s, rgb, scale);
}

static void draw_title(uint16_t *px, int w, int h)
{
    lr_clear(&s_lr, COL_BG);
    draw_stars();
    draw_ship_at(CW / 2, 70);
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    text_shadow(px, w, h, (w - text_w("Ataque", 3)) / 2, 22, "Ataque", 0x50c8ff, 0x143c78, 3);
    text_shadow(px, w, h, (w - text_w("Galáctico", 3)) / 2, 58, "Galáctico", 0xffc83c, 0x503c14, 3);
    char b[40];
    snprintf(b, sizeof(b), "Seu melhor: %ld", (long)arcade_best());
    fh1_px_text(px, w, h, (w - text_w(b, 1)) / 2, 180, b, 0xffff00, 1);
    const ui_t u = { px, w, h };
    const char *hints = "{RED} jogar {BLUE} recordes {YELLOW} sair";
    ui_hints(&u, (w - ui_hints_width(hints)) / 2, 212, hints, 0xffffff);
    if (s_show_records) arcade_records_draw(&u, 0, 0);
}

static void draw(uint16_t *px, int w, int h, uint32_t now)
{
    const ui_t u = { px, w, h };
    if (s_state == ST_TITLE) draw_title(px, w, h);
    else draw_play(px, w, h);
    if (s_state == ST_GAMEOVER) {
        char l0[32];
        snprintf(l0, sizeof(l0), "Onda %d", s_wave + 1);
        const arcade_end_t e = { .title = "Fim de jogo", .title_rgb = 0xff5050, .lines = { l0 }, .n = 1,
                                 .score = s_ship.score, .flags = s_end_flags };
        arcade_end_draw(&u, &e, now);
    }
    if (arcade_paused()) arcade_pause_draw(&u, now);
}

// ── Development commands ──

static void dev(const char *line)
{
    int n;
    char a[16];
    if (sscanf(line, "wave %d", &n) == 1 && n >= 1) {
        s_wave = n - 1, s_wave_spawned = 0, s_wave_size = 4 + s_wave < 10 ? 4 + s_wave : 10, s_wave_timer = 0.5f;
        for (int i = 0; i < MAX_ENEMIES; i++) s_en[i].active = false;
    } else if (sscanf(line, "power %15s", a) == 1) {
        if (!strcmp(a, "triple")) s_ship.triple = 10.0f;
        else if (!strcmp(a, "shield")) s_ship.shield = 10.0f;
        else if (!strcmp(a, "life") && s_ship.hp < s_ship.max_hp) s_ship.hp++;
    } else if (sscanf(line, "hp %d", &n) == 1) s_ship.hp = n;
    else if (!strcmp(line, "god")) s_god = !s_god;
    else if (!strcmp(line, "auto")) s_auto = true;
    else if (!strcmp(line, "log")) {
        int alive = 0;
        for (int i = 0; i < MAX_ENEMIES; i++) alive += s_en[i].active;
        fh1_log("ataque: state %d score %d wave %d hp %d enemies %d triple %d shield %d best %ld", s_state, s_ship.score,
                s_wave + 1, s_ship.hp, alive, (int)s_ship.triple, (int)s_ship.shield, (long)arcade_best());
    } else fh1_log("ataque: not understood: %s", line);
}

// ── The frame ──

static void play_step(uint32_t keys, float dt, uint32_t now)
{
    float mx = (keys & (1u << FH1_KEY_RIGHT) ? 1.0f : 0.0f) - (keys & (1u << FH1_KEY_LEFT) ? 1.0f : 0.0f);
    float my = (keys & (1u << FH1_KEY_DOWN) ? 1.0f : 0.0f) - (keys & (1u << FH1_KEY_UP) ? 1.0f : 0.0f);
    fh1_pad_t pad;
    if (fh1_pad(0, &pad)) {                            // a stick moves by how far it leans (E-OS's 15% dead zone)
        const float jx = clampf(pad.lx / 512.0f, -1, 1), jy = clampf(pad.ly / 512.0f, -1, 1);
        if (fabsf(jx) >= 0.15f || fabsf(jy) >= 0.15f) mx = fabsf(jx) >= 0.15f ? jx : 0, my = fabsf(jy) >= 0.15f ? jy : 0;
    }
    bool fire = keys & (1u << FH1_KEY_RED);
    if (s_auto) {                                      // under the nearest enemy, firing
        float best = 1e9f, tx = CW / 2;
        for (int i = 0; i < MAX_ENEMIES; i++)
            if (s_en[i].active && s_en[i].y > 0 && fabsf(s_en[i].x - s_ship.x) < best) best = fabsf(s_en[i].x - s_ship.x), tx = s_en[i].x;
        mx = clampf((tx - s_ship.x) / 6.0f, -1, 1), my = 0, fire = true;
    }
    const float m = mx * mx + my * my;
    if (m > 1) mx /= sqrtf(m), my /= sqrtf(m);
    s_ship.x = clampf(s_ship.x + mx * SHIP_SPEED * dt, 6, CW - 6);
    s_ship.y = clampf(s_ship.y + my * SHIP_SPEED * dt, 10, PLAY_H - 8);
    if (s_ship.cooldown > 0) s_ship.cooldown -= dt;
    if (s_ship.invinc > 0) s_ship.invinc -= dt;
    if (s_ship.triple > 0) s_ship.triple -= dt;
    if (s_ship.shield > 0) s_ship.shield -= dt;
    if (fire) fire_player();
    bullets_update(dt);
    enemies_update(dt);
    waves_update(dt);
    collisions(dt, now);
    if (s_state == ST_PLAY) booms_update(dt);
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
        for (int k = 0; k <= FH1_KEY_R1; k++) {
            if (!(edge & (1u << k))) continue;
            const int r = arcade_pause_key(k);
            if (r == ARCADE_RESTART) record(), reset_game(), beep(NOTE_E5, 50);
            else if (r == ARCADE_EXIT) record(), s_state = ST_TITLE;
        }
        if (edge) s_redraw = true;
    } else {
        s_anim_t += dt;
        stars_update(dt);
        switch (s_state) {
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
    }

    // drawn about 30 times a second (input every frame), or at once when something changed
    const bool moving = !arcade_paused() && !s_show_records;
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
        fh1_ui_message("Ataque Galáctico", "Sem memória.");
        return 0;
    }
    srand(fh1_millis());
    stars_init();
    arcade_init();
    tone_set(TONE_SQUARE, 90);
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) s_prev_keys |= 1u << k;
    s_last_ms = fh1_millis();
    if (!fh1_screen_open(16, frame, closed, NULL)) {
        lr_free(&s_lr);
        fh1_ui_message("Ataque Galáctico", "Não foi possível usar a tela.");
    }
    return 0;
}

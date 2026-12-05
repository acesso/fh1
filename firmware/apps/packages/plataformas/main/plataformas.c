// Plataformas: run and jump through three levels to each one's flag, picking up coins, over spikes and pits, onto
// the enemy that walks there. A port of E-OS's Platformer (github.com/emir173/esp32-console, MIT: LICENSE-EOS), its
// levels, physics and numbers as they are, drawn on a 160 x 120 canvas shown doubled (engine/lowres.c), its
// status strip in sharp text.
//
// Left and right (the D-pad or the stick) run; red jumps (held longer, higher). Start pauses. A coin flashes the
// yellow light, the flag all of them; a death the red one, and a controller that can rumbles.
//
// Development commands (fh1dev.py op dev "TEXT"): "level N" (level N, 1-3), "at COL ROW" (you there, in tiles),
// "lives N", "god" (no harm, again: harm), "log" (where you are, the counts).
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

// ── The canvas: E-OS's 128 rows less the first map row (always air), the status strip over the next ──
#define CW 160
#define CH 120
#define VIEW_Y 8                       // map y at the canvas's top
#define HUD_H 10

// ── E-OS's numbers (physics in ticks of 1/30 s) ──
#define TILE 8
enum { T_AIR, T_GROUND, T_BRICK, T_SPIKE, T_COIN, T_FLAG, T_ENEMY };
#define GRAVITY 0.55f
#define JUMP_VEL (-5.6f)
#define MOVE_SPD 1.8f
#define MAX_FALL 5.5f
#define JUMP_BUFFER 8.0f
#define COYOTE_TIME 7.0f
#define DT_SCALE 30.0f
#define PW 6
#define PH 7
#define MAX_ENEMIES 8
#define DEAD_MS 1000
#define CLEAR_MS 2000

#define COL_SKY LR_RGB(25, 20, 65)
#define COL_GRASS_TOP LR_RGB(70, 200, 90)
#define COL_GRASS LR_RGB(45, 140, 55)
#define COL_BRICK_A LR_RGB(185, 65, 50)
#define COL_BRICK_B LR_RGB(145, 45, 35)
#define COL_SPIKE LR_RGB(200, 200, 220)
#define COL_SPIKE_TIP LR_RGB(255, 60, 60)
#define COL_COIN_A LR_RGB(255, 220, 40)
#define COL_COIN_B LR_RGB(255, 255, 180)
#define COL_FLAG_POLE LR_RGB(180, 180, 180)
#define COL_FLAG_RED LR_RGB(255, 50, 50)
#define COL_PLR_A LR_RGB(80, 200, 255)
#define COL_PLR_B LR_RGB(40, 130, 200)
#define COL_ENEMY_A LR_RGB(220, 60, 60)
#define COL_ENEMY_B LR_RGB(170, 40, 40)
#define COL_WHITE LR_RGB(255, 255, 255)
#define COL_BLACK 0
#define COL_HUD_BG LR_RGB(10, 8, 20)
#define COL_HUD_LINE LR_RGB(40, 40, 60)

// E-OS's buzzer notes
#define NOTE_G3 196
#define NOTE_E4 330
#define NOTE_C5 523
#define NOTE_D5 587
#define NOTE_E5 659
#define NOTE_G5 784

enum { ST_TITLE, ST_PLAY, ST_DEAD, ST_CLEAR, ST_GAMEOVER, ST_WIN };

typedef struct {
    float x, y, vx, vy;
    bool grounded, facing_right;
    int lives, coins, score;
    float invinc, jump_buf, coyote;
} player_t;
typedef struct { float x, y, vx, left, right; bool active; } enemy_t;

static uint8_t s_map[MAP_H][MAP_W];
static player_t P;
static enemy_t s_en[MAX_ENEMIES];
static int s_n_en, s_level, s_cam;

static int s_state = ST_TITLE, s_end_flags;
static bool s_show_records, s_god, s_redraw = true, s_recorded;
static uint32_t s_state_ms, s_last_ms, s_last_draw, s_prev_keys, s_tick0;
static lr_t s_lr;

static void beep(int hz, int ms) { tone_play(hz, ms); }
static int tick(void) { return (int)((fh1_millis() - s_tick0) * 60 / 1000); }   // E-OS's frame count (60 a second)

// ── The map (E-OS's Physics.h) ──

static uint8_t tile_at(int col, int row)
{
    if (row >= MAP_H) return T_AIR;                    // below is a pit, not a floor
    if (col < 0 || col >= MAP_W || row < 0) return T_GROUND;
    return s_map[row][col];
}

static int tile_of(float pos) { return (int)floorf(pos / TILE); }
static bool solid(int col, int row) { const uint8_t t = tile_at(col, row); return t == T_GROUND || t == T_BRICK; }

static void load_level(int lvl)
{
    s_n_en = 0;
    for (int r = 0; r < MAP_H; r++)
        for (int c = 0; c < MAP_W; c++) {
            const uint8_t t = LEVELS[lvl][r * MAP_W + c];
            if (t == T_ENEMY) {
                if (s_n_en < MAX_ENEMIES)
                    s_en[s_n_en++] = (enemy_t){ .x = c * TILE, .y = r * TILE, .vx = 0.5f, .left = (c - 3) * TILE,
                                                .right = (c + 3) * TILE, .active = true };
                s_map[r][c] = T_AIR;
            } else s_map[r][c] = t;
        }
    P.x = 2 * TILE, P.y = 14 * TILE, P.vx = P.vy = 0;
    P.grounded = false, P.facing_right = true;
    P.invinc = 60.0f, P.jump_buf = P.coyote = 0;
    s_cam = 0;
}

static void reset_game(void)
{
    P.lives = 3, P.coins = 0, P.score = 0;
    s_level = 0;
    s_recorded = false;
    load_level(0);
}

// The run's score into the user's table, once (at its end, or when it is left).
static void record(void)
{
    if (s_recorded) return;
    s_recorded = true;
    s_end_flags = arcade_score(P.score);
}

static void die(bool falling, uint32_t now)
{
    if (s_state != ST_PLAY || (!falling && (P.invinc > 0 || s_god))) return;
    P.lives--;
    beep(NOTE_G3, 100);
    fh1_lights_blink(FH1_LIGHT_RED, 2, 80, 60);
    fh1_pad_rumble(0, 120, 200, 200);
    s_state_ms = now;
    if (P.lives > 0) {
        s_state = ST_DEAD;
        return;
    }
    s_state = ST_GAMEOVER;
    record();
    arcade_sound(FH1_SND_LOSE);
}

// Moved a pixel at most at a time, so a slow frame cannot pass through a tile.
static void physics(float dt, uint32_t now)
{
    const float dx = P.vx * dt;
    const int sx = fabsf(dx) > 1 ? (int)ceilf(fabsf(dx)) : 1;
    for (int i = 0; i < sx; i++) {
        P.x += dx / sx;
        const int col = tile_of(P.vx < 0 ? P.x : P.x + PW - 0.001f);
        if (P.vx != 0 && (solid(col, tile_of(P.y)) || solid(col, tile_of(P.y + PH - 0.001f)))) {
            P.x = P.vx < 0 ? (col + 1) * TILE : col * TILE - PW;
            P.vx = 0;
            break;
        }
    }
    if (P.x < 0) P.x = 0;
    if (P.x > MAP_W * TILE - PW) P.x = MAP_W * TILE - PW;
    P.vy += GRAVITY * dt;
    if (P.vy > MAX_FALL) P.vy = MAX_FALL;
    const float dy = P.vy * dt;
    const int sy = fabsf(dy) > 1 ? (int)ceilf(fabsf(dy)) : 1;
    P.grounded = false;
    for (int i = 0; i < sy; i++) {
        P.y += dy / sy;
        const bool falling = P.vy >= 0;
        const int row = tile_of(falling ? P.y + PH : P.y);
        if (solid(tile_of(P.x), row) || solid(tile_of(P.x + PW - 0.001f), row)) {
            P.y = falling ? row * TILE - PH : (row + 1) * TILE;
            P.vy = 0;
            P.grounded = falling;
            if (falling) P.coyote = COYOTE_TIME;
            break;
        }
    }
    if (P.y > MAP_H * TILE + 4) {                      // fallen in a pit: even while unharmed
        die(true, now);
        return;
    }
    if (!P.grounded && P.coyote > 0) P.coyote -= dt;
}

static void pickups(uint32_t now)
{
    const int c1 = tile_of(P.x) < 0 ? 0 : tile_of(P.x), c2 = tile_of(P.x + PW - 0.001f) > MAP_W - 1 ? MAP_W - 1 : tile_of(P.x + PW - 0.001f);
    const int r1 = tile_of(P.y) < 0 ? 0 : tile_of(P.y), r2 = tile_of(P.y + PH - 0.001f) > MAP_H - 1 ? MAP_H - 1 : tile_of(P.y + PH - 0.001f);
    for (int r = r1; r <= r2; r++)
        for (int c = c1; c <= c2; c++) {
            const uint8_t t = tile_at(c, r);
            if (t == T_COIN) {
                s_map[r][c] = T_AIR;
                P.coins++, P.score += 10;
                beep(NOTE_E5, 30);
                fh1_lights_blink(FH1_LIGHT_YELLOW, 1, 60, 0);
            } else if (t == T_FLAG) {
                s_state = ST_CLEAR;
                s_state_ms = now;
                P.score += 100;
                static const tone_note_t fanfare[] = { { NOTE_C5, 50 }, { NOTE_E5, 50 }, { NOTE_G5, 40 } };
                tone_melody(fanfare, 3, 10);
                fh1_lights_blink(FH1_LIGHT_RED | FH1_LIGHT_YELLOW | FH1_LIGHT_BLUE | FH1_LIGHT_GREEN, 3, 120, 80);
                return;
            } else if (t == T_SPIKE && P.invinc <= 0) {
                die(false, now);
                return;
            }
        }
}

// Enemies walk three tiles each way; landed on from above they are gone (and you bounce), touched otherwise you are.
static void enemies(float dt, uint32_t now)
{
    for (int i = 0; i < s_n_en; i++) {
        enemy_t *e = &s_en[i];
        if (!e->active) continue;
        e->x += e->vx * dt;
        if (e->x <= e->left) e->x = e->left, e->vx = fabsf(e->vx);
        else if (e->x >= e->right) e->x = e->right, e->vx = -fabsf(e->vx);
        if (!(P.x + PW > e->x && P.x < e->x + 7 && P.y + PH > e->y && P.y < e->y + 7)) continue;
        if (P.vy > 0 && P.y + PH < e->y + 5) {
            e->active = false;
            P.vy = JUMP_VEL * 0.6f;
            P.grounded = false, P.coyote = 0;
            P.score += 50;
            beep(NOTE_E4, 50);
        } else if (P.invinc <= 0) {
            die(false, now);
            return;
        }
    }
}

// ── Drawing (E-OS's Renderer.h on the canvas) ──

static void draw_tiles(void)
{
    const int c0 = s_cam / TILE, c1 = c0 + CW / TILE + 2 < MAP_W ? c0 + CW / TILE + 2 : MAP_W, t = tick();
    for (int r = 0; r < MAP_H; r++) {
        const int sy = r * TILE - VIEW_Y;
        if (sy + TILE < 0 || sy >= CH) continue;
        for (int c = c0; c < c1; c++) {
            const int sx = c * TILE - s_cam;
            switch (s_map[r][c]) {
            case T_GROUND:
                lr_fill(&s_lr, sx, sy, TILE, TILE, COL_GRASS);
                lr_hline(&s_lr, sx, sy, TILE, COL_GRASS_TOP), lr_hline(&s_lr, sx, sy + 1, TILE, COL_GRASS_TOP);
                if ((c + r) % 3 == 0) lr_pixel(&s_lr, sx + 3, sy, LR_RGB(90, 230, 110));
                break;
            case T_BRICK:
                lr_fill(&s_lr, sx, sy, TILE, TILE, COL_BRICK_A);
                lr_hline(&s_lr, sx, sy + 3, TILE, COL_BRICK_B);
                lr_vline(&s_lr, sx + 3, sy, 3, COL_BRICK_B), lr_vline(&s_lr, sx + 6, sy + 4, 4, COL_BRICK_B);
                break;
            case T_SPIKE:
                for (int dy = 0; dy < TILE; dy++) lr_hline(&s_lr, sx + TILE / 2 - dy / 2, sy + dy, (dy / 2) * 2 + 1, COL_SPIKE);
                lr_pixel(&s_lr, sx + TILE / 2, sy, COL_SPIKE_TIP), lr_pixel(&s_lr, sx + TILE / 2, sy + 1, COL_SPIKE_TIP);
                break;
            case T_COIN:
                lr_fill_circle(&s_lr, sx + 3, sy + 3, 2, (t / 12) % 2 ? COL_COIN_B : COL_COIN_A);
                lr_pixel(&s_lr, sx + 2, sy + 2, COL_COIN_B);
                break;
            case T_FLAG:
                lr_vline(&s_lr, sx + 1, sy, TILE, COL_FLAG_POLE);
                lr_fill(&s_lr, sx + 2, sy + (t / 8) % 2, 5, 4, COL_FLAG_RED);
                break;
            default: break;
            }
        }
    }
}

static void draw_player(void)
{
    if (P.invinc > 0 && ((int)P.invinc / 3) % 2) return;  // blinking while unharmed
    const int sx = (int)P.x - s_cam, sy = (int)P.y - VIEW_Y;
    lr_fill(&s_lr, sx, sy, PW, PH, COL_PLR_A);
    lr_rect(&s_lr, sx, sy, PW, PH, COL_PLR_B);
    const int ex = P.facing_right ? sx + 3 : sx + 1;
    lr_fill(&s_lr, ex, sy + 2, 2, 2, COL_WHITE);
    lr_pixel(&s_lr, ex + (P.facing_right ? 1 : 0), sy + 3, COL_BLACK);
}

static void draw_enemies(void)
{
    for (int i = 0; i < s_n_en; i++) {
        const enemy_t *e = &s_en[i];
        if (!e->active) continue;
        const int sx = (int)e->x - s_cam, sy = (int)e->y - VIEW_Y;
        if (sx < -8 || sx > CW + 8) continue;
        lr_fill(&s_lr, sx, sy, 7, 7, COL_ENEMY_A);
        lr_rect(&s_lr, sx, sy, 7, 7, COL_ENEMY_B);
        lr_fill(&s_lr, sx + 1, sy + 2, 2, 2, COL_WHITE), lr_fill(&s_lr, sx + 4, sy + 2, 2, 2, COL_WHITE);
        lr_pixel(&s_lr, sx + 2, sy + 3, COL_BLACK), lr_pixel(&s_lr, sx + 5, sy + 3, COL_BLACK);
    }
}

static int text_w(const char *s, int scale)            // in UTF-8 characters
{
    int n = 0;
    for (; *s; s++)
        if ((*s & 0xC0) != 0x80) n++;
    return n * 8 * scale;
}

// The strip on top: the score, the coins, the lives (red squares), the level.
static void draw_hud(uint16_t *px, int w, int h)
{
    char sc[16], co[16];
    snprintf(sc, sizeof(sc), "%d", P.score);
    snprintf(co, sizeof(co), "x%d", P.coins);
    lr_fill(&s_lr, 0, 0, CW, HUD_H, COL_HUD_BG);
    lr_hline(&s_lr, 0, HUD_H - 1, CW, COL_HUD_LINE);
    const int coin_x = (8 + text_w(sc, 1)) / 2 + 8;
    lr_fill_circle(&s_lr, coin_x, 4, 2, COL_COIN_A), lr_fill_circle(&s_lr, coin_x, 4, 1, COL_COIN_B);
    for (int i = 0; i < P.lives; i++) lr_fill(&s_lr, 125 + i * 10, 2, 6, 6, LR_RGB(255, 60, 60));
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    fh1_px_text(px, w, h, 8, 5, sc, 0xc8c8c8, 1);
    fh1_px_text(px, w, h, coin_x * 2 + 8, 5, co, 0xffdc28, 1);
    char lv[24];
    snprintf(lv, sizeof(lv), "Fase %d", s_level + 1);
    fh1_px_text(px, w, h, 240 - 8 - text_w(lv, 1), 5, lv, 0x9098b0, 1);
}

static void draw_level(uint16_t *px, int w, int h, bool people)
{
    lr_clear(&s_lr, COL_SKY);
    draw_tiles();
    if (people) draw_enemies(), draw_player();
    draw_hud(px, w, h);
}

static void text_shadow(uint16_t *px, int w, int h, int x, int y, const char *s, uint32_t rgb, uint32_t shadow, int scale)
{
    fh1_px_text(px, w, h, x + scale, y + scale, s, shadow, scale);
    fh1_px_text(px, w, h, x, y, s, rgb, scale);
}

static void draw_title(uint16_t *px, int w, int h)
{
    lr_clear(&s_lr, COL_SKY);
    const int dx = (CW - PW * 2) / 2, dy = 55;        // the hero, large, on a strip of ground
    lr_fill(&s_lr, dx, dy, PW * 2, PH * 2, COL_PLR_A);
    lr_rect(&s_lr, dx, dy, PW * 2, PH * 2, COL_PLR_B);
    lr_fill(&s_lr, dx + 7, dy + 3, 3, 3, COL_WHITE);
    lr_pixel(&s_lr, dx + 9, dy + 5, COL_BLACK);
    for (int x = 0; x < CW; x += TILE) lr_fill(&s_lr, x, dy + 14, TILE, TILE, COL_GRASS), lr_hline(&s_lr, x, dy + 14, TILE, COL_GRASS_TOP);
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    text_shadow(px, w, h, (w - text_w("Plataformas", 3)) / 2, 40, "Plataformas", 0x50c8ff, 0x143c78, 3);
    char b[40];
    snprintf(b, sizeof(b), "Seu melhor: %ld", (long)arcade_best());
    fh1_px_text(px, w, h, (w - text_w(b, 1)) / 2, 186, b, 0xffdc28, 1);
    const ui_t u = { px, w, h };
    const char *hints = "{RED} jogar {BLUE} recordes {YELLOW} sair";
    ui_hints(&u, (w - ui_hints_width(hints)) / 2, 212, hints, 0xffffff);
    if (s_show_records) arcade_records_draw(&u, 0, 0);
}

static void draw(uint16_t *px, int w, int h, uint32_t now)
{
    const ui_t u = { px, w, h };
    switch (s_state) {
    case ST_TITLE: draw_title(px, w, h); break;
    case ST_PLAY: draw_level(px, w, h, true); break;
    case ST_DEAD: {                                     // the level without you, the lives left
        draw_level(px, w, h, false);
        char b[24];
        snprintf(b, sizeof(b), "Vidas: %d", P.lives);
        text_shadow(px, w, h, (w - text_w(b, 2)) / 2, 104, b, 0xff5050, 0, 2);
        break;
    }
    case ST_CLEAR: {                                    // the level, the box (E-OS's: you are not drawn)
        draw_level(px, w, h, false);
        char l0[32], l1[32];
        snprintf(l0, sizeof(l0), "Fase %d completa!", s_level + 1);
        snprintf(l1, sizeof(l1), "Pontos: %d", P.score);
        const int bw = 220, bh = 56, x = (w - bw) / 2, y = 80;
        ui_box(&u, x, y, bw, bh);
        fh1_px_text(px, w, h, x + (bw - text_w(l0, 1)) / 2, y + 14, l0, 0x96ff96, 1);
        fh1_px_text(px, w, h, x + (bw - text_w(l1, 1)) / 2, y + 34, l1, 0xffdc28, 1);
        break;
    }
    case ST_GAMEOVER:
    case ST_WIN: {
        draw_level(px, w, h, s_state == ST_WIN);
        char l0[32], l1[32];
        snprintf(l0, sizeof(l0), "Moedas: %d", P.coins);
        snprintf(l1, sizeof(l1), "Fase %d de %d", s_level + 1, NUM_LEVELS);
        const arcade_end_t e = { .title = s_state == ST_WIN ? "Você venceu!" : "Fim de jogo",
                                 .title_rgb = s_state == ST_WIN ? 0x50ff50 : 0xff5050, .lines = { l0, l1 }, .n = 2,
                                 .score = P.score, .flags = s_end_flags };
        arcade_end_draw(&u, &e, now);
        break;
    }
    }
    if (arcade_paused()) arcade_pause_draw(&u, now);
}

// ── Development commands ──

static void dev(const char *line, uint32_t now)
{
    int n;
    float x, y;
    if (sscanf(line, "level %d", &n) == 1 && n >= 1 && n <= NUM_LEVELS) {
        s_level = n - 1;
        load_level(s_level);
        s_state = ST_PLAY;
    } else if (sscanf(line, "at %f %f", &x, &y) == 2) P.x = x * TILE, P.y = y * TILE, P.vx = P.vy = 0;
    else if (sscanf(line, "lives %d", &n) == 1) P.lives = n;
    else if (!strcmp(line, "god")) s_god = !s_god;
    else if (!strcmp(line, "log"))
        fh1_log("plataformas: state %d level %d score %d coins %d lives %d at %d %d grounded %d", s_state, s_level + 1,
                P.score, P.coins, P.lives, (int)P.x, (int)P.y, P.grounded);
    else fh1_log("plataformas: not understood: %s", line);
    (void)now;
}

// ── The frame ──

static void play_step(uint32_t keys, uint32_t edge, float dt, uint32_t now)
{
    float jx = (keys & (1u << FH1_KEY_RIGHT) ? 1.0f : 0.0f) - (keys & (1u << FH1_KEY_LEFT) ? 1.0f : 0.0f);
    fh1_pad_t pad;
    if (fh1_pad(0, &pad) && (pad.lx >= 0.15f * 512 || pad.lx <= -0.15f * 512)) jx = pad.lx;
    if (jx < 0) P.vx = -MOVE_SPD, P.facing_right = false;
    else if (jx > 0) P.vx = MOVE_SPD, P.facing_right = true;
    else {
        P.vx *= 1.0f - 0.4f * dt;
        if (fabsf(P.vx) < 0.3f) P.vx = 0;
    }
    const bool jump_held = keys & (1u << FH1_KEY_RED);
    if (edge & (1u << FH1_KEY_RED)) P.jump_buf = JUMP_BUFFER;    // a press waits a little for the ground
    if (P.jump_buf > 0) P.jump_buf -= dt;
    if (P.jump_buf > 0 && (P.grounded || P.coyote > 0)) {       // and the ground waits a little for a press
        P.vy = JUMP_VEL;
        P.grounded = false;
        P.coyote = P.jump_buf = 0;
        beep(NOTE_D5, 22);
    }
    if (!jump_held && P.vy < -2.0f) P.vy = -2.0f;               // let go early: a lower jump
    if (P.invinc > 0) P.invinc -= dt;
    physics(dt, now);
    if (s_state == ST_PLAY) pickups(now);
    if (s_state == ST_PLAY) enemies(dt, now);
    s_cam = (int)P.x - CW / 2 + PW / 2;
    if (s_cam < 0) s_cam = 0;
    if (s_cam > MAP_W * TILE - CW) s_cam = MAP_W * TILE - CW;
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
    float dt = (now - s_last_ms) / 1000.0f * DT_SCALE;
    if (dt > 1.5f) dt = 1.5f;
    s_last_ms = now;
    const int before = s_state;

    if (arcade_paused()) {
        for (int k = 0; k <= FH1_KEY_R1; k++) {
            if (!(edge & (1u << k))) continue;
            const int r = arcade_pause_key(k);
            if (r == ARCADE_RESTART) record(), reset_game(), s_state = ST_PLAY;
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
        play_step(keys, edge, dt, now);
        break;
    case ST_DEAD:
        if (now - s_state_ms > DEAD_MS) load_level(s_level), s_state = ST_PLAY;
        break;
    case ST_CLEAR:
        if (now - s_state_ms > CLEAR_MS) {
            if (s_level + 1 >= NUM_LEVELS) {
                s_state = ST_WIN;
                s_state_ms = now;
                record();
                arcade_sound(FH1_SND_WIN);
            } else load_level(++s_level), s_state = ST_PLAY;
        }
        break;
    case ST_GAMEOVER:
    case ST_WIN:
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
    const bool moving = !arcade_paused() && !s_show_records && s_state != ST_GAMEOVER && s_state != ST_WIN;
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
    if (s_state != ST_TITLE) record();                 // left in the middle of a run: it counts, as E-OS's did
    tone_free();
    lr_free(&s_lr);
    fh1_lights_auto();
    fh1_app_exit();
}

int app_main(int argc, char *argv[])
{
    (void)argc, (void)argv;
    if (!lr_init(&s_lr, CW, CH)) {
        fh1_ui_message("Plataformas", "Sem memória.");
        return 0;
    }
    arcade_init();
    tone_set(TONE_SQUARE, 90);
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) s_prev_keys |= 1u << k;
    s_last_ms = s_tick0 = fh1_millis();
    if (!fh1_screen_open(16, frame, closed, NULL)) {
        lr_free(&s_lr);
        fh1_ui_message("Plataformas", "Não foi possível usar a tela.");
    }
    return 0;
}

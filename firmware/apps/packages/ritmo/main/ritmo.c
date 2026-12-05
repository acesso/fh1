// Ritmo: notes fall down four lanes; press a lane's button as its note crosses the line. A port of E-OS's Rhythm
// Beats (github.com/emir173/esp32-console, MIT: LICENSE-EOS), its rules, charts, melodies and numbers as they are,
// drawn on a 160 x 120 canvas shown doubled (engine/lowres.c), its text sharp at the screen's resolution.
//
// Lanes, left to right, as the face buttons sit: green (left), blue (top), yellow (bottom), red (right); the D-pad
// plays them too (left, up, down, right). A hit lights its button. Start pauses. Frames come every 10 ms, so a press
// is judged to 10 ms; the picture is drawn about 30 times a second.
//
// Development commands (fh1dev.py op dev "TEXT"): "song N" (start song N, 0-2), "health N", "end" (the song's end
// now), "auto" (it plays itself, every note on time, until the song ends), "log" (the counts).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fh1_sdk.h"
#include "arcade.h"
#include "lowres.h"
#include "tone.h"
#include "ui.h"
#include "songs.h"

// ── The layout (canvas pixels, 160 x 120) ──
#define CW 160
#define CH 120
#define LANES 4
#define LANE_W 40
#define TOP_Y 10                       // the top strip (score, best) above
#define HIT_Y 98
#define BAR_Y 106                      // the bottom bar: each lane's button
#define NOTE_W 14
#define NOTE_H 8
#define SPAWN_Y -10.0f
#define HP_TOP 14
#define HP_BOT 96

// ── E-OS's numbers ──
#define WIN_PERFECT_PX 8.0f
#define WIN_GOOD_PX 18.0f
#define WIN_OK_PX 28.0f
#define SCORE_PERFECT 100
#define SCORE_GOOD 50
#define SCORE_OK 20
#define HEALTH_START 80
#define HEALTH_MAX 100
#define HP_PERFECT 3
#define HP_GOOD 1
#define HP_MISS (-6)
#define JUDGE_MS 400
#define FLASH_MS 80
#define COUNT_STEP_MS 800
#define END_PAD_MS 2000
#define MELODY_MUTE_MS 400
#define RESULT_LOCK_MS 600
#define MAX_NOTES 24

static const int LANE_X[LANES] = { 20, 60, 100, 140 };
static const int LANE_KEY[LANES] = { FH1_KEY_GREEN, FH1_KEY_BLUE, FH1_KEY_YELLOW, FH1_KEY_RED };
static const int LANE_PAD[LANES] = { FH1_KEY_LEFT, FH1_KEY_UP, FH1_KEY_DOWN, FH1_KEY_RIGHT };
static const uint32_t LANE_LIGHT[LANES] = { FH1_LIGHT_GREEN, FH1_LIGHT_BLUE, FH1_LIGHT_YELLOW, FH1_LIGHT_RED };
static const uint16_t COL_LANE[LANES] = { LR_RGB(80, 230, 90), LR_RGB(70, 150, 255), LR_RGB(255, 210, 40), LR_RGB(255, 70, 70) };
static const uint16_t COL_GLOW[LANES] = { LR_RGB(170, 255, 170), LR_RGB(160, 200, 255), LR_RGB(255, 230, 140), LR_RGB(255, 160, 160) };
static const uint32_t RGB_LANE[LANES] = { 0x50e65a, 0x4696ff, 0xffd228, 0xff4646 };
#define COL_BG LR_RGB(8, 8, 20)
#define COL_BG_HYPE LR_RGB(16, 8, 34)
#define COL_LINE LR_RGB(30, 30, 60)
#define COL_HIT LR_RGB(255, 255, 255)
#define COL_HIT_GLOW LR_RGB(80, 80, 120)
#define COL_HP_HIGH LR_RGB(60, 220, 60)
#define COL_HP_MID LR_RGB(230, 200, 40)
#define COL_HP_LOW LR_RGB(230, 40, 40)
#define RGB_PERFECT 0xffff50
#define RGB_GOOD 0x50ff50
#define RGB_OK 0xb4b4b4
#define RGB_MISS 0xff2828
#define RGB_GREY 0x787882

enum { G_NONE = -1, G_MISS, G_OK, G_GOOD, G_PERFECT };
enum { ST_MENU, ST_READY, ST_PLAYING, ST_RESULTS, ST_GAMEOVER };

typedef struct { uint8_t lane; float y; uint32_t target; bool active, hit; } note_t;

static struct {
    const song_t *song;
    uint16_t next;
    float travel_ms, ok_ms;
    note_t pool[MAX_NOTES];
    long score;
    int combo, max_combo, health;
    int n_perfect, n_good, n_ok, n_miss;
    int grade, grade_lane;
    uint32_t grade_ms;
    int auto_miss;
} G;

static int s_state = ST_MENU, s_sel, s_count_step = -1, s_end_flags;
static bool s_show_records, s_recorded;
static uint32_t s_song_t, s_last_ms, s_ready_ms, s_result_ms, s_flash_until, s_sfx_until, s_last_draw;
static struct { uint8_t idx; uint32_t loop_start, mute_until; } s_mel;
static float s_shake;
static int s_sx, s_sy;
static uint32_t s_prev_keys;
static lr_t s_lr;
static bool s_redraw = true;
static bool s_auto;                    // playing itself (dev "auto")

static int combo_mult(int c) { return c >= 50 ? 4 : c >= 25 ? 3 : c >= 10 ? 2 : 1; }

// ── The notes (E-OS's NoteManager) ──

static void notes_begin(const song_t *s)
{
    memset(&G, 0, sizeof(G));
    G.song = s;
    G.travel_ms = ((float)HIT_Y - SPAWN_Y) / s->speed * 1000.0f;
    G.ok_ms = WIN_OK_PX / s->speed * 1000.0f;
    G.health = HEALTH_START;
    G.grade = G_NONE;
}

static void apply_miss(int lane, uint32_t now)
{
    G.n_miss++;
    G.combo = 0;
    G.health += HP_MISS;
    if (G.health < 0) G.health = 0;
    G.grade = G_MISS, G.grade_lane = lane, G.grade_ms = now;
}

static bool spawn(const chart_t *c, uint32_t t)
{
    for (int i = 0; i < MAX_NOTES; i++)
        if (!G.pool[i].active) {
            G.pool[i] = (note_t){ .lane = c->lane, .y = HIT_Y - ((float)c->ms - t) * G.song->speed / 1000.0f,
                                  .target = c->ms, .active = true };
            return true;
        }
    return false;                      // the next frame tries again
}

static void notes_update(uint32_t t, uint32_t now)
{
    G.auto_miss = 0;
    for (int i = 0; i < MAX_NOTES; i++) {
        note_t *n = &G.pool[i];
        if (!n->active) continue;
        const float dt = (float)n->target - (float)t;
        n->y = HIT_Y - dt * G.song->speed / 1000.0f;
        if (!n->hit && dt < -G.ok_ms) {                     // went past unpressed
            n->active = false;
            apply_miss(n->lane, now);
            G.auto_miss++;
        } else if (n->y > CH + NOTE_H) n->active = false;
    }
    while (G.next < G.song->n_notes && (float)G.song->notes[G.next].ms - (float)t <= G.travel_ms) {
        const chart_t *c = &G.song->notes[G.next];
        if ((float)c->ms - (float)t < -G.ok_ms) {           // a long frame: past already
            apply_miss(c->lane, now);
            G.auto_miss++;
        } else if (!spawn(c, t)) break;
        G.next++;
    }
}

static bool dead(void) { return G.health <= 0; }

static int notes_press(int lane, uint32_t t, uint32_t now)
{
    if (dead()) return G_NONE;
    int best = -1;
    float best_d = 1e9f;
    for (int i = 0; i < MAX_NOTES; i++) {
        const note_t *n = &G.pool[i];
        if (!n->active || n->hit || n->lane != lane) continue;
        const float d = fabsf((float)n->target - (float)t);
        if (d < best_d) best_d = d, best = i;
    }
    if (best < 0) return G_NONE;                            // nothing in that lane: ignored
    const float px = best_d * G.song->speed / 1000.0f;
    if (px > WIN_OK_PX) {                                   // even the nearest is too far: a miss
        apply_miss(lane, now);
        return G_MISS;
    }
    G.pool[best].hit = true;
    G.pool[best].active = false;
    const int mult = combo_mult(G.combo + 1);
    int g;
    if (px <= WIN_PERFECT_PX) g = G_PERFECT, G.n_perfect++, G.score += (long)SCORE_PERFECT * mult, G.health += HP_PERFECT;
    else if (px <= WIN_GOOD_PX) g = G_GOOD, G.n_good++, G.score += (long)SCORE_GOOD * mult, G.health += HP_GOOD;
    else g = G_OK, G.n_ok++, G.score += SCORE_OK;
    if (G.health > HEALTH_MAX) G.health = HEALTH_MAX;
    if (++G.combo > G.max_combo) G.max_combo = G.combo;
    G.grade = g, G.grade_lane = lane, G.grade_ms = now;
    return g;
}

static bool song_finished(uint32_t t)
{
    if (G.next < G.song->n_notes) return false;
    for (int i = 0; i < MAX_NOTES; i++)
        if (G.pool[i].active) return false;
    return t > G.song->notes[G.song->n_notes - 1].ms + END_PAD_MS;
}

// ── Sound: E-OS's buzzer notes (a square wave), the system's for the menus ──

static void beep(int hz, int ms) { tone_play(hz, ms); }

static void hit_sfx(int hz, int ms, uint32_t now)
{
    beep(hz, ms);
    s_sfx_until = now + ms + 10;
}

// The melody loops in time with the song; a hit's sound goes first, and a miss silences it for a moment.
static void melody_update(uint32_t now)
{
    const song_t *s = G.song;
    const uint32_t start = s_song_t / s->loop_ms * s->loop_ms;
    if (start != s_mel.loop_start) s_mel.loop_start = start, s_mel.idx = 0;
    int latest = -1;
    while (s_mel.idx < s->n_mel && s_mel.loop_start + s->melody[s_mel.idx].ms <= s_song_t) latest = s_mel.idx++;
    if (latest < 0) return;
    const mel_t *n = &s->melody[latest];
    const uint32_t age = s_song_t - (s_mel.loop_start + n->ms);
    if ((int32_t)(now - s_sfx_until) >= 0 && s_song_t >= s_mel.mute_until && age < n->dur) beep(n->hz, n->dur);
}

static void feedback(int g, uint32_t now)
{
    switch (g) {
    case G_PERFECT: hit_sfx(NOTE_G5, 20, now), s_flash_until = now + FLASH_MS; break;
    case G_GOOD: hit_sfx(NOTE_E5, 25, now); break;
    case G_OK: hit_sfx(NOTE_C5, 25, now); break;
    case G_MISS:
        hit_sfx(NOTE_E3, 60, now);
        if (s_shake < 2) s_shake = 2;
        s_mel.mute_until = s_song_t + MELODY_MUTE_MS;
        break;
    }
}

// ── States ──

// The run's score into the user's table, once: at its end, or when it is left (E-OS kept a run left half way).
static void record(void)
{
    if (s_recorded || !G.song) return;
    s_recorded = true;
    s_end_flags = arcade_score((int32_t)G.score);
}

static void start_song(void)
{
    notes_begin(&SONG[s_sel]);
    s_recorded = false;
    memset(&s_mel, 0, sizeof(s_mel));
    s_song_t = 0;
    s_shake = 0, s_sx = s_sy = 0;
    s_flash_until = 0;
    s_sfx_until = s_ready_ms = fh1_millis();
    s_count_step = -1;
    s_state = ST_READY;
}

static void to_menu(void)
{
    s_state = ST_MENU;
    s_shake = 0, s_sx = s_sy = 0;
    fh1_lights_auto();
}

static void song_over(bool won, uint32_t now)
{
    s_auto = false;
    record();
    s_result_ms = now;
    if (won) {
        static const tone_note_t triad[] = { { NOTE_C5, 50 }, { NOTE_E5, 50 }, { NOTE_G5, 40 } };
        tone_melody(triad, 3, 10);
        s_state = ST_RESULTS;
    } else {
        beep(NOTE_E3, 120);
        if (s_shake < 4) s_shake = 4;
        s_state = ST_GAMEOVER;
    }
    fh1_lights_auto();
}

// ── Drawing ──

static void round_rect(int x, int y, int w, int h, uint16_t c, bool fill)
{
    if (fill) {
        lr_fill(&s_lr, x + 1, y, w - 2, h, c);
        lr_vline(&s_lr, x, y + 1, h - 2, c);
        lr_vline(&s_lr, x + w - 1, y + 1, h - 2, c);
    } else {
        lr_hline(&s_lr, x + 1, y, w - 2, c);
        lr_hline(&s_lr, x + 1, y + h - 1, w - 2, c);
        lr_vline(&s_lr, x, y + 1, h - 2, c);
        lr_vline(&s_lr, x + w - 1, y + 1, h - 2, c);
    }
}

static void text(uint16_t *px, int w, int h, int x, int y, const char *s, uint32_t rgb, int scale)
{
    fh1_px_text(px, w, h, x + s_sx * 2, y + s_sy * 2, s, rgb, scale);
}

static int text_w(const char *s, int scale)            // in UTF-8 characters
{
    int n = 0;
    for (; *s; s++)
        if ((*s & 0xC0) != 0x80) n++;
    return n * 8 * scale;
}

static void draw_play(uint16_t *px, int w, int h, uint32_t t, uint32_t held, bool flash, uint32_t now)
{
    lr_clear(&s_lr, G.combo >= 20 ? COL_BG_HYPE : COL_BG);
    for (int i = 1; i < LANES; i++) lr_vline(&s_lr, i * LANE_W, TOP_Y + 2, HIT_Y - TOP_Y - 4, COL_LINE);
    for (int i = 0; i < MAX_NOTES; i++) {
        const note_t *n = &G.pool[i];
        if (!n->active) continue;
        const int y = (int)n->y, x = LANE_X[n->lane] - NOTE_W / 2;
        if (y < -NOTE_H || y > CH + NOTE_H) continue;
        round_rect(x - 1, y - NOTE_H / 2 - 1, NOTE_W + 2, NOTE_H + 2, COL_GLOW[n->lane], false);
        round_rect(x, y - NOTE_H / 2, NOTE_W, NOTE_H, COL_LANE[n->lane], true);
    }
    const bool pulse = (t % G.song->beat_ms) < 90;
    if (flash) lr_fill(&s_lr, 0, HIT_Y - 3, CW, 7, COL_HIT);
    else {
        if (pulse) lr_hline(&s_lr, 0, HIT_Y - 3, CW, COL_HIT_GLOW), lr_hline(&s_lr, 0, HIT_Y + 3, CW, COL_HIT_GLOW);
        lr_fill(&s_lr, 0, HIT_Y - 1, CW, 3, pulse ? COL_HIT : COL_HIT_GLOW);
        lr_hline(&s_lr, 0, HIT_Y, CW, COL_HIT);
    }
    for (int i = 0; i < LANES; i++) {
        if (held & (1u << i)) lr_fill_circle(&s_lr, LANE_X[i], HIT_Y, 5, COL_LANE[i]);
        else lr_circle(&s_lr, LANE_X[i], HIT_Y, 4, COL_LANE[i]);
    }
    lr_fill(&s_lr, 0, BAR_Y, CW, CH - BAR_Y, COL_LINE);
    for (int i = 0; i < LANES; i++) round_rect(LANE_X[i] - 9, BAR_Y + 1, 18, 12, COL_LANE[i], (held & (1u << i)) != 0);
    // health: the left edge, red and blinking when low
    lr_vline(&s_lr, 2, HP_TOP, HP_BOT - HP_TOP, COL_LINE);
    const uint16_t hc = G.health > 60 ? COL_HP_HIGH : G.health >= 30 ? COL_HP_MID : COL_HP_LOW;
    const int fill = G.health * (HP_BOT - HP_TOP) / HEALTH_MAX;
    if (!(G.health < 15 && (now / 200) % 2 == 0) && fill > 0) lr_fill(&s_lr, 0, HP_BOT - fill, 2, fill, hc);

    // the canvas, shaken; around it black
    if (s_sx || s_sy) memset(px, 0, (size_t)w * h * 2);
    lr_show(&s_lr, px, w, h, s_sx * 2, s_sy * 2, 2);

    // the sharp part: the buttons, the score, the combo, the judgement
    for (int i = 0; i < LANES; i++) fh1_px_key(px, w, h, LANE_X[i] * 2 - 5 + s_sx * 2, BAR_Y * 2 + 7 + s_sy * 2, LANE_KEY[i]);
    char b[32];
    snprintf(b, sizeof(b), "%ld", G.score);
    text(px, w, h, 8, 3, b, 0xffffff, 1);
    snprintf(b, sizeof(b), "melhor %ld", (long)arcade_best());
    text(px, w, h, w - 8 - text_w(b, 1), 3, b, RGB_GREY, 1);
    if (G.combo >= 5) {
        static const uint32_t cycle[3] = { RGB_PERFECT, 0x4696ff, 0xffd228 };
        snprintf(b, sizeof(b), "%dx", G.combo);
        text(px, w, h, (w - text_w(b, 3)) / 2, 30, b, G.combo >= 10 ? cycle[(now / 150) % 3] : 0xffffff, 3);
        snprintf(b, sizeof(b), "x%d", combo_mult(G.combo));
        text(px, w, h, (w - text_w(b, 1)) / 2, 58, b, RGB_GREY, 1);
    }
    if (G.grade != G_NONE && now - G.grade_ms <= JUDGE_MS) {
        static const char *const words[] = { "ERROU", "OK", "BOM", "PERFEITO" };
        static const uint32_t cols[] = { RGB_MISS, RGB_OK, RGB_GOOD, RGB_PERFECT };
        const char *wd = words[G.grade];
        int x = LANE_X[G.grade_lane] * 2 - text_w(wd, 2) / 2;
        if (x < 4) x = 4;
        if (x + text_w(wd, 2) > w - 4) x = w - 4 - text_w(wd, 2);
        text(px, w, h, x, 160, wd, cols[G.grade], 2);
    }
}

static void draw_menu(uint16_t *px, int w, int h, uint32_t now)
{
    lr_clear(&s_lr, COL_BG);
    const int wob = (int)((now / 300) % 2);
    for (int i = 0; i < LANES; i++) {
        const int x = i < 2 ? 10 + i * 14 : 126 + (i - 2) * 14;
        round_rect(x, 10 + ((i + wob) % 2) * 8, 10, 6, COL_LANE[i], true);
    }
    for (int i = 0; i < SONGS; i++) {
        const int y = 42 + i * 18;
        if (i == s_sel) round_rect(14, y - 4, 132, 15, COL_LINE, true), round_rect(14, y - 4, 132, 15, COL_LANE[i + 1], false);
        for (int s = 0; s < 3; s++) lr_fill_circle(&s_lr, 118 + s * 8, y + 3, 2, s < SONG[i].stars ? COL_LANE[2] : COL_LINE);
    }
    lr_show(&s_lr, px, w, h, 0, 0, 2);
    fh1_px_text(px, w, h, (w - text_w("RITMO", 4)) / 2, 14, "RITMO", RGB_LANE[1], 4);
    for (int i = 0; i < SONGS; i++)
        fh1_px_text(px, w, h, 40, (42 + i * 18) * 2 - 2, SONG[i].name, i == s_sel ? 0xffffff : RGB_GREY, 2);
    char b[40];
    snprintf(b, sizeof(b), "Seu melhor: %ld", (long)arcade_best());
    fh1_px_text(px, w, h, (w - text_w(b, 1)) / 2, 192, b, RGB_PERFECT, 1);
    const ui_t u = { px, w, h };
    const char *hints = "{UD} música {RED} jogar {BLUE} recordes {YELLOW} sair";
    ui_hints(&u, (w - ui_hints_width(hints)) / 2, 216, hints, 0xffffff);
    if (s_show_records) arcade_records_draw(&u, 0, 0);
}

static void draw(uint16_t *px, int w, int h, uint32_t held, uint32_t now)
{
    const ui_t u = { px, w, h };
    switch (s_state) {
    case ST_MENU: draw_menu(px, w, h, now); break;
    case ST_READY: {
        draw_play(px, w, h, 0, held, false, now);
        static const char *const count[4] = { "3", "2", "1", "JÁ!" };
        const int step = s_count_step < 0 ? 0 : s_count_step > 3 ? 3 : s_count_step;
        fh1_px_text(px, w, h, (w - text_w(count[step], 5)) / 2, 90, count[step],
                    step == 3 ? RGB_GOOD : 0xffffff, 5);
        break;
    }
    case ST_PLAYING:
        draw_play(px, w, h, s_song_t, held, s_flash_until && (int32_t)(s_flash_until - now) > 0, now);
        break;
    case ST_RESULTS:
    case ST_GAMEOVER: {
        draw_play(px, w, h, s_song_t, 0, false, now);
        char l0[32], l1[32], l2[32];
        snprintf(l0, sizeof(l0), "%s", G.song->name);
        snprintf(l1, sizeof(l1), "Perfeitos: %d/%d", G.n_perfect, G.song->n_notes);
        snprintf(l2, sizeof(l2), "Maior combo: %d", G.max_combo);
        const arcade_end_t e = { .title = s_state == ST_RESULTS ? "Música completa!" : "Fim de jogo",
                                 .title_rgb = s_state == ST_RESULTS ? 0x50ff50 : 0xff5050,
                                 .lines = { l0, l1, l2 }, .n = 3, .score = (int32_t)G.score, .flags = s_end_flags };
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
    if (sscanf(line, "song %d", &n) == 1 && n >= 0 && n < SONGS) {
        s_sel = n;
        start_song();
    } else if (sscanf(line, "health %d", &n) == 1) G.health = n;
    else if (!strcmp(line, "auto")) s_auto = true;
    else if (!strcmp(line, "end") && G.song) {
        G.next = G.song->n_notes;
        for (int i = 0; i < MAX_NOTES; i++) G.pool[i].active = false;
        s_song_t = G.song->notes[G.song->n_notes - 1].ms + END_PAD_MS + 1;
    } else if (!strcmp(line, "log"))
        fh1_log("ritmo: score %ld combo %d/%d health %d perfect %d good %d ok %d miss %d", G.score, G.combo,
                G.max_combo, G.health, G.n_perfect, G.n_good, G.n_ok, G.n_miss);
    else fh1_log("ritmo: not understood: %s", line);
}

// ── The frame ──

static int frame(uint16_t *px, int w, int h, uint32_t dt, void *user)
{
    (void)dt, (void)user;
    const uint32_t now = fh1_millis();
    char cmd[48];
    while (fh1_dev_command(cmd, sizeof(cmd))) dev(cmd), s_redraw = true;
    uint32_t keys = 0;
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) keys |= 1u << k;
    const uint32_t edge = keys & ~s_prev_keys;
    s_prev_keys = keys;
    uint32_t held = 0, press = 0;                          // by lane
    for (int i = 0; i < LANES; i++) {
        if (keys & (1u << LANE_KEY[i] | 1u << LANE_PAD[i])) held |= 1u << i;
        if (edge & (1u << LANE_KEY[i] | 1u << LANE_PAD[i])) press |= 1u << i;
    }
    const int before = s_state;

    if (arcade_paused()) {
        for (int k = 0; k <= FH1_KEY_R1; k++) {
            if (!(edge & (1u << k))) continue;
            const int r = arcade_pause_key(k);
            if (r == ARCADE_RESUME) s_last_ms = now;
            else if (r == ARCADE_RESTART) record(), start_song();
            else if (r == ARCADE_EXIT) record(), to_menu();
        }
        if (edge) s_redraw = true;
    } else switch (s_state) {
    case ST_MENU:
        if (s_show_records) {
            if (edge) s_show_records = false, arcade_sound(FH1_SND_BACK);
        } else if (edge & (1u << FH1_KEY_UP)) s_sel = (s_sel + SONGS - 1) % SONGS, arcade_sound(FH1_SND_MOVE);
        else if (edge & (1u << FH1_KEY_DOWN)) s_sel = (s_sel + 1) % SONGS, arcade_sound(FH1_SND_MOVE);
        else if (edge & (1u << FH1_KEY_RED | 1u << FH1_KEY_START)) arcade_sound(FH1_SND_START), start_song();
        else if (edge & (1u << FH1_KEY_BLUE)) s_show_records = true, arcade_sound(FH1_SND_OPEN);
        else if (edge & (1u << FH1_KEY_YELLOW)) {
            arcade_sound(FH1_SND_EXIT);
            return FH1_FRAME_END;
        }
        if (edge) s_redraw = true;
        break;
    case ST_READY: {
        const int step = (int)((now - s_ready_ms) / COUNT_STEP_MS);
        if (step != s_count_step && step <= 3) {
            beep(step < 3 ? NOTE_C4 : NOTE_E5, step < 3 ? 60 : 50);
            s_count_step = step;
            s_redraw = true;
        }
        if (step > 3) s_state = ST_PLAYING, s_song_t = 0, s_last_ms = now;
        if (edge & (1u << FH1_KEY_START)) arcade_pause_open(), s_redraw = true;
        break;
    }
    case ST_PLAYING:
        s_song_t += now - s_last_ms;
        s_last_ms = now;
        if (edge & (1u << FH1_KEY_START)) {
            arcade_pause_open();
            s_redraw = true;
            break;
        }
        notes_update(s_song_t, now);
        if (G.auto_miss) feedback(G_MISS, now);
        if (s_auto)                                        // each note as it reaches the line
            for (int i = 0; i < MAX_NOTES; i++)
                if (G.pool[i].active && !G.pool[i].hit && (int32_t)(s_song_t - G.pool[i].target) >= -5)
                    press |= 1u << G.pool[i].lane, held |= 1u << G.pool[i].lane;
        for (int i = 0; i < LANES && !dead(); i++) {
            if (!(press & (1u << i))) continue;
            const int g = notes_press(i, s_song_t, now);
            if (g != G_NONE) feedback(g, now);
            if (g > G_MISS) fh1_lights_blink(LANE_LIGHT[i], 1, 90, 10);
        }
        melody_update(now);
        if (dead()) song_over(false, now);
        else if (song_finished(s_song_t)) song_over(true, now);
        break;
    case ST_RESULTS:
    case ST_GAMEOVER:
        if (now - s_result_ms > RESULT_LOCK_MS) {
            for (int k = 0; k <= FH1_KEY_R1; k++) {
                if (!(edge & (1u << k))) continue;
                const int r = arcade_end_key(k);
                if (r == ARCADE_RESTART) start_song();
                else if (r == ARCADE_EXIT) to_menu();
            }
        }
        break;
    }

    // the shake fades (each 16 ms, as E-OS's per frame)
    static uint32_t shake_t;
    if (s_shake >= 0.2f && now - shake_t >= 16) {
        shake_t = now;
        const int m = (int)s_shake;
        s_sx = m ? rand() % (2 * m + 1) - m : 0, s_sy = m ? rand() % (2 * m + 1) - m : 0;
        s_shake *= 0.85f;
    } else if (s_shake < 0.2f) s_shake = 0, s_sx = s_sy = 0;

    // drawn about 30 times a second (input every frame), or at once when something changed
    const bool moving = s_state == ST_PLAYING || s_state == ST_READY || s_state == ST_MENU || s_shake > 0;
    if (s_redraw || s_state != before || (moving && now - s_last_draw >= 33) || now - s_last_draw >= 100) {
        draw(px, w, h, held, now);
        s_last_draw = now;
        s_redraw = false;
        return FH1_FRAME_SHOW;
    }
    return FH1_FRAME_SAME;
}

static void closed(void *user)
{
    (void)user;
    if (s_state != ST_MENU) record();
    tone_free();
    lr_free(&s_lr);
    fh1_lights_auto();
    fh1_app_exit();
}

int app_main(int argc, char *argv[])
{
    (void)argc, (void)argv;
    if (!lr_init(&s_lr, CW, CH)) {
        fh1_ui_message("Ritmo", "Sem memória.");
        return 0;
    }
    arcade_init();
    tone_set(TONE_SQUARE, 90);
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) s_prev_keys |= 1u << k;
    if (!fh1_screen_open(10, frame, closed, NULL)) {
        lr_free(&s_lr);
        fh1_ui_message("Ritmo", "Não foi possível usar a tela.");
    }
    return 0;
}

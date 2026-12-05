// What arcade games share (arcade.h).
#include <stdio.h>
#include <string.h>
#include "fh1_sdk.h"
#include "arcade.h"

typedef struct {
    uint32_t magic;
    int32_t n;
    int32_t score[ARCADE_RECORDS];
} table_t;
#define MAGIC 0x41524331u                // "ARC1"

static table_t s_table;
static char s_who[32];                   // whose table it is ("" nobody)
static ui_menu_t s_pause;
static bool s_paused;
static int s_kind;                       // ARCADE_POINTS or ARCADE_TIME

void arcade_kind(int kind) { s_kind = kind; }

void arcade_format(int32_t v, char *out, int n)
{
    if (s_kind != ARCADE_TIME) snprintf(out, n, "%ld", (long)v);
    else snprintf(out, n, "%ld:%02ld.%02ld", (long)(v / 60000), (long)(v / 1000 % 60), (long)(v % 1000 / 10));
}

static bool better(int32_t a, int32_t b) { return s_kind == ARCADE_TIME ? a < b : a > b; }

void arcade_sound(int what) { fh1_sound(what); }

static void menu_sound(int what)
{
    static const int map[] = { FH1_SND_MOVE, FH1_SND_SELECT, FH1_SND_BACK, FH1_SND_ERROR };
    if (what >= 0 && what < 4) fh1_sound(map[what]);
}

// Player 1's user's table, read again when the user changed.
static void table_sync(void)
{
    char who[32] = "";
    if (!fh1_user(0, who, sizeof(who))) who[0] = 0;
    if (s_table.magic == MAGIC && !strcmp(who, s_who)) return;
    snprintf(s_who, sizeof(s_who), "%s", who);
    if (fh1_state_load("arcade", &s_table, sizeof(s_table)) != (int)sizeof(s_table) || s_table.magic != MAGIC ||
        s_table.n < 0 || s_table.n > ARCADE_RECORDS)
        s_table = (table_t){ .magic = MAGIC };
}

void arcade_init(void)
{
    ui_sound = menu_sound;
    s_table.magic = 0;
    table_sync();
}

int arcade_score(int32_t score)
{
    table_sync();
    if (score <= 0) return 0;
    int at = s_table.n;
    while (at > 0 && better(score, s_table.score[at - 1])) at--;
    if (at >= ARCADE_RECORDS) return 0;
    const int n = s_table.n < ARCADE_RECORDS ? s_table.n + 1 : ARCADE_RECORDS;
    memmove(&s_table.score[at + 1], &s_table.score[at], (size_t)(n - 1 - at) * sizeof(int32_t));
    s_table.score[at] = score;
    s_table.n = n;
    fh1_state_save("arcade", &s_table, sizeof(s_table));
    return ARCADE_RECORD | (at == 0 ? ARCADE_BEST : 0);
}

int32_t arcade_best(void)
{
    table_sync();
    return s_table.n ? s_table.score[0] : 0;
}

int arcade_records(int32_t out[ARCADE_RECORDS])
{
    table_sync();
    memcpy(out, s_table.score, sizeof(s_table.score));
    return s_table.n;
}

void arcade_pause_open(void)
{
    s_pause = (ui_menu_t){ .title = "Pausa", .items = { "Continuar", "Recomeçar", "Sair" }, .n = 3 };
    s_paused = true;
    fh1_sound(FH1_SND_PAUSE);
}

bool arcade_paused(void) { return s_paused; }

int arcade_pause_key(int key)
{
    if (!s_paused) return ARCADE_NONE;
    if (key == FH1_KEY_START) {
        s_paused = false;
        fh1_sound(FH1_SND_RESUME);
        return ARCADE_RESUME;
    }
    const int r = ui_menu_key(&s_pause, key);
    if (r == UI_NONE) return ARCADE_NONE;
    s_paused = false;
    if (r == UI_BACK || r == 0) {
        fh1_sound(FH1_SND_RESUME);
        return ARCADE_RESUME;
    }
    if (r == 2) fh1_sound(FH1_SND_EXIT);
    return r == 1 ? ARCADE_RESTART : ARCADE_EXIT;
}

void arcade_dim(const ui_t *u)
{
    for (int i = 0; i < u->w * u->h; i++) u->px[i] = (u->px[i] >> 1) & 0x7BEF;
}

void arcade_pause_draw(const ui_t *u, uint32_t now_ms)
{
    if (!s_paused) return;
    arcade_dim(u);
    int bw, bh;
    ui_menu_size(&s_pause, &bw, &bh);
    ui_menu_draw(u, &s_pause, (u->w - bw) / 2, (u->h - bh) / 2, now_ms);
    const char *hints = "{RED} escolher {S} continuar";
    ui_hints(u, (u->w - ui_hints_width(hints)) / 2, (u->h + bh) / 2 + 8, hints, 0xffffff);
}

static int text_w(const char *s)
{
    int n = 0;
    for (; *s; s++)
        if ((*s & 0xC0) != 0x80) n++;
    return n * 8;
}

void arcade_end_draw(const ui_t *u, const arcade_end_t *e, uint32_t now_ms)
{
    arcade_dim(u);
    char score[48], best[48], v[24];
    arcade_format(e->score, v, sizeof(v));
    snprintf(score, sizeof(score), "%s: %s", e->score_label ? e->score_label : s_kind == ARCADE_TIME ? "Tempo" : "Pontos", v);
    arcade_format(arcade_best(), v, sizeof(v));
    snprintf(best, sizeof(best), "Seu melhor: %s", arcade_best() ? v : "-");
    const char *mark = e->flags & ARCADE_BEST ? "Seu novo recorde!" : e->flags & ARCADE_RECORD ? "Entrou nos seus recordes" : NULL;
    int bw = text_w(e->title) * 2 + 32;
    for (int i = 0; i < e->n; i++)
        if (text_w(e->lines[i]) + 32 > bw) bw = text_w(e->lines[i]) + 32;
    if (text_w(score) + 32 > bw) bw = text_w(score) + 32;
    if (mark && text_w(mark) + 32 > bw) bw = text_w(mark) + 32;
    if (bw > u->w - 8) bw = u->w - 8;
    const int bh = 30 + e->n * 12 + 12 + 24 + (mark ? 12 : 0) + 8;
    const int x = (u->w - bw) / 2, y = (u->h - bh) / 2 - 8;
    ui_box(u, x, y, bw, bh);
    const int k = text_w(e->title) * 2 + 32 <= bw ? 2 : 1;
    fh1_px_text(u->px, u->w, u->h, x + (bw - text_w(e->title) * k) / 2, y + 8, e->title, e->title_rgb, k);
    int ty = y + 30;
    for (int i = 0; i < e->n; i++, ty += 12) ui_text(u, x + (bw - text_w(e->lines[i])) / 2, ty, e->lines[i], 0xd8dcf0);
    ty += 6;
    ui_text(u, x + (bw - text_w(score)) / 2, ty, score, 0xffffff);
    ty += 12;
    if (mark) {
        ui_text_wave(u, x + (bw - text_w(mark)) / 2, ty, mark, 0xffd23f, now_ms);
        ty += 12;
    }
    ui_text(u, x + (bw - text_w(best)) / 2, ty, best, 0x9fd8ff);
    const char *hints = "{RED} de novo {YELLOW} sair";
    ui_hints(u, (u->w - ui_hints_width(hints)) / 2, y + bh + 6, hints, 0xffffff);
}

int arcade_end_key(int key)
{
    if (key == FH1_KEY_RED || key == FH1_KEY_START) {
        fh1_sound(FH1_SND_START);
        return ARCADE_RESTART;
    }
    if (key == FH1_KEY_YELLOW) {
        fh1_sound(FH1_SND_EXIT);
        return ARCADE_EXIT;
    }
    return ARCADE_NONE;
}

void arcade_records_draw(const ui_t *u, int x, int y)
{
    int32_t sc[ARCADE_RECORDS];
    const int n = arcade_records(sc);
    char who[32] = "";
    if (!fh1_user(0, who, sizeof(who))) snprintf(who, sizeof(who), "Recordes");
    const int bw = 150, bh = 24 + (n ? n : 1) * 11 + 6;
    if (!x && !y) x = (u->w - bw) / 2, y = (u->h - bh) / 2;
    ui_box(u, x, y, bw, bh);
    ui_text(u, x + (bw - text_w(who)) / 2, y + 7, who, 0xffd23f);
    if (!n) ui_text(u, x + (bw - text_w("nenhum ainda")) / 2, y + 24, "nenhum ainda", 0x9098b0);
    for (int i = 0; i < n; i++) {
        char l[24];
        snprintf(l, sizeof(l), "%d.", i + 1);
        ui_text(u, x + 12, y + 24 + i * 11, l, 0x9098b0);
        arcade_format(sc[i], l, sizeof(l));
        ui_text(u, x + bw - 12 - text_w(l), y + 24 + i * 11, l, i == 0 ? 0xffd23f : 0xffffff);
    }
}

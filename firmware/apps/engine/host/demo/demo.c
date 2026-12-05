// The engine's features on the PC (host.c): Mode 7 from a few cameras, wireframe meshes, the low-resolution canvas,
// the arcade screens and tones. Not a package: make -C engine/host/demo && engine/host/demo/run.sh.
//
// Script commands (host_command): scene mode7|w3d|lowres|pause|end|records, cam X Y ANGLE HEIGHT, score N.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fh1_sdk.h"
#include "arcade.h"
#include "lowres.h"
#include "mode7.h"
#include "tone.h"
#include "ui.h"
#include "w3d.h"

enum { S_MODE7, S_W3D, S_LOWRES, S_PAUSE, S_END, S_RECORDS };
static int s_scene;
static m7_cam_t s_cam = { .x = 32, .y = 96, .angle = 0, .height = 12, .focal = 160, .horizon = 90, .far = 220,
                          .fog_from = 120, .fog = LR_RGB(150, 190, 230) };
static uint8_t s_cells[128 * 128];
static const uint16_t s_pal[] = { LR_RGB(60, 140, 60), LR_RGB(50, 120, 50), LR_RGB(90, 90, 100), LR_RGB(240, 240, 240),
                                  LR_RGB(220, 50, 40), LR_RGB(40, 90, 200) };
static uint16_t s_tree[16 * 24];
static lr_t s_lr;
static int32_t s_score;
static int s_flags;
static uint32_t s_now;

// A ring road on grass (checks), its kerbs red and white, a lake.
static void make_map(void)
{
    for (int y = 0; y < 128; y++)
        for (int x = 0; x < 128; x++) {
            const float d = sqrtf((x - 64.0f) * (x - 64.0f) + (y - 64.0f) * (y - 64.0f));
            uint8_t c = ((x / 4) + (y / 4)) & 1;
            if (d > 28 && d < 38) c = 2;
            if ((d > 27 && d <= 28) || (d >= 38 && d < 39)) c = ((int)(atan2f(y - 64.0f, x - 64.0f) * 12) & 1) ? 3 : 4;
            if (d < 12) c = 5;
            s_cells[y * 128 + x] = c;
        }
    for (int y = 0; y < 24; y++)
        for (int x = 0; x < 16; x++) {
            const int dx = x - 8;
            uint16_t c = 0xF81F;                              // key
            if (y >= 18 && dx >= -1 && dx <= 1) c = LR_RGB(110, 70, 30);
            else if (y < 18 && abs(dx) <= y / 2 + 1) c = LR_RGB(30, 110 + (y & 3) * 10, 40);
            s_tree[y * 16 + x] = c;
        }
}

static void stripes(uint16_t *pal, int n, int row, float depth, void *user)
{
    (void)n, (void)row, (void)user;
    if (((int)(depth * 0.25f)) & 1) pal[2] = LR_RGB(100, 100, 110);
}

static void line_lr(void *t, int x0, int y0, int x1, int y1, uint16_t c) { lr_line(t, x0, y0, x1, y1, c); }

static const float CUBE_V[8][3] = { { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 },
                                    { -1, -1, 1 },  { 1, -1, 1 },  { 1, 1, 1 },  { -1, 1, 1 } };
static const uint8_t CUBE_E[12][2] = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 },
                                       { 6, 7 }, { 7, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
static const float PYR_V[5][3] = { { 0, -1.5f, 0 }, { -1, 1, -1 }, { 1, 1, -1 }, { 1, 1, 1 }, { -1, 1, 1 } };
static const uint8_t PYR_E[8][2] = { { 0, 1 }, { 0, 2 }, { 0, 3 }, { 0, 4 }, { 1, 2 }, { 2, 3 }, { 3, 4 }, { 4, 1 } };

static void draw(uint16_t *px, int w, int h)
{
    const ui_t u = { px, w, h };
    switch (s_scene) {
    case S_MODE7: {
        const m7_map_t m = { .cells = s_cells, .w = 128, .h = 128, .cell = 4, .wrap = false, .outside = 0,
                             .palette = s_pal, .colours = 6 };
        m7_sky(px, w, h, 0, 0, w, &s_cam, LR_RGB(60, 110, 220), LR_RGB(160, 200, 240), LR_RGB(70, 95, 130), 18);
        m7_floor(px, w, h, 0, 0, w, h, &s_cam, &m, stripes, NULL);
        static const float trees[][2] = { { 300, 256 }, { 280, 200 }, { 330, 300 }, { 200, 120 }, { 400, 380 }, { 150, 400 } };
        int order[6] = { 0, 1, 2, 3, 4, 5 };
        float dist[6];
        for (int i = 0; i < 6; i++) {
            const float dx = trees[i][0] - s_cam.x, dy = trees[i][1] - s_cam.y;
            dist[i] = dx * dx + dy * dy;
        }
        for (int i = 0; i < 6; i++)                           // far first
            for (int j = i + 1; j < 6; j++)
                if (dist[order[j]] > dist[order[i]]) { int t = order[i]; order[i] = order[j]; order[j] = t; }
        for (int i = 0; i < 6; i++)
            m7_sprite(px, w, h, 0, 0, w, h, &s_cam, trees[order[i]][0], trees[order[i]][1], 24, s_tree, 16, 24, 0xF81F);
        char l[64];
        snprintf(l, sizeof(l), "x %d y %d a %d h %d", (int)s_cam.x, (int)s_cam.y, (int)(s_cam.angle * 57.3f), (int)s_cam.height);
        fh1_px_text(px, w, h, 4, 4, l, 0xffffff, 1);
        break;
    }
    case S_W3D: {
        lr_clear(&s_lr, LR_RGB(4, 6, 16));
        for (int i = 0; i < 60; i++) lr_pixel(&s_lr, (i * 37) % 160, (i * 53) % 120, LR_RGB(200, 200, 230));
        const w3_cam_t c = { .pos = w3(0, 0, 0), .yaw = s_now * 0.0004f, .pitch = 0.1f, .focal = 110, .near = 0.5f, .cx = 80, .cy = 60 };
        const w3_mesh_t cube = { CUBE_V, 8, CUBE_E, 12 }, pyr = { PYR_V, 5, PYR_E, 8 };
        w3_mesh(&c, &cube, w3(0, 0, 8), s_now * 0.002f, 1.2f, LR_RGB(80, 255, 120), line_lr, &s_lr);
        w3_mesh(&c, &pyr, w3(-4, 0.5f, 12), s_now * 0.003f, 1.0f, LR_RGB(255, 200, 60), line_lr, &s_lr);
        w3_mesh(&c, &cube, w3(5, -1, 14), -s_now * 0.001f, 0.8f, LR_RGB(120, 160, 255), line_lr, &s_lr);
        w3_line(&c, w3(-20, 2, 1), w3(20, 2, 40), LR_RGB(255, 80, 80), line_lr, &s_lr);   // crosses the near plane
        lr_show(&s_lr, px, w, h, 0, 0, 2);
        break;
    }
    case S_LOWRES:
        lr_clear(&s_lr, LR_RGB(20, 24, 40));
        lr_fill(&s_lr, 4, 4, 40, 20, LR_RGB(220, 60, 60));
        lr_rect(&s_lr, 50, 4, 40, 20, LR_RGB(240, 240, 240));
        lr_fill_circle(&s_lr, 120, 16, 12, LR_RGB(60, 200, 90));
        lr_circle(&s_lr, 145, 16, 10, LR_RGB(250, 210, 60));
        lr_fill_tri(&s_lr, 10, 100, 40, 40, 70, 110, LR_RGB(80, 140, 250));
        lr_tri(&s_lr, 80, 100, 110, 45, 140, 110, LR_RGB(250, 120, 200));
        for (int i = 0; i < 16; i++) lr_line(&s_lr, 0, 30 + i * 2, 159, 119 - i * 5, LR_RGB(100 + i * 9, 100, 200));
        lr_text(&s_lr, 4, 112, "SCORE 0123456789 ABCXYZ:+-!?", LR_RGB(255, 255, 255), 1);
        lr_text(&s_lr, 50, 60, "E-OS", LR_RGB(255, 230, 0), 3);
        lr_show(&s_lr, px, w, h, 0, 0, 2);
        fh1_px_text(px, w, h, 200, 200, "sharp text", 0xffffff, 1);
        break;
    case S_PAUSE:
    case S_END:
    case S_RECORDS:
        lr_clear(&s_lr, LR_RGB(30, 60, 90));
        for (int i = 0; i < 20; i++) lr_fill_circle(&s_lr, (i * 41) % 160, (i * 29) % 120, 6, LR_RGB(200, 120, 60));
        lr_show(&s_lr, px, w, h, 0, 0, 2);
        if (s_scene == S_PAUSE) arcade_pause_draw(&u, s_now);
        else if (s_scene == S_END) {
            const arcade_end_t e = { .title = "Fim de jogo", .title_rgb = 0xff5a50, .lines = { "Onda 7", "Abatidos: 42" },
                                     .n = 2, .score = s_score, .flags = s_flags };
            arcade_end_draw(&u, &e, s_now);
        } else arcade_records_draw(&u, 0, 0);
        break;
    }
}

static int frame(uint16_t *px, int w, int h, uint32_t dt, void *user)
{
    (void)user;
    s_now += dt;
    static uint32_t prev;
    uint32_t keys = 0;
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (fh1_input_is_down(k)) keys |= 1u << k;
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if ((keys & ~prev) & (1u << k)) {
            if (arcade_paused()) printf("pause: %d\n", arcade_pause_key(k));
            else if (s_scene == S_END) printf("end: %d\n", arcade_end_key(k));
        }
    prev = keys;
    draw(px, w, h);
    return FH1_FRAME_SHOW;
}

static void closed(void *user)
{
    (void)user;
    tone_free();
    lr_free(&s_lr);
}

bool host_command(const char *line)
{
    char a[32];
    float x, y, an, hg;
    int n;
    if (sscanf(line, "scene %31s", a) == 1) {
        static const char *names[] = { "mode7", "w3d", "lowres", "pause", "end", "records" };
        for (int i = 0; i < 6; i++)
            if (!strcmp(a, names[i])) s_scene = i;
        if (s_scene == S_PAUSE && !arcade_paused()) arcade_pause_open();
        return true;
    }
    if (sscanf(line, "cam %f %f %f %f", &x, &y, &an, &hg) == 4) {
        s_cam.x = x, s_cam.y = y, s_cam.angle = an / 57.2958f, s_cam.height = hg;
        return true;
    }
    if (sscanf(line, "score %d", &n) == 1) {
        s_score = n;
        s_flags = arcade_score(n);
        printf("score %d: flags %d, best %d\n", n, s_flags, (int)arcade_best());
        return true;
    }
    int ms;
    if (sscanf(line, "tone %d %d", &n, &ms) == 2) return tone_play(n, ms) >= 0;
    if (!strcmp(line, "melody")) {
        static const tone_note_t m[] = { { 523, 120 }, { 659, 120 }, { 784, 120 }, { 0, 60 }, { 1047, 300 } };
        tone_set(TONE_PULSE, 120);
        return tone_melody(m, 5, 20) >= 0;
    }
    return false;
}

int app_main(int argc, char *argv[])
{
    (void)argc, (void)argv;
    make_map();
    if (!lr_init(&s_lr, 160, 120)) return 1;
    arcade_init();
    fh1_screen_open(33, frame, closed, NULL);
    return 0;
}

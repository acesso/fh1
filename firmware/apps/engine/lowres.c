// A small canvas for games drawn at a low resolution (lowres.h).
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "lowres.h"

#ifdef PC_HOST
#define lr_alloc(n) malloc(n)
#define lr_release(p) free(p)
#else
#include "esp_heap_caps.h"
#define lr_alloc(n) heap_caps_malloc((n), MALLOC_CAP_SPIRAM)
#define lr_release(p) heap_caps_free(p)
#endif

bool lr_init(lr_t *c, int w, int h)
{
    *c = (lr_t){ .w = w, .h = h, .cx1 = w, .cy1 = h };
    c->px = lr_alloc((size_t)w * h * sizeof(uint16_t));
    if (c->px) memset(c->px, 0, (size_t)w * h * sizeof(uint16_t));
    return c->px != NULL;
}

void lr_free(lr_t *c)
{
    lr_release(c->px);
    c->px = NULL;
}

void lr_clip(lr_t *c, int x, int y, int w, int h)
{
    c->cx0 = x < 0 ? 0 : x, c->cy0 = y < 0 ? 0 : y;
    c->cx1 = x + w > c->w ? c->w : x + w, c->cy1 = y + h > c->h ? c->h : y + h;
}

void lr_clear(lr_t *c, uint16_t col)
{
    for (int i = 0; i < c->w * c->h; i++) c->px[i] = col;
}

void lr_pixel(lr_t *c, int x, int y, uint16_t col)
{
    if (x >= c->cx0 && x < c->cx1 && y >= c->cy0 && y < c->cy1) c->px[y * c->w + x] = col;
}

uint16_t lr_get(const lr_t *c, int x, int y) { return x >= 0 && x < c->w && y >= 0 && y < c->h ? c->px[y * c->w + x] : 0; }

void lr_hline(lr_t *c, int x, int y, int w, uint16_t col)
{
    if (y < c->cy0 || y >= c->cy1) return;
    int x1 = x + w;
    if (x < c->cx0) x = c->cx0;
    if (x1 > c->cx1) x1 = c->cx1;
    for (uint16_t *p = c->px + y * c->w + x; x < x1; x++) *p++ = col;
}

void lr_vline(lr_t *c, int x, int y, int h, uint16_t col)
{
    if (x < c->cx0 || x >= c->cx1) return;
    int y1 = y + h;
    if (y < c->cy0) y = c->cy0;
    if (y1 > c->cy1) y1 = c->cy1;
    for (; y < y1; y++) c->px[y * c->w + x] = col;
}

void lr_rect(lr_t *c, int x, int y, int w, int h, uint16_t col)
{
    if (w <= 0 || h <= 0) return;
    lr_hline(c, x, y, w, col);
    lr_hline(c, x, y + h - 1, w, col);
    lr_vline(c, x, y, h, col);
    lr_vline(c, x + w - 1, y, h, col);
}

void lr_fill(lr_t *c, int x, int y, int w, int h, uint16_t col)
{
    for (int j = 0; j < h; j++) lr_hline(c, x, y + j, w, col);
}

// The part of a line within the clip (Liang-Barsky): its ends moved onto the clip's edges; false when none is.
static bool clip_line(const lr_t *c, int *x0, int *y0, int *x1, int *y1)
{
    const float dx = (float)(*x1 - *x0), dy = (float)(*y1 - *y0);
    const float p[4] = { -dx, dx, -dy, dy };
    const float q[4] = { (float)(*x0 - c->cx0), (float)(c->cx1 - 1 - *x0), (float)(*y0 - c->cy0), (float)(c->cy1 - 1 - *y0) };
    float t0 = 0, t1 = 1;
    for (int i = 0; i < 4; i++) {
        if (p[i] == 0) {
            if (q[i] < 0) return false;
            continue;
        }
        const float r = q[i] / p[i];
        if (p[i] < 0) {
            if (r > t1) return false;
            if (r > t0) t0 = r;
        } else {
            if (r < t0) return false;
            if (r < t1) t1 = r;
        }
    }
    const int ax = *x0, ay = *y0;
    if (t1 < 1) *x1 = ax + (int)floorf(dx * t1 + 0.5f), *y1 = ay + (int)floorf(dy * t1 + 0.5f);
    if (t0 > 0) *x0 = ax + (int)floorf(dx * t0 + 0.5f), *y0 = ay + (int)floorf(dy * t0 + 0.5f);
    return true;
}

void lr_line(lr_t *c, int x0, int y0, int x1, int y1, uint16_t col)
{
    if (!clip_line(c, &x0, &y0, &x1, &y1)) return;   // a line from far off the canvas: only its part on it is walked
    const int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int guard = 0; guard < 4096; guard++) {
        lr_pixel(c, x0, y0, col);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) err += dy, x0 += sx;
        if (e2 <= dx) err += dx, y0 += sy;
    }
}

void lr_circle(lr_t *c, int cx, int cy, int r, uint16_t col)
{
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        lr_pixel(c, cx + x, cy + y, col), lr_pixel(c, cx - x, cy + y, col);
        lr_pixel(c, cx + x, cy - y, col), lr_pixel(c, cx - x, cy - y, col);
        lr_pixel(c, cx + y, cy + x, col), lr_pixel(c, cx - y, cy + x, col);
        lr_pixel(c, cx + y, cy - x, col), lr_pixel(c, cx - y, cy - x, col);
        y++;
        if (err < 0) err += 2 * y + 1;
        else x--, err += 2 * (y - x) + 1;
    }
}

void lr_fill_circle(lr_t *c, int cx, int cy, int r, uint16_t col)
{
    for (int y = -r; y <= r; y++) {
        int x = 0;
        while ((x + 1) * (x + 1) + y * y <= r * r + r) x++;
        lr_hline(c, cx - x, cy + y, 2 * x + 1, col);
    }
}

void lr_tri(lr_t *c, int x0, int y0, int x1, int y1, int x2, int y2, uint16_t col)
{
    lr_line(c, x0, y0, x1, y1, col);
    lr_line(c, x1, y1, x2, y2, col);
    lr_line(c, x2, y2, x0, y0, col);
}

void lr_fill_tri(lr_t *c, int x0, int y0, int x1, int y1, int x2, int y2, uint16_t col)
{
    // sorted by y; each row between the long edge and the two short ones
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y1 > y2) { int t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y2 == y0) {
        int a = x0 < x1 ? x0 : x1, b = x0 > x1 ? x0 : x1;
        if (x2 < a) a = x2;
        if (x2 > b) b = x2;
        lr_hline(c, a, y0, b - a + 1, col);
        return;
    }
    for (int y = y0; y <= y2; y++) {
        const int xa = x0 + (x2 - x0) * (y - y0) / (y2 - y0);
        int xb;
        if (y < y1) xb = x0 + (x1 - x0) * (y - y0) / (y1 - y0);
        else xb = y2 == y1 ? x1 : x1 + (x2 - x1) * (y - y1) / (y2 - y1);
        if (xa < xb) lr_hline(c, xa, y, xb - xa + 1, col);
        else lr_hline(c, xb, y, xa - xb + 1, col);
    }
}

void lr_dim(lr_t *c)
{
    for (int i = 0; i < c->w * c->h; i++) c->px[i] = (c->px[i] >> 1) & 0x7BEF;
}

// The 3 x 5 font: each glyph five rows of three bits (the top bit the left column).
static const uint8_t *glyph(char ch)
{
    static const uint8_t digits[10][5] = {
        { 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 }, { 7, 1, 7, 1, 7 }, { 5, 5, 7, 1, 1 },
        { 7, 4, 7, 1, 7 }, { 7, 4, 7, 5, 7 }, { 7, 1, 1, 2, 2 }, { 7, 5, 7, 5, 7 }, { 7, 5, 7, 1, 7 },
    };
    static const uint8_t letters[26][5] = {
        { 2, 5, 7, 5, 5 }, { 6, 5, 6, 5, 6 }, { 3, 4, 4, 4, 3 }, { 6, 5, 5, 5, 6 }, { 7, 4, 6, 4, 7 },
        { 7, 4, 6, 4, 4 }, { 3, 4, 5, 5, 3 }, { 5, 5, 7, 5, 5 }, { 7, 2, 2, 2, 7 }, { 1, 1, 1, 5, 2 },
        { 5, 5, 6, 5, 5 }, { 4, 4, 4, 4, 7 }, { 5, 7, 7, 5, 5 }, { 6, 5, 5, 5, 5 }, { 2, 5, 5, 5, 2 },
        { 6, 5, 6, 4, 4 }, { 2, 5, 5, 6, 3 }, { 6, 5, 6, 5, 5 }, { 3, 4, 2, 1, 6 }, { 7, 2, 2, 2, 2 },
        { 5, 5, 5, 5, 7 }, { 5, 5, 5, 5, 2 }, { 5, 5, 7, 7, 5 }, { 5, 5, 2, 5, 5 }, { 5, 5, 2, 2, 2 },
        { 7, 1, 2, 4, 7 },
    };
    static const struct { char c; uint8_t g[5]; } signs[] = {
        { ':', { 0, 2, 0, 2, 0 } }, { '.', { 0, 0, 0, 0, 2 } }, { '-', { 0, 0, 7, 0, 0 } }, { '+', { 0, 2, 7, 2, 0 } },
        { '/', { 1, 1, 2, 4, 4 } }, { '!', { 2, 2, 2, 0, 2 } }, { '?', { 6, 1, 2, 0, 2 } }, { '%', { 5, 1, 2, 4, 5 } },
        { '<', { 1, 2, 4, 2, 1 } }, { '>', { 4, 2, 1, 2, 4 } }, { '=', { 0, 7, 0, 7, 0 } },
        { '(', { 1, 2, 2, 2, 1 } }, { ')', { 4, 2, 2, 2, 4 } }, { '\'', { 2, 2, 0, 0, 0 } }, { ',', { 0, 0, 0, 2, 4 } },
        { '#', { 5, 7, 5, 7, 5 } }, { '*', { 5, 2, 7, 2, 5 } }, { '_', { 0, 0, 0, 0, 7 } },
    };
    static const uint8_t blank[5] = { 0 };
    if (ch >= '0' && ch <= '9') return digits[ch - '0'];
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch >= 'A' && ch <= 'Z') return letters[ch - 'A'];
    for (unsigned i = 0; i < sizeof(signs) / sizeof(signs[0]); i++)
        if (signs[i].c == ch) return signs[i].g;
    return blank;
}

int lr_text(lr_t *c, int x, int y, const char *s, uint16_t col, int scale)
{
    if (scale < 1) scale = 1;
    for (; *s; s++) {
        const unsigned char ch = (unsigned char)*s;
        if (ch >= 0x80) {                                  // UTF-8 (accents): the letter without its mark
            continue;
        }
        const uint8_t *g = glyph((char)ch);
        for (int r = 0; r < 5; r++)
            for (int b = 0; b < 3; b++)
                if (g[r] & (4 >> b)) lr_fill(c, x + b * scale, y + r * scale, scale, scale, col);
        x += 4 * scale;
    }
    return x;
}

int lr_text_width(const char *s, int scale)
{
    int n = 0;
    for (; *s; s++)
        if ((unsigned char)*s < 0x80) n++;
    return n ? (n * 4 - 1) * (scale < 1 ? 1 : scale) : 0;
}

void lr_show(const lr_t *c, uint16_t *px, int w, int h, int x, int y, int s)
{
    const int x0 = x < 0 ? 0 : x, x1 = x + c->w * s > w ? w : x + c->w * s;   // the canvas's span on a screen row
    if (x1 <= x0) return;
    for (int j = 0; j < c->h; j++) {
        const int sy = y + j * s;
        if (sy >= h) break;
        if (sy + s <= 0) continue;
        uint16_t *row = NULL;
        int first = -1;
        for (int k = 0; k < s; k++) {
            if (sy + k < 0 || sy + k >= h) continue;
            uint16_t *dst = px + (size_t)(sy + k) * w;
            if (first < 0) {                               // the first screen row of this canvas row, drawn
                const uint16_t *src = c->px + (size_t)j * c->w;
                for (int i = 0; i < c->w; i++) {
                    const int sx = x + i * s;
                    for (int m = 0; m < s; m++)
                        if (sx + m >= 0 && sx + m < w) dst[sx + m] = src[i];
                }
                row = dst;
                first = k;
            } else memcpy(dst + x0, row + x0, (size_t)(x1 - x0) * sizeof(uint16_t));   // the others copied from it
        }
    }
}

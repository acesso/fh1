// A perspective floor (mode7.h). Each row of the view is one distance: depth = height * focal / (rows below the
// horizon). Its left and right ends are found in the world, and the row walks between them in fixed point (16.16
// cells), one lookup a pixel.
#include <math.h>
#include <string.h>
#include "mode7.h"

uint16_t m7_mix(uint16_t p, uint16_t q, int a)
{
    const int r = ((p >> 11) * (256 - a) + (q >> 11) * a) >> 8;
    const int g = (((p >> 5) & 63) * (256 - a) + ((q >> 5) & 63) * a) >> 8;
    const int b = ((p & 31) * (256 - a) + (q & 31) * a) >> 8;
    return (uint16_t)(r << 11 | g << 5 | b);
}

// One row: its depth and its walk through the map (start and step in 16.16 cells); false beyond far.
static bool row_walk(const m7_cam_t *c, const m7_map_t *m, int vw, int y, float *depth, int32_t *u, int32_t *v,
                     int32_t *du, int32_t *dv)
{
    const int below = y - c->horizon + 1;
    if (below <= 0) return false;
    float d = c->height * c->focal / below;
    *depth = d;
    if (d > c->far) return false;
    const float ca = cosf(c->angle), sa = sinf(c->angle);
    const float half = d * (vw * 0.5f) / c->focal;                     // half the row's width in the world
    // the row's left end: ahead by d, left by half (left is -90°: (sa, -ca))
    const float lx = c->x + ca * d + sa * half, ly = c->y + sa * d - ca * half;
    const float sx = -sa * 2 * half / vw, sy = ca * 2 * half / vw;     // a pixel to the right
    const float k = 65536.0f / m->cell;
    *u = (int32_t)(lx * k), *v = (int32_t)(ly * k);
    *du = (int32_t)(sx * k), *dv = (int32_t)(sy * k);
    return true;
}

static inline int cell_at(const m7_map_t *m, int32_t u, int32_t v)
{
    int cx = u >> 16, cy = v >> 16;
    if (m->wrap) {
        cx %= m->w, cy %= m->h;
        if (cx < 0) cx += m->w;
        if (cy < 0) cy += m->h;
        return m->cells[cy * m->w + cx];
    }
    if (cx < 0 || cy < 0 || cx >= m->w || cy >= m->h) return m->outside;
    return m->cells[cy * m->w + cx];
}

void m7_floor(uint16_t *px, int w, int h, int vx, int vy, int vw, int vh, const m7_cam_t *c, const m7_map_t *m,
              m7_row_fn row, void *user)
{
    uint16_t pal[M7_COLOURS];
    const int n = m->colours > M7_COLOURS ? M7_COLOURS : m->colours;
    const bool fog = c->fog_from < c->far;
    for (int y = c->horizon < 0 ? 0 : c->horizon; y < vh; y++) {
        if (vy + y < 0 || vy + y >= h) continue;
        uint16_t *out = px + (size_t)(vy + y) * w + vx;
        float depth;
        int32_t u, v, du, dv;
        if (!row_walk(c, m, vw, y, &depth, &u, &v, &du, &dv)) {
            for (int x = 0; x < vw; x++) out[x] = c->fog;
            continue;
        }
        memcpy(pal, m->palette, n * sizeof(uint16_t));
        if (row) row(pal, n, y, depth, user);
        if (fog && depth > c->fog_from) {
            const int a = (int)((depth - c->fog_from) * 256 / (c->far - c->fog_from));
            for (int i = 0; i < n; i++) pal[i] = m7_mix(pal[i], c->fog, a > 256 ? 256 : a);
        }
        if (m->wrap && !((m->w & (m->w - 1)) || (m->h & (m->h - 1)))) {   // a power-of-two map: masks, no checks
            const int mw = m->w - 1, mh = m->h - 1, sh = __builtin_ctz(m->w);
            for (int x = 0; x < vw; x++, u += du, v += dv) {
                const int i = m->cells[(((v >> 16) & mh) << sh) | ((u >> 16) & mw)];
                out[x] = pal[i < n ? i : 0];
            }
        } else {
            for (int x = 0; x < vw; x++, u += du, v += dv) {
                const int i = cell_at(m, u, v);
                out[x] = pal[i < n ? i : 0];
            }
        }
    }
}

void m7_floor8(uint8_t *px, int w, int h, int vx, int vy, int vw, int vh, const m7_cam_t *c, const m7_map_t *m,
               void (*row8)(uint8_t *pal, int colours, int row, float depth, void *user), void *user)
{
    uint8_t pal[M7_COLOURS];
    const int n = m->colours > M7_COLOURS ? M7_COLOURS : m->colours;
    for (int y = c->horizon < 0 ? 0 : c->horizon; y < vh; y++) {
        if (vy + y < 0 || vy + y >= h) continue;
        uint8_t *out = px + (size_t)(vy + y) * w + vx;
        float depth;
        int32_t u, v, du, dv;
        if (!row_walk(c, m, vw, y, &depth, &u, &v, &du, &dv)) {
            memset(out, c->fog & 0xFF, vw);
            continue;
        }
        for (int i = 0; i < n; i++) pal[i] = (uint8_t)m->palette[i];
        if (row8) row8(pal, n, y, depth, user);
        for (int x = 0; x < vw; x++, u += du, v += dv) {
            const int i = cell_at(m, u, v);
            out[x] = pal[i < n ? i : 0];
        }
    }
}

void m7_sky(uint16_t *px, int w, int h, int vx, int vy, int vw, const m7_cam_t *c, uint16_t top, uint16_t bottom,
            uint16_t hill, int hill_h)
{
    const int hz = c->horizon;
    for (int y = 0; y < hz; y++) {
        if (vy + y < 0 || vy + y >= h) continue;
        const uint16_t col = m7_mix(top, bottom, hz > 1 ? y * 256 / (hz - 1) : 0);
        uint16_t *out = px + (size_t)(vy + y) * w + vx;
        for (int x = 0; x < vw; x++) out[x] = col;
    }
    if (hill_h <= 0) return;
    // hills by the direction each column looks in: the same hills come round again as the camera turns
    for (int x = 0; x < vw; x++) {
        const float dir = c->angle + atan2f(x - vw * 0.5f, c->focal);
        const float s = sinf(dir * 3.0f) * 0.45f + sinf(dir * 7.0f + 1.3f) * 0.3f + sinf(dir * 13.0f + 0.4f) * 0.15f;
        const int top_y = hz - (int)(hill_h * (0.55f + 0.5f * s));
        for (int y = top_y < 0 ? 0 : top_y; y < hz; y++)
            if (vy + y >= 0 && vy + y < h) px[(size_t)(vy + y) * w + vx + x] = hill;
    }
}

bool m7_project(const m7_cam_t *c, int vw, float wx, float wy, float z, float *sx, float *sy, float *scale, float *depth)
{
    const float ca = cosf(c->angle), sa = sinf(c->angle);
    const float dx = wx - c->x, dy = wy - c->y;
    const float fwd = ca * dx + sa * dy, side = -sa * dx + ca * dy;   // ahead, and to the right
    if (fwd < 0.5f || fwd > c->far) return false;
    const float k = c->focal / fwd;
    if (sx) *sx = vw * 0.5f + side * k;
    if (sy) *sy = c->horizon - 1 + (c->height - z) * k;
    if (scale) *scale = k;
    if (depth) *depth = fwd;
    return true;
}

void m7_sprite(uint16_t *px, int w, int h, int vx, int vy, int vw, int vh, const m7_cam_t *c, float wx, float wy,
               float size, const uint16_t *img, int iw, int ih, uint16_t key)
{
    float sx, sy, k, depth;
    if (!m7_project(c, vw, wx, wy, 0, &sx, &sy, &k, &depth)) return;
    const int dh = (int)(size * k + 0.5f), dw = dh * iw / (ih ? ih : 1);
    if (dh < 1 || dw < 1 || dh > 4 * vh) return;
    const int x0 = (int)sx - dw / 2, y0 = (int)sy - dh;
    const bool fog = c->fog_from < c->far && depth > c->fog_from;
    const int a = fog ? (int)((depth - c->fog_from) * 256 / (c->far - c->fog_from)) : 0;
    for (int j = 0; j < dh; j++) {
        const int y = y0 + j;
        if (y < 0 || y >= vh || vy + y < 0 || vy + y >= h) continue;
        const uint16_t *src = img + (size_t)(j * ih / dh) * iw;
        uint16_t *out = px + (size_t)(vy + y) * w + vx;
        for (int i = 0; i < dw; i++) {
            const int x = x0 + i;
            if (x < 0 || x >= vw || vx + x >= w) continue;
            const uint16_t p = src[i * iw / dw];
            if (p != key) out[x] = a ? m7_mix(p, c->fog, a > 256 ? 256 : a) : p;
        }
    }
}

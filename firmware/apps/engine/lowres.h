// A small canvas for games drawn at a low resolution (ported from 160 x 128 handhelds): RGB565 pixels, the drawing
// calls those games make (pixels, lines, rectangles, circles, triangles, small text), then shown doubled on the
// screen (lr_show: 160 x 120 fills 320 x 240). Text that must stay sharp is drawn after, at the screen's resolution.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define LR_RGB(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))

typedef struct {
    uint16_t *px;
    int w, h;
    int cx0, cy0, cx1, cy1;            // the clip: drawing stays within [cx0, cx1) x [cy0, cy1)
} lr_t;

// A canvas of w x h (its pixels in PSRAM); false: no memory.
bool lr_init(lr_t *c, int w, int h);
void lr_free(lr_t *c);
void lr_clip(lr_t *c, int x, int y, int w, int h);     // lr_clip(c, 0, 0, c->w, c->h): all of it again

void lr_clear(lr_t *c, uint16_t col);
void lr_pixel(lr_t *c, int x, int y, uint16_t col);
uint16_t lr_get(const lr_t *c, int x, int y);          // 0 outside
void lr_hline(lr_t *c, int x, int y, int w, uint16_t col);
void lr_vline(lr_t *c, int x, int y, int h, uint16_t col);
void lr_rect(lr_t *c, int x, int y, int w, int h, uint16_t col);      // an outline
void lr_fill(lr_t *c, int x, int y, int w, int h, uint16_t col);
void lr_line(lr_t *c, int x0, int y0, int x1, int y1, uint16_t col);
void lr_circle(lr_t *c, int cx, int cy, int r, uint16_t col);
void lr_fill_circle(lr_t *c, int cx, int cy, int r, uint16_t col);
void lr_tri(lr_t *c, int x0, int y0, int x1, int y1, int x2, int y2, uint16_t col);       // an outline
void lr_fill_tri(lr_t *c, int x0, int y0, int x1, int y1, int x2, int y2, uint16_t col);
// Each pixel's colour halved (a screen dimmed behind a box).
void lr_dim(lr_t *c);
// Small text: the 3 x 5 font of small handhelds (upper case, digits, a few signs), scale 1 or more; returns the x
// after it. lr_text_width measures it.
int lr_text(lr_t *c, int x, int y, const char *s, uint16_t col, int scale);
int lr_text_width(const char *s, int scale);

// The canvas on the screen, each pixel s x s (s = 2: 160 x 120 on 320 x 240), its top-left at (x, y).
void lr_show(const lr_t *c, uint16_t *px, int w, int h, int x, int y, int s);

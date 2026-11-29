// FH1 art packs (.fart, made by tools/fh1art.py): images stored as rows of opaque runs (RGB565), and
// animations (frames per facing). The whole file is loaded into PSRAM; images are drawn straight from it.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

enum { FART_SE, FART_SW, FART_NW, FART_NE, FART_DIRS };
// Eighths of a turn on screen, clockwise from east: the diagonals above are the odd ones (FART_SE is 1).
enum { FART_E8, FART_SE8, FART_S8, FART_SW8, FART_W8, FART_NW8, FART_N8, FART_NE8 };
static inline int fart_oct(int dir) { return 1 + 2 * dir; }
#define FART_NONE 0xFFFF

typedef struct {
    const char *name;
    int16_t ox, oy;                  // top-left corner from the anchor
    uint16_t w, h;
    const uint16_t *spans;           // per row: runs, then (skip, len, len pixels) per run
    int16_t hx, hy;                  // the hand from the anchor (FART_NO_HAND: none)
    const uint8_t *parts;            // 2 bits a pixel over w x h: FART_PART_*, or NULL
    const uint16_t *edge;            // its soft edge (pack v3): per row n, then n x (x, RGB565, alpha); or NULL
} fart_img_t;
#define FART_NO_HAND (-32768)
enum { FART_PART_NONE, FART_PART_TORSO, FART_PART_ARMS, FART_PART_LEGS };

typedef struct {
    const char *name;
    uint8_t dirs, frames;
    uint16_t ms;                     // per frame
    const uint16_t *idx;             // dirs x frames image indexes, FART_NONE where missing
} fart_anim_t;

// Room kept after a pack's own images and animations for the packs added to it (fart_extend, fart_extend_more: up to
// FART_PACKS at once, all of them together within these), so what points into them stays.
#define FART_MORE_IMG 1536
#define FART_MORE_ANIM 160
#define FART_PACKS 4

typedef struct {
    uint8_t *data;
    int nimg, nanim;
    fart_img_t *img;
    fart_anim_t *anim;
    int own_img, own_anim;           // the pack's own (nimg, nanim beyond these: the packs added)
    uint8_t *more[FART_PACKS];       // those packs' files
    uint16_t *more_idx[FART_PACKS];  // their animations' frames, as indexes into img
    int nmore;
    uint16_t **orig;                 // per image: its pixels as loaded, once recoloured (fart_recolor), else NULL
    uint8_t *pool;                   // where those copies live: 16 KB blocks (PSRAM), chained
    size_t pool_used;
} fart_t;

typedef struct { int x0, y0, x1, y1; } fart_clip_t;   // x0 <= x < x1, y0 <= y < y1

bool fart_load(fart_t *a, const char *path);
void fart_free(fart_t *a);
// Another pack's images and animations after the pack's own, instead of any added before (a level's creatures,
// loaded while it is on), found by name as the others; what pointed into the pack stays good. false: no file, no
// memory, no room (FART_MORE_IMG, FART_MORE_ANIM). fart_shrink drops the packs added (what pointed into them goes).
bool fart_extend(fart_t *a, const char *path);
// The same beside the packs added already (up to FART_PACKS: a scene showing creatures of other levels too). A name
// in two packs: the first one's.
bool fart_extend_more(fart_t *a, const char *path);
void fart_shrink(fart_t *a);
int fart_image(const fart_t *a, const char *name);                       // its index, or -1
const fart_anim_t *fart_anim(const fart_t *a, const char *name);         // NULL if missing
// Dissolving: only the pixels whose place on screen passes an ordered 4 x 4 dither at level 0..16 (0: none, 16: all).
void fart_draw_dither(uint16_t *dst, int stride, const fart_clip_t *clip, const fart_img_t *im, int ax, int ay,
                      bool mirror, int level);
// Colours swapped as images are drawn (fart_draw, its soft edge, fart_draw_ghost): from[i] becomes to[i], until
// fart_map(NULL, NULL, 0). A picture drawn once in reference colours, shown in many (a building game's walls and
// roofs).
void fart_map(const uint16_t *from, const uint16_t *to, int n);
// Scaled about the middle of its box (z256: 256 the image's size, 128 half...), nearest pixel; mirror flips it;
// colours swapped as fart_map says. Images up to 96 x 96: a portal opening from its middle.
void fart_draw_zoom(uint16_t *dst, int stride, const fart_clip_t *clip, const fart_img_t *im, int ax, int ay,
                    bool mirror, int z256);
// See-through: every pixel blended over what is there at alpha (0..255; a soft edge at its own share of it): smoke.
void fart_draw_alpha(uint16_t *dst, int stride, const fart_clip_t *clip, const fart_img_t *im, int ax, int ay,
                     bool mirror, int alpha);
// The same, its colours first moved toward tint by tint_a (0..255): a ghost of what would be built (red: not here).
void fart_draw_ghost(uint16_t *dst, int stride, const fart_clip_t *clip, const fart_img_t *im, int ax, int ay,
                     bool mirror, int alpha, uint16_t tint, int tint_a);
// An image unpacked into w x h pixels and a mask (1 byte a pixel), row by row; false if it is bigger than max.
bool fart_unpack(const fart_img_t *im, uint16_t *px, uint8_t *mask, int max);
// Recolours an image's pixels in place through fn (a realm's colours over the scenery); fn NULL puts back the colours
// it was loaded with. The first call keeps a copy of the original pixels, so each call starts from them. false: no
// memory for the copy (the image is unchanged).
bool fart_recolor(fart_t *a, int idx, uint16_t (*fn)(uint16_t v, void *user), void *user);
// The image to show for a facing at a time (looping); a missing facing is its mirror (se/sw, nw/ne): *mirror.
int fart_frame(const fart_anim_t *an, int dir, uint32_t t_ms, bool *mirror);
// The same for an eighth (FART_E8...): a cardinal facing shows its own frames when the anim has eight facings, else
// its mirror's (e/w), else the diagonal clockwise from it.
int fart_frame8(const fart_anim_t *an, int oct, uint32_t t_ms, bool *mirror);
// Draws an image with its anchor at (ax, ay) into a w-wide RGB565 buffer, clipped; a soft edge is blended over what
// is there (plain draws only: a styled one keeps the hard shape).
void fart_draw(uint16_t *dst, int stride, const fart_clip_t *clip, const fart_img_t *im, int ax, int ay, bool mirror);
// The same with a tint: FART_DIM halves every colour, FART_WHITE draws the shape white (a hit).
enum { FART_PLAIN, FART_DIM, FART_WHITE };
void fart_draw_tint(uint16_t *dst, int stride, const fart_clip_t *clip, const fart_img_t *im, int ax, int ay, bool mirror,
                    int tint);
// Dressed: the pixels of the parts in cover (bit 1 << FART_PART_*) take the ramp's shade for their brightness
// (4 RGB565 shades, dark to light; outlines keep their colour): armour over the body.
void fart_draw_dressed(uint16_t *dst, int stride, const fart_clip_t *clip, const fart_img_t *im, int ax, int ay,
                       bool mirror, int tint, uint8_t cover, const uint16_t ramp[4]);
// Everything a draw can do to an image: the tint, armour, a colour for all of it (32 shades by brightness, dark to
// light: a realm's creatures, an elemental weapon; outlines keep theirs), twice the size (bosses), turned about
// its anchor (degrees, clockwise: falling over).
typedef struct {
    int tint;
    uint8_t cover;
    const uint16_t *ramp;
    const uint16_t *shade;
    uint8_t zoom;
    int16_t tilt;
    uint8_t fade;                    // 0..255: toward a dim grey (knocked out)
} fart_style_t;
void fart_draw_style(uint16_t *dst, int stride, const fart_clip_t *clip, const fart_img_t *im, int ax, int ay,
                     bool mirror, const fart_style_t *st);

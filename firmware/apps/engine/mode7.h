// A perspective floor ("Mode 7"): a flat world seen from a camera above it, drawn row by row down from a horizon,
// with a sky that turns with the camera and things standing on the ground (sprites, scaled by distance). For roads,
// world maps, a journey seen from above. The ground is a map of colour numbers (one byte a cell) and a palette;
// each row may change the palette (stripes that move, fog), so the inner loop stays a lookup.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define M7_COLOURS 64                  // a ground palette's size at most

typedef struct {
    float x, y;                        // where the camera stands (world units: one map cell is cell units)
    float angle;                       // where it looks (radians; 0 along +x, growing towards +y)
    float height;                      // above the ground
    float focal;                       // how far the screen is from the eye, in pixels (larger: a narrower view)
    int horizon;                       // the screen row of the horizon (from the view's top)
    float far;                         // nothing beyond this: the fog colour there
    float fog_from;                    // the fog begins at this distance, whole at far (fog_from >= far: none)
    uint16_t fog;                      // its colour (RGB565)
} m7_cam_t;

typedef struct {
    const uint8_t *cells;              // w x h colour numbers, row by row
    int w, h;
    float cell;                        // world units a cell
    bool wrap;                         // the map repeats; otherwise outside is `outside`
    uint8_t outside;
    const uint16_t *palette;           // RGB565, `colours` of them
    int colours;
} m7_map_t;

// A row's palette (optional): pal holds the map's colours, change it for this row (a stripe by distance, a
// flicker); depth is the row's distance. Fog is put on after.
typedef void (*m7_row_fn)(uint16_t *pal, int colours, int row, float depth, void *user);

// The floor into px (w x h), within the view (vx, vy, vw, vh): rows from the horizon down. Above it nothing is
// drawn (m7_sky).
void m7_floor(uint16_t *px, int w, int h, int vx, int vy, int vw, int vh, const m7_cam_t *c, const m7_map_t *m,
              m7_row_fn row, void *user);
// The same with colour numbers into an 8-bit picture (fh1_screen_open8): the palette's colours are the screen
// palette's numbers then (no fog: the game's palette has the fogged colours, row is told depth).
void m7_floor8(uint8_t *px, int w, int h, int vx, int vy, int vw, int vh, const m7_cam_t *c, const m7_map_t *m,
               void (*row8)(uint8_t *pal, int colours, int row, float depth, void *user), void *user);

// The sky above the horizon: top to bottom colours, and hills along it that turn with the camera (hill: their
// colour, hill_h: their height in pixels at most; 0 none).
void m7_sky(uint16_t *px, int w, int h, int vx, int vy, int vw, const m7_cam_t *c, uint16_t top, uint16_t bottom,
            uint16_t hill, int hill_h);

// Where a point on the ground (wx, wy), z above it, shows: screen x, y (in the view), its scale (pixels a world unit)
// and its distance. False: behind the camera, too near or beyond far.
bool m7_project(const m7_cam_t *c, int vw, float wx, float wy, float z, float *sx, float *sy, float *scale, float *depth);

// A picture standing on the ground at (wx, wy): its bottom middle there, `size` world units tall (its width as its
// shape), scaled by distance and fogged; key: the transparent colour. Draw the far ones first (m7_project's depth).
void m7_sprite(uint16_t *px, int w, int h, int vx, int vy, int vw, int vh, const m7_cam_t *c, float wx, float wy,
               float size, const uint16_t *img, int iw, int ih, uint16_t key);

// RGB565 a of the way (0..256) from colour p to colour q.
uint16_t m7_mix(uint16_t p, uint16_t q, int a);

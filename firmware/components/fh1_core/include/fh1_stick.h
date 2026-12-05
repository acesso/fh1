// An analog stick's readings made steady (stick.c): a centre found at the start and followed slowly while the stick
// rests (a worn stick drifts), smoothing that lets a flick through at once, a round dead zone, and the direction
// keys by angle, with room to stay in a direction (no flicker between two) and a press deeper than the release.
// Every source of sticks uses it: the FH1's own stick (fh1_board) and controllers through the bridges (fh1_bridge),
// so a stick fitted later, or another controller, feels the same. Plain C (no ESP-IDF): tools/sticktest.c runs it
// on a computer.
//
// Units are the gamepads' (fh1_pad_state_t): -512..511, y down positive, 0 the nominal centre.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The direction keys a stick gives (bits).
enum { FH1_STICK_LEFT = 1, FH1_STICK_RIGHT = 2, FH1_STICK_UP = 4, FH1_STICK_DOWN = 8 };

typedef struct {
    int16_t dead;            // the round dead zone: x and y are 0 inside it, and grow from 0 at its edge to full
    int16_t press, release;  // the keys go down past press (from the centre), and up again under release
    int16_t flick;           // a move this big at once passes unsmoothed; smaller ones are smoothed
    uint8_t smooth;          // how much of a small move a reading takes, 1..255 (255: no smoothing). Smoothing
                             // needs steady readings: a source that reports only on change takes 255
    uint8_t ways;            // 8: diagonals give two keys; 4: one key at a time
    uint8_t cone_deg;        // a held direction stays this far past the edge of its sector
    uint16_t cooldown_ms;    // from one held direction to another, at least
    uint16_t calm_ms;        // the centre follows the resting stick after this long untouched...
    uint16_t every_ms;       // ...a step this often
    float step;              // ...this big (units)
    int16_t drift;           // ...never more than this from where it started
} fh1_stick_tuning_t;

extern const fh1_stick_tuning_t fh1_stick_adc;   // a bare stick on an ADC (the FH1's own): smoothed
extern const fh1_stick_tuning_t fh1_stick_pad;   // a controller's (it reports when it likes): not smoothed

typedef struct {
    int16_t raw_x, raw_y;        // as read
    int16_t centre_x, centre_y;  // the centre followed
    int16_t x, y;                // steady: what fh1_pad_state_t's lx and ly carry
    uint8_t keys;                // FH1_STICK_*
} fh1_stick_info_t;

typedef struct {
    const fh1_stick_tuning_t *t;
    float cx, cy, cx0, cy0;      // the centre, and where it started
    float ex, ey;                // the smoothed reading, from the centre
    bool started, first_centre;
    int8_t dir;                  // the held sector, -1 none
    uint32_t active_ms, cal_ms, dir_ms;
    fh1_stick_info_t out;
} fh1_stick_t;

// first_centre: the first reading is the centre (when under the tuning's release from 0: a stick held at the start
// is not taken for its centre); otherwise 0 is.
void fh1_stick_init(fh1_stick_t *s, const fh1_stick_tuning_t *t, bool first_centre);
// One reading (each tick, or each report); the result stays in s->out.
const fh1_stick_info_t *fh1_stick_update(fh1_stick_t *s, int raw_x, int raw_y, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

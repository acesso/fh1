// The stick filter on a computer (components/fh1_core/stick.c, the FH1's own code), against made-up readings:
// noise at rest, a slow drift, a flick, jitter at the press and release edges and at a sector's edge, diagonals,
// a stick held at the start, a controller that reports only on change.
//
//   cc -O2 -Wall -I components/fh1_core/include -o sticktest tools/sticktest.c components/fh1_core/stick.c -lm
//   ./sticktest            prints each check, and "all N passed" (exit 0) or what failed (exit 1)
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "fh1_stick.h"

static int s_fails, s_checks;
static uint32_t s_now;

#define CHECK(cond, ...)                                                                                       \
    do {                                                                                                       \
        s_checks++;                                                                                            \
        if (!(cond)) {                                                                                         \
            s_fails++;                                                                                         \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                        \
            printf(__VA_ARGS__);                                                                               \
            printf("\n");                                                                                      \
        }                                                                                                      \
    } while (0)

static uint32_t s_rand = 12345;
static int noise(int amp) { s_rand = s_rand * 1103515245u + 12345u; return (int)((s_rand >> 16) % (2 * amp + 1)) - amp; }

// n readings 10 ms apart at (x, y) plus noise; how many times the keys changed, the last result in *last.
static int feed(fh1_stick_t *s, int n, float x, float y, int amp, fh1_stick_info_t *last)
{
    int changes = 0;
    uint8_t keys = s->out.keys;
    for (int i = 0; i < n; i++) {
        s_now += 10;
        const fh1_stick_info_t *o = fh1_stick_update(s, (int)lroundf(x) + noise(amp), (int)lroundf(y) + noise(amp), s_now);
        if (o->keys != keys) changes++;
        keys = o->keys;
        if (last) *last = *o;
    }
    return changes;
}

static void polar(float mag, float deg, float *x, float *y)
{
    *x = mag * cosf(deg / 57.2957795f), *y = mag * sinf(deg / 57.2957795f);
}

int main(void)
{
    fh1_stick_t s;
    fh1_stick_info_t o;
    float x, y;

    // At rest with noise (±8 units, ±32 ADC counts): no keys, no movement out of the dead zone.
    fh1_stick_init(&s, &fh1_stick_adc, true);
    int ch = feed(&s, 1000, 0, 0, 8, &o);
    CHECK(ch == 0 && o.keys == 0, "rest: %d key changes", ch);
    int moved = 0;
    for (int i = 0; i < 500; i++) {
        s_now += 10;
        const fh1_stick_info_t *r = fh1_stick_update(&s, noise(8), noise(8), s_now);
        if (r->x || r->y) moved++;
    }
    CHECK(moved == 0, "rest: x or y not 0 in %d of 500 readings", moved);

    // Centred at the start off zero (a stick resting at +20, -12): taken as its centre.
    fh1_stick_init(&s, &fh1_stick_adc, true);
    feed(&s, 10, 20, -12, 0, &o);
    CHECK(o.centre_x == 20 && o.centre_y == -12 && o.x == 0 && o.y == 0, "first centre: %d,%d out %d,%d", o.centre_x,
          o.centre_y, o.x, o.y);

    // Held at the start (400 to the right): not the centre; the right key at once.
    fh1_stick_init(&s, &fh1_stick_adc, true);
    feed(&s, 1, 400, 0, 0, &o);
    CHECK(o.centre_x == 0 && o.keys == FH1_STICK_RIGHT, "held at start: centre %d keys %x", o.centre_x, o.keys);

    // Drift: the resting point creeps to +30 over a minute; the centre follows (after 5 s calm, a quarter unit each
    // 500 ms) and never gives a key.
    fh1_stick_init(&s, &fh1_stick_adc, true);
    ch = feed(&s, 1, 0, 0, 0, NULL);                                          // the centre: 0
    for (int i = 0; i < 6000; i++) ch += feed(&s, 1, 30.0f * i / 6000, 0, 4, NULL);
    ch += feed(&s, 20000, 30, 0, 4, &o);                                       // 200 s more at +30
    CHECK(ch == 0 && abs(o.centre_x - 30) <= 1 && o.x == 0, "drift: centre %d, x %d, %d key changes", o.centre_x, o.x, ch);
    // ... but no further than 50 from where it started.
    feed(&s, 60000, 90, 0, 0, &o);                                            // 90: inside release from 50
    CHECK(o.centre_x == 50, "drift limit: centre %d", o.centre_x);

    // A flick: from rest to 450 right in one reading; the key comes in that very reading, x nearly full.
    fh1_stick_init(&s, &fh1_stick_adc, true);
    feed(&s, 100, 0, 0, 0, NULL);
    feed(&s, 1, 450, 0, 0, &o);
    CHECK(o.keys == FH1_STICK_RIGHT && o.x > 420, "flick: keys %x x %d", o.keys, o.x);
    // ... and back: released within 30 ms.
    int t = 0;
    for (; t < 10 && o.keys; t++) feed(&s, 1, 0, 0, 0, &o);
    CHECK(o.keys == 0 && t <= 3, "flick back: released after %d readings", t);

    // Jitter at the press edge (232 ± 12): pressed once, never let go; at the release edge (136 ± 12) while held: kept;
    // below it: let go once.
    fh1_stick_init(&s, &fh1_stick_adc, true);
    feed(&s, 50, 0, 0, 0, NULL);
    ch = feed(&s, 500, 0, 236, 12, &o);
    CHECK(ch == 1 && o.keys == FH1_STICK_DOWN, "press edge: %d changes, keys %x", ch, o.keys);
    ch = feed(&s, 500, 0, 150, 12, &o);
    CHECK(ch == 0 && o.keys == FH1_STICK_DOWN, "release edge held: %d changes", ch);
    ch = feed(&s, 200, 0, 90, 12, &o);
    CHECK(ch == 1 && o.keys == 0, "let go: %d changes", ch);

    // Jitter across a sector's edge (22.5°, between right and right+down, ±6°): one change at most.
    fh1_stick_init(&s, &fh1_stick_adc, true);
    feed(&s, 50, 0, 0, 0, NULL);
    ch = 0;
    for (int i = 0; i < 1000; i++) {
        polar(400, 22.5f + (noise(6)), &x, &y);
        ch += feed(&s, 1, x, y, 0, &o);
    }
    CHECK(ch <= 2, "sector edge: %d changes", ch);                             // the press, and one change at most

    // Diagonals: eight directions give two keys at 45°; four give one.
    static const struct { float deg; uint8_t k8, k4; } dirs[] = {
        { 0, FH1_STICK_RIGHT, FH1_STICK_RIGHT }, { 45, FH1_STICK_RIGHT | FH1_STICK_DOWN, 0 },
        { 90, FH1_STICK_DOWN, FH1_STICK_DOWN }, { 135, FH1_STICK_DOWN | FH1_STICK_LEFT, 0 },
        { 180, FH1_STICK_LEFT, FH1_STICK_LEFT }, { -135, FH1_STICK_LEFT | FH1_STICK_UP, 0 },
        { -90, FH1_STICK_UP, FH1_STICK_UP }, { -45, FH1_STICK_UP | FH1_STICK_RIGHT, 0 },
    };
    fh1_stick_tuning_t four = fh1_stick_adc;
    four.ways = 4;
    for (int i = 0; i < 8; i++) {
        polar(450, dirs[i].deg, &x, &y);
        fh1_stick_init(&s, &fh1_stick_adc, false);
        feed(&s, 20, x, y, 0, &o);
        CHECK(o.keys == dirs[i].k8, "8 ways at %g: keys %x", dirs[i].deg, o.keys);
        if (!dirs[i].k4) polar(450, dirs[i].deg + 10, &x, &y);              // off the 4-way edge a little
        fh1_stick_init(&s, &four, false);
        feed(&s, 20, x, y, 0, &o);
        const uint8_t want = dirs[i].k4 ? dirs[i].k4 : (dirs[i + 1 < 8 ? i + 1 : 0].k4);
        CHECK(o.keys == want, "4 ways at %g: keys %x, wanted %x", dirs[i].deg + (dirs[i].k4 ? 0 : 10), o.keys, want);
    }

    // The analog values: full at the rim, 0 inside the dead zone, growing from its edge, in the same direction.
    fh1_stick_init(&s, &fh1_stick_adc, false);
    feed(&s, 100, 511, 0, 0, &o);
    CHECK(o.x >= 509 && o.y == 0, "rim: %d,%d", o.x, o.y);
    feed(&s, 200, 38, 0, 0, &o);
    CHECK(o.x == 0, "dead zone: %d", o.x);
    feed(&s, 200, 60, 0, 0, &o);
    CHECK(o.x > 0 && o.x < 30, "past the dead zone: %d", o.x);
    polar(300, -60, &x, &y);
    feed(&s, 200, x, y, 0, &o);
    const float ang = atan2f(o.y, o.x) * 57.2957795f;
    CHECK(fabsf(ang + 60) < 1, "direction kept: %g°", ang);

    // A controller reporting only on change (no smoothing): one report is whole at once and stays.
    fh1_stick_init(&s, &fh1_stick_pad, false);
    feed(&s, 1, 0, 0, 0, NULL);
    s_now += 300;
    const fh1_stick_info_t *r = fh1_stick_update(&s, 0, 350, s_now);
    CHECK(r->keys == FH1_STICK_DOWN && r->y > 300, "pad report: keys %x y %d", r->keys, r->y);
    s_now += 2000;
    r = fh1_stick_update(&s, 0, 0, s_now);
    CHECK(r->keys == 0 && r->y == 0, "pad back: keys %x y %d", r->keys, r->y);

    // The direction changes no faster than the cooldown (60 ms) between held directions.
    fh1_stick_init(&s, &fh1_stick_pad, false);
    s_now += 10;
    fh1_stick_update(&s, 400, 0, s_now);
    s_now += 20;
    r = fh1_stick_update(&s, 0, 400, s_now);
    CHECK(r->keys == FH1_STICK_RIGHT, "cooldown: changed after 20 ms (%x)", r->keys);
    s_now += 50;
    r = fh1_stick_update(&s, 0, 400, s_now);
    CHECK(r->keys == FH1_STICK_DOWN, "cooldown: not changed after 70 ms (%x)", r->keys);

    if (s_fails) {
        printf("%d of %d failed\n", s_fails, s_checks);
        return 1;
    }
    printf("all %d passed\n", s_checks);
    return 0;
}

// An analog stick's readings made steady (fh1_stick.h). After E-OS's SharedJoystick.h
// (github.com/emir173/esp32-console, MIT: its notice in LICENSE-EOS), in C, with eight directions as well as four
// and the analog values kept.
#include <math.h>
#include "fh1_stick.h"

// The FH1's stick: keys at 45 % of the way (as before the filter), back at 27 %; one ADC count (a quarter unit) a
// step, up to 200 counts (50 units) of drift. 10 ms readings: 0.15 of a small move a tick settles in about 150 ms.
const fh1_stick_tuning_t fh1_stick_adc = {
    .dead = 40, .press = 232, .release = 136, .flick = 64, .smooth = 38, .ways = 8, .cone_deg = 8,
    .cooldown_ms = 60, .calm_ms = 5000, .every_ms = 500, .step = 0.25f, .drift = 50,
};

// A controller's: the keys as before (300 in, 200 out), a small dead zone over its own.
const fh1_stick_tuning_t fh1_stick_pad = {
    .dead = 24, .press = 300, .release = 200, .flick = 64, .smooth = 255, .ways = 8, .cone_deg = 8,
    .cooldown_ms = 60, .calm_ms = 5000, .every_ms = 500, .step = 0.25f, .drift = 40,
};

// The keys of each sector, from the right going round clockwise (y is down).
static const uint8_t KEYS8[8] = {
    FH1_STICK_RIGHT, FH1_STICK_RIGHT | FH1_STICK_DOWN, FH1_STICK_DOWN, FH1_STICK_DOWN | FH1_STICK_LEFT,
    FH1_STICK_LEFT, FH1_STICK_LEFT | FH1_STICK_UP, FH1_STICK_UP, FH1_STICK_UP | FH1_STICK_RIGHT,
};
static const uint8_t KEYS4[4] = { FH1_STICK_RIGHT, FH1_STICK_DOWN, FH1_STICK_LEFT, FH1_STICK_UP };

static int16_t clamp16(float v) { return (int16_t)(v > 511 ? 511 : v < -512 ? -512 : lroundf(v)); }

void fh1_stick_init(fh1_stick_t *s, const fh1_stick_tuning_t *t, bool first_centre)
{
    *s = (fh1_stick_t){ .t = t, .first_centre = first_centre, .dir = -1 };
}

// The sector of angle a (degrees, 0 right, 90 down), keeping the held one while within its cone.
static int sector(const fh1_stick_t *s, float a)
{
    const int ways = s->t->ways == 4 ? 4 : 8;
    const float size = 360.0f / ways;
    if (s->dir >= 0) {
        float d = fabsf(fmodf(a - s->dir * size + 540.0f, 360.0f) - 180.0f);   // 0..180 from its middle
        if (d <= size / 2 + s->t->cone_deg) return s->dir;
    }
    return (int)floorf(fmodf(a + size / 2 + 360.0f, 360.0f) / size) % ways;
}

const fh1_stick_info_t *fh1_stick_update(fh1_stick_t *s, int raw_x, int raw_y, uint32_t now)
{
    const fh1_stick_tuning_t *t = s->t;
    if (!s->started) {
        s->started = true;
        const float r = t->release;                                       // further: held, not resting
        if (s->first_centre && (float)raw_x * raw_x + (float)raw_y * raw_y < r * r) s->cx = (float)raw_x, s->cy = (float)raw_y;
        s->cx0 = s->cx, s->cy0 = s->cy;
        s->ex = raw_x - s->cx, s->ey = raw_y - s->cy;
        s->active_ms = s->cal_ms = s->dir_ms = now;
    }
    const float rx = raw_x - s->cx, ry = raw_y - s->cy;
    if (rx * rx + ry * ry >= (float)t->release * t->release) s->active_ms = now;   // moved: no re-centring yet

    // Smoothing: a small move is taken in part (steady at rest), a big one whole (a flick is not slowed).
    const float dx = rx - s->ex, dy = ry - s->ey, jump = sqrtf(dx * dx + dy * dy);
    const float lo = t->smooth / 255.0f, k = jump >= t->flick ? 1.0f : jump / t->flick;
    const float a = lo + (1.0f - lo) * k;
    s->ex += a * dx, s->ey += a * dy;
    const float mag = sqrtf(s->ex * s->ex + s->ey * s->ey);

    // The keys: in past press, out under release; the direction by angle, changing at most every cooldown.
    if (mag < (s->dir < 0 ? t->press : t->release)) s->dir = -1;
    else {
        s->active_ms = now;
        const int d = sector(s, atan2f(s->ey, s->ex) * 57.2957795f);
        if (d != s->dir && (s->dir < 0 || now - s->dir_ms >= t->cooldown_ms)) {
            s->dir = (int8_t)d;
            s->dir_ms = now;
        }
    }

    // The centre follows the stick at rest, a step at a time, never far from where it started.
    if (s->dir < 0 && mag < t->release && now - s->active_ms >= t->calm_ms && now - s->cal_ms >= t->every_ms) {
        s->cal_ms = now;
        const float ox = s->cx, oy = s->cy;
        const float tx = s->cx + s->ex, ty = s->cy + s->ey;                // where it rests
        s->cx += tx > s->cx + t->step ? t->step : tx < s->cx - t->step ? -t->step : tx - s->cx;
        s->cy += ty > s->cy + t->step ? t->step : ty < s->cy - t->step ? -t->step : ty - s->cy;
        if (s->cx > s->cx0 + t->drift) s->cx = s->cx0 + t->drift;
        if (s->cx < s->cx0 - t->drift) s->cx = s->cx0 - t->drift;
        if (s->cy > s->cy0 + t->drift) s->cy = s->cy0 + t->drift;
        if (s->cy < s->cy0 - t->drift) s->cy = s->cy0 - t->drift;
        s->ex -= s->cx - ox, s->ey -= s->cy - oy;                           // the same point, from the new centre
    }

    // The analog values: 0 in the dead zone, from 0 at its edge to full at the rim, in the same direction.
    fh1_stick_info_t *o = &s->out;
    o->raw_x = (int16_t)raw_x, o->raw_y = (int16_t)raw_y;
    o->centre_x = clamp16(s->cx), o->centre_y = clamp16(s->cy);
    if (mag <= t->dead) o->x = o->y = 0;
    else {
        const float g = (mag - t->dead) * 512.0f / (512.0f - t->dead) / mag;
        o->x = clamp16(s->ex * g), o->y = clamp16(s->ey * g);
    }
    o->keys = s->dir < 0 ? 0 : t->ways == 4 ? KEYS4[s->dir] : KEYS8[s->dir];
    return o;
}

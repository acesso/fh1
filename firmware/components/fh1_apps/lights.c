// The button lights for apps (SDK 0.11 and 0.12), in layers: a cue over a sequence over a blink over a pattern over
// the lights the app set, over each lit while its button is held. Each layer ends by itself and hands back to the one
// below. A 10 ms timer composes them and tells the board; presses are timed against a cue as they are posted
// (fh1_input_set_hook), so the judgement does not depend on the app's frame rate. On a board without lights the
// cues are timed all the same (fh1_lights_shown: an app can draw them).
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "fh1_board.h"
#include "fh1_input.h"
#include "apps_priv.h"
#include "fh1_sdk.h"

#define FH1_CUE_CLOSED 3                    // inside only: the light off, a late press still taken (the grace)

static const char *TAG = "lights";

#define SEQ_MAX 16
#define LIGHTS 0x3F

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static esp_timer_handle_t s_timer;
static int32_t s_base = -1;                 // what the app set (fh1_lights_set), -1: each lit while held
static int32_t s_told = -2;                 // what the board was last told
static uint32_t s_shown;                    // what the layers show now (0 when only the base and held keys light)
static volatile bool s_dark;                // the system asleep: every light off

static struct { uint32_t mask; int times; uint16_t on, off; int64_t t0; bool on_; } s_blink;
static struct { uint32_t mask; int pattern; int64_t t0; } s_pat;
static struct { fh1_lights_step_t st[SEQ_MAX]; int n; int64_t t0; } s_seq;
static struct {
    uint32_t light;
    int key;                                // the button that answers it
    int64_t open_at, close_at, grace_end;   // µs
    int state, offset;                      // FH1_CUE_*, ms from the light coming on
    bool logged;
} s_cue;

static int key_of(uint32_t light)
{
    static const int keys[6] = { FH1_KEY_RED, FH1_KEY_YELLOW, FH1_KEY_BLUE, FH1_KEY_GREEN, FH1_KEY_L1, FH1_KEY_R1 };
    for (int i = 0; i < 6; i++)
        if (light & (1u << i)) return keys[i];
    return -1;
}

static bool answers(int key)                // the keys a cue listens to: the face buttons and the shoulders
{
    return key == FH1_KEY_RED || key == FH1_KEY_YELLOW || key == FH1_KEY_BLUE || key == FH1_KEY_GREEN || key == FH1_KEY_L1 ||
           key == FH1_KEY_R1;
}

// The nth light of a mask, in bit order, wrapping.
static uint32_t nth_light(uint32_t mask, int n)
{
    int count = __builtin_popcount(mask & LIGHTS);
    if (!count) return 0;
    n %= count;
    for (int i = 0; i < 6; i++)
        if (mask & (1u << i) && n-- == 0) return 1u << i;
    return 0;
}

static uint32_t pattern_now(int64_t ms)
{
    switch (s_pat.pattern) {
    case FH1_LIGHTS_HEARTBEAT: {            // two beats a second
        const int p = (int)(ms % 1000);
        return (p < 120 || (p >= 240 && p < 360)) ? s_pat.mask : 0;
    }
    case FH1_LIGHTS_ALARM:                  // 250 ms on, 250 off
        return (ms / 250) % 2 ? 0 : s_pat.mask;
    case FH1_LIGHTS_CHASE:                  // one light at a time along the mask, 150 ms each
        return nth_light(s_pat.mask, (int)(ms / 150));
    default:
        return 0;
    }
}

// Composes the layers (under the lock): the lights shown, or -1 for each lit while held (or the base).
static int32_t compose(int64_t now)
{
    // The cue: open, then a short grace for a late press; MISS once it is over.
    if (s_cue.state == FH1_CUE_WAITING && now >= s_cue.open_at) s_cue.state = FH1_CUE_OPEN;
    if (s_cue.state == FH1_CUE_OPEN && now >= s_cue.close_at) s_cue.state = FH1_CUE_CLOSED;
    if (s_cue.state == FH1_CUE_CLOSED && now >= s_cue.grace_end) s_cue.state = FH1_CUE_MISS;
    if (s_cue.state == FH1_CUE_WAITING || s_cue.state == FH1_CUE_OPEN || s_cue.state == FH1_CUE_CLOSED)
        return s_cue.state == FH1_CUE_OPEN ? (int32_t)s_cue.light : 0;
    if (s_seq.n) {
        int64_t ms = (now - s_seq.t0) / 1000, at = 0;
        for (int i = 0; i < s_seq.n; i++) {
            at += s_seq.st[i].ms;
            if (ms < at) return s_seq.st[i].lights & LIGHTS;
        }
        s_seq.n = 0;
    }
    if (s_blink.times) {
        const int64_t ms = (now - s_blink.t0) / 1000, period = s_blink.on + s_blink.off;
        if (period <= 0 || ms / period >= s_blink.times) s_blink.times = 0;
        else return ms % period < s_blink.on ? (int32_t)s_blink.mask : 0;
    }
    if (s_pat.pattern) return (int32_t)pattern_now((now - s_pat.t0) / 1000);
    return s_base;
}

static bool active(void)
{
    return s_cue.state == FH1_CUE_WAITING || s_cue.state == FH1_CUE_OPEN || s_cue.state == FH1_CUE_CLOSED || s_seq.n ||
           s_blink.times || s_pat.pattern;
}

static void apply(void)
{
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&s_mux);
    const int32_t want = s_dark ? 0 : compose(now);
    s_shown = active() && want > 0 ? (uint32_t)want : 0;
    const bool log = s_cue.state >= FH1_CUE_HIT && !s_cue.logged;
    if (log) s_cue.logged = true;
    const int state = s_cue.state, offset = s_cue.offset;
    taskEXIT_CRITICAL(&s_mux);
    if (want != s_told) {
        fh1_board_lights(want);
        s_told = want;
    }
    if (log) {
        static const char *const names[] = { "", "", "", "", "hit", "early", "late", "wrong button", "missed" };
        ESP_LOGI(TAG, "cue: %s (%+d ms)", state < (int)(sizeof(names) / sizeof(names[0])) ? names[state] : "?", offset);
    }
}

static void tick(void *arg) { apply(); }

static void start_timer(void)
{
    if (!s_timer) {
        const esp_timer_create_args_t a = { .callback = tick, .name = "lights" };
        if (esp_timer_create(&a, &s_timer) != ESP_OK) return;
    }
    if (!esp_timer_is_active(s_timer)) esp_timer_start_periodic(s_timer, 10 * 1000);
}

// A key change, as posted: judged against the cue.
static void on_key(int key, bool pressed)
{
    if (!pressed || !answers(key)) return;
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&s_mux);
    if (s_cue.state == FH1_CUE_WAITING && now >= s_cue.open_at) s_cue.state = FH1_CUE_OPEN;
    switch (s_cue.state) {
    case FH1_CUE_WAITING:                   // before the light: its own button is early; others are the game's
        if (key == s_cue.key) {
            s_cue.state = FH1_CUE_EARLY;
            s_cue.offset = (int)((now - s_cue.open_at) / 1000);
        }
        break;
    case FH1_CUE_OPEN:
        s_cue.state = key == s_cue.key ? FH1_CUE_HIT : FH1_CUE_WRONG;
        s_cue.offset = (int)((now - s_cue.open_at) / 1000);
        break;
    case FH1_CUE_CLOSED:
        if (key == s_cue.key) {
            s_cue.state = FH1_CUE_LATE;
            s_cue.offset = (int)((now - s_cue.open_at) / 1000);
        }
        break;
    default:
        break;
    }
    taskEXIT_CRITICAL(&s_mux);
}

// ── The SDK ──

uint32_t fh1_lights_available(void) { return fh1_board_lights_available(); }

void fh1_lights_set(uint32_t on)
{
    taskENTER_CRITICAL(&s_mux);
    s_base = on & LIGHTS;
    taskEXIT_CRITICAL(&s_mux);
    apply();
}

void fh1_lights_auto(void)
{
    taskENTER_CRITICAL(&s_mux);
    s_base = -1;
    taskEXIT_CRITICAL(&s_mux);
    apply();
}

void fh1_lights_blink(uint32_t lights, int times, int on_ms, int off_ms)
{
    taskENTER_CRITICAL(&s_mux);
    s_blink.mask = lights & LIGHTS;
    s_blink.times = times > 0 ? times : 0;
    s_blink.on = on_ms > 0 ? on_ms : 100;
    s_blink.off = off_ms >= 0 ? off_ms : 100;
    s_blink.t0 = esp_timer_get_time();
    taskEXIT_CRITICAL(&s_mux);
    start_timer();
    apply();
}

void fh1_lights_pattern(uint32_t lights, int pattern)
{
    taskENTER_CRITICAL(&s_mux);
    s_pat.mask = lights & LIGHTS;
    s_pat.pattern = pattern > FH1_LIGHTS_NO_PATTERN && pattern <= FH1_LIGHTS_CHASE ? pattern : FH1_LIGHTS_NO_PATTERN;
    s_pat.t0 = esp_timer_get_time();
    taskEXIT_CRITICAL(&s_mux);
    start_timer();
    apply();
}

void fh1_lights_sequence(const fh1_lights_step_t *steps, int n)
{
    if (n > SEQ_MAX) n = SEQ_MAX;
    taskENTER_CRITICAL(&s_mux);
    s_seq.n = steps && n > 0 ? n : 0;
    if (s_seq.n) memcpy(s_seq.st, steps, n * sizeof(*steps));
    s_seq.t0 = esp_timer_get_time();
    taskEXIT_CRITICAL(&s_mux);
    start_timer();
    apply();
}

void fh1_lights_cue(uint32_t light, uint32_t delay_ms, uint32_t window_ms)
{
    light &= LIGHTS;
    light &= -light;                        // one light: the lowest given
    const int64_t now = esp_timer_get_time();
    if (window_ms < 50) window_ms = 50;
    const uint32_t grace = window_ms / 2 < 150 ? window_ms / 2 : 150;
    taskENTER_CRITICAL(&s_mux);
    s_cue.light = light;
    s_cue.key = key_of(light);
    s_cue.open_at = now + (int64_t)delay_ms * 1000;
    s_cue.close_at = s_cue.open_at + (int64_t)window_ms * 1000;
    s_cue.grace_end = s_cue.close_at + (int64_t)grace * 1000;
    s_cue.state = light ? FH1_CUE_WAITING : FH1_CUE_NONE;
    s_cue.offset = 0;
    s_cue.logged = false;
    taskEXIT_CRITICAL(&s_mux);
    fh1_input_set_hook(on_key);
    start_timer();
    apply();
}

int fh1_lights_cue_result(int *offset_ms)
{
    taskENTER_CRITICAL(&s_mux);
    const int64_t now = esp_timer_get_time();
    compose(now);                           // up to date even between the timer's ticks
    int st = s_cue.state;
    if (offset_ms) *offset_ms = s_cue.offset;
    taskEXIT_CRITICAL(&s_mux);
    return st == FH1_CUE_CLOSED ? FH1_CUE_OPEN : st;   // the grace is the light's, as far as the app can tell
}

void fh1_lights_cue_cancel(void)
{
    taskENTER_CRITICAL(&s_mux);
    s_cue.state = FH1_CUE_NONE;
    taskEXIT_CRITICAL(&s_mux);
    apply();
}

uint32_t fh1_lights_shown(void)
{
    taskENTER_CRITICAL(&s_mux);
    const int32_t want = compose(esp_timer_get_time());
    const uint32_t s = active() && want > 0 ? (uint32_t)want : 0;
    taskEXIT_CRITICAL(&s_mux);
    return s;
}

void lights_dark(bool dark)
{
    s_dark = dark;
    s_told = -2;                            // told again, whatever it was
    apply();
}

// The app is gone: every layer off, the lights back to each lit while held.
void lights_reset(void)
{
    taskENTER_CRITICAL(&s_mux);
    memset(&s_blink, 0, sizeof(s_blink));
    memset(&s_pat, 0, sizeof(s_pat));
    s_seq.n = 0;
    s_cue.state = FH1_CUE_NONE;
    s_base = -1;
    taskEXIT_CRITICAL(&s_mux);
    if (s_timer && esp_timer_is_active(s_timer)) esp_timer_stop(s_timer);
    apply();
}

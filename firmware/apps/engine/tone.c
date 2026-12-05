// Tones for games that beeped (tone.h).
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "fh1_sdk.h"
#include "tone.h"

#ifdef PC_HOST
#define tone_alloc(n) malloc(n)
#define tone_release(p) free(p)
#else
#include "esp_heap_caps.h"
#define tone_alloc(n) heap_caps_malloc((n), MALLOC_CAP_SPIRAM)
#define tone_release(p) heap_caps_free(p)
#endif

#define RATE 22050
#define CACHE 32
enum { K_NOTE, K_SLIDE, K_MELODY };

typedef struct {
    int16_t *pcm;
    uint32_t frames;
    int voice;                         // the last voice it went to (-1 none)
    uint32_t used;                     // when last played (a counter): the oldest goes first
    // what it is
    uint8_t kind, wave, volume;
    int a, b, c;                       // note: hz, ms; slide: hz0, hz1, ms; melody: notes pointer's low bits, n, gap
    const void *ptr;
} entry_t;

static entry_t s_cache[CACHE];
static uint32_t s_clock;
static int s_wave = TONE_SQUARE;
static uint8_t s_volume = 110;

void tone_set(int wave, uint8_t volume)
{
    s_wave = wave;
    s_volume = volume;
}

// One sample of the wave at phase ph (0..1), -1..1.
static float wave_at(int wave, float ph, uint32_t *noise)
{
    switch (wave) {
    case TONE_PULSE: return ph < 0.25f ? 1.0f : -1.0f;
    case TONE_TRIANGLE: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case TONE_NOISE:
        *noise = *noise * 1664525u + 1013904223u;
        return (float)(int32_t)*noise / 2147483648.0f;
    default: return ph < 0.5f ? 1.0f : -1.0f;
    }
}

// From hz0 to hz1 over ms into buf (2 ms in and out, no clicks); frames written.
static uint32_t render(int16_t *buf, int wave, float hz0, float hz1, int ms)
{
    const uint32_t n = (uint32_t)RATE * (uint32_t)ms / 1000, edge = RATE / 500;
    float ph = 0;
    uint32_t noise = 0x1234567;
    float held = 0;
    for (uint32_t i = 0; i < n; i++) {
        const float f = hz0 + (hz1 - hz0) * i / (n ? n : 1);
        const float before = ph;
        ph += f / RATE;
        ph -= floorf(ph);
        // noise: a new value each cycle of the frequency (a lower note is a rougher noise)
        if (wave != TONE_NOISE) held = wave_at(wave, ph, &noise);
        else if (ph < before || i == 0) held = wave_at(wave, ph, &noise);
        float env = 1.0f;
        if (i < edge) env = (float)i / edge;
        if (i + edge > n) env = (float)(n - i) / edge;
        buf[i] = (int16_t)(held * env * 0.3f * 32767.0f);
    }
    return n;
}

// The cached sound like this one, or a slot for it (the oldest not playing; failing that the oldest, stopped).
static entry_t *find(uint8_t kind, int a, int b, int c, const void *ptr, bool *fresh)
{
    entry_t *free_e = NULL, *old = NULL;
    for (int i = 0; i < CACHE; i++) {
        entry_t *e = &s_cache[i];
        if (e->pcm && e->kind == kind && e->wave == s_wave && e->volume == s_volume && e->a == a && e->b == b &&
            e->c == c && e->ptr == ptr) {
            *fresh = false;
            return e;
        }
        if (!e->pcm) {
            if (!free_e) free_e = e;
        } else if (!(e->voice >= 0 && fh1_sfx_playing(e->voice)) && (!old || e->used < old->used)) old = e;
    }
    entry_t *e = free_e ? free_e : old;
    if (!e) {                                          // all playing: the oldest is cut short
        e = &s_cache[0];
        for (int i = 1; i < CACHE; i++)
            if (s_cache[i].used < e->used) e = &s_cache[i];
        if (e->voice >= 0) fh1_sfx_stop(e->voice);
    }
    if (e->pcm) tone_release(e->pcm);
    *e = (entry_t){ .kind = kind, .wave = (uint8_t)s_wave, .volume = s_volume, .a = a, .b = b, .c = c, .ptr = ptr,
                    .voice = -1 };
    *fresh = true;
    return e;
}

static int play(entry_t *e)
{
    if (!e->pcm) return -1;
    e->used = ++s_clock;
    e->voice = fh1_sfx_play(e->pcm, e->frames, RATE, e->volume);
    return e->voice;
}

static int slide(int hz0, int hz1, int ms, uint8_t kind)
{
    if (ms <= 0 || ms > 4000 || hz0 <= 0 || hz1 <= 0) return -1;
    bool fresh;
    entry_t *e = find(kind, hz0, hz1, ms, NULL, &fresh);
    if (fresh) {
        e->pcm = tone_alloc((size_t)RATE * ms / 1000 * sizeof(int16_t) + 2);
        if (e->pcm) e->frames = render(e->pcm, s_wave, (float)hz0, (float)hz1, ms);
    }
    return play(e);
}

int tone_play(int hz, int ms) { return slide(hz, hz, ms, K_NOTE); }
int tone_slide(int hz0, int hz1, int ms) { return slide(hz0, hz1, ms, K_SLIDE); }

int tone_melody(const tone_note_t *notes, int n, int gap_ms)
{
    if (!notes || n <= 0) return -1;
    bool fresh;
    entry_t *e = find(K_MELODY, 0, n, gap_ms, notes, &fresh);
    if (fresh) {
        uint32_t ms = 0;
        for (int i = 0; i < n; i++) ms += notes[i].ms + gap_ms;
        if (ms > 20000) return -1;
        e->pcm = tone_alloc((size_t)RATE * ms / 1000 * sizeof(int16_t) + 2 * n + 2);
        if (!e->pcm) return -1;
        uint32_t at = 0;
        for (int i = 0; i < n; i++) {
            if (notes[i].hz) at += render(e->pcm + at, s_wave, notes[i].hz, notes[i].hz, notes[i].ms);
            else {
                const uint32_t r = (uint32_t)RATE * notes[i].ms / 1000;
                memset(e->pcm + at, 0, r * sizeof(int16_t));
                at += r;
            }
            const uint32_t g = (uint32_t)RATE * gap_ms / 1000;
            memset(e->pcm + at, 0, g * sizeof(int16_t));
            at += g;
        }
        e->frames = at;
    }
    return play(e);
}

void tone_free(void)
{
    for (int i = 0; i < CACHE; i++) {
        if (!s_cache[i].pcm) continue;
        if (s_cache[i].voice >= 0) fh1_sfx_stop(s_cache[i].voice);
        tone_release(s_cache[i].pcm);
        s_cache[i] = (entry_t){ .voice = -1 };
    }
}

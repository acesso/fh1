// Sound effects for packaged apps (SDK 0.7): up to 8 sounds at once, mixed at 44.1 kHz by a task of its own on
// core 0 and played through fh1_audio. The samples are the app's (in its memory); the mixer only reads them, so
// its voices are stopped before the app is unloaded (sfx_shutdown); the system sounds (sfx_play_system: the
// interface's, an app's fh1_sound) are the firmware's and play on. Its stack is 6 KB: the audio driver logs
// (printf) from inside fh1_audio_write and fh1_audio_open, and 3 KB overflowed.
// SDK 0.14 adds one stream: samples the app keeps writing into a ring here (a video's sound), mixed with the voices.
#include <string.h>
#include "fh1_sdk.h"
#include "apps_priv.h"
#include "fh1_audio.h"
#include "fh1_ui.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

#define VOICES 8
#define RATE 44100
#define BLOCK 256                      // frames a pass: 5.8 ms

typedef struct {
    const int16_t *pcm;
    const uint8_t *pcm8;               // unsigned 8-bit samples instead (SDK 0.10: fh1_sfx_play8)
    uint32_t frames;
    uint64_t pos;                      // 32.16 frames (16.16 in 32 bits wrapped after 65 536 frames, 1.5 s: a longer
                                       // sound replayed its start forever)
    uint32_t step;                     // 16.16: rate / RATE
    uint16_t volume;                   // 0..256
    uint32_t serial;                   // changes when the voice is reused (a pass's result is dropped then)
    bool on;
    bool sys;                          // the firmware's samples (the system sounds): they outlive the app
} voice_t;

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static voice_t s_v[VOICES];
static uint32_t s_serial;
static TaskHandle_t s_task;
static volatile bool s_quit;

// The stream (SDK 0.14): a ring of size frames in PSRAM; w and r count frames written and taken (wrapping, compared
// by difference). pos: 16.16 within the frame at r, for rates other than 44.1 kHz (nearest sample, as the voices).
static struct {
    int16_t *ring;
    uint32_t size, w, r, pos, step;
    uint64_t played;                   // frames taken since it opened
    uint16_t volume;
    bool on, paused;
} s_st;

static int ensure_task(void);

// Up to BLOCK frames of the stream added into acc; false when it has nothing to give (closed, paused, run dry).
static bool stream_mix(int32_t *acc)
{
    portENTER_CRITICAL(&s_mux);
    if (!s_st.on || s_st.paused || s_st.w == s_st.r) {
        portEXIT_CRITICAL(&s_mux);
        return false;
    }
    const int16_t *ring = s_st.ring;
    const uint32_t size = s_st.size, w = s_st.w, step = s_st.step;
    const int32_t vol = s_st.volume;
    uint32_t r = s_st.r, pos = s_st.pos;
    portEXIT_CRITICAL(&s_mux);
    // The ring's frames from r to w are the app's to write no more until r moves past them: read outside the lock.
    uint32_t taken = 0;
    for (int i = 0; i < BLOCK && r != w; i++) {
        acc[i] += (ring[r % size] * vol) >> 8;
        pos += step;
        while (pos >= 0x10000 && r != w) {
            pos -= 0x10000;
            r++;
            taken++;
        }
    }
    portENTER_CRITICAL(&s_mux);
    if (s_st.on && s_st.ring == ring) {                    // not closed or flushed meanwhile
        if (s_st.r + taken == r && s_st.w - s_st.r >= taken) {
            s_st.r = r;
            s_st.pos = pos;
            s_st.played += taken;
        }
    }
    portEXIT_CRITICAL(&s_mux);
    return true;
}

static void mixer(void *arg)
{
    static int32_t acc[BLOCK];
    static int16_t out[BLOCK];
    fh1_audio_t *audio = NULL;
    int idle = 0;
    while (!s_quit) {
        voice_t v[VOICES];
        portENTER_CRITICAL(&s_mux);
        memcpy(v, s_v, sizeof(v));
        portEXIT_CRITICAL(&s_mux);
        memset(acc, 0, sizeof(acc));
        int sources = stream_mix(acc) ? 1 : 0;
        for (int k = 0; k < VOICES; k++) {
            if (!v[k].on) continue;
            sources++;
            uint64_t pos = v[k].pos;
            if (v[k].pcm8) {
                for (int i = 0; i < BLOCK; i++) {
                    const uint64_t f = pos >> 16;
                    if (f >= v[k].frames) {
                        v[k].on = false;
                        break;
                    }
                    acc[i] += ((v[k].pcm8[f] - 128) * (int32_t)v[k].volume);   // (<< 8 >> 8)
                    pos += v[k].step;
                }
            } else {
                for (int i = 0; i < BLOCK; i++) {
                    const uint64_t f = pos >> 16;
                    if (f >= v[k].frames) {
                        v[k].on = false;
                        break;
                    }
                    acc[i] += (v[k].pcm[f] * (int32_t)v[k].volume) >> 8;
                    pos += v[k].step;
                }
            }
            v[k].pos = pos;
        }
        portENTER_CRITICAL(&s_mux);
        for (int k = 0; k < VOICES; k++)
            if (s_v[k].serial == v[k].serial && s_v[k].on) {   // not stopped or reused meanwhile
                s_v[k].pos = v[k].pos;
                s_v[k].on = v[k].on;
            }
        portEXIT_CRITICAL(&s_mux);
        if (!sources) {
            if (audio && ++idle > 200) {                       // a second of silence: the output goes back
                fh1_audio_close(audio);
                audio = NULL;
            }
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        idle = 0;
        // Overlapping sounds: a soft limit above 24000 (a quarter of the excess), then a clamp. One sound alone (a
        // stream's music) plays as it is.
        for (int i = 0; i < BLOCK; i++) {
            int32_t a = acc[i];
            if (sources > 1) {
                if (a > 24000) a = 24000 + (a - 24000) / 4;
                else if (a < -24000) a = -24000 + (a + 24000) / 4;
            }
            out[i] = (int16_t)(a > 32767 ? 32767 : a < -32768 ? -32768 : a);
        }
        if (!audio) {
            audio = fh1_audio_open(RATE);
            fh1_audio_set_aux(audio, true);                    // over the music, when it plays, not instead of it
        }
        // The device paces the writes; without one (the null driver) the pass is paced here.
        if (fh1_audio_write(audio, out, BLOCK) != BLOCK) vTaskDelay(pdMS_TO_TICKS(BLOCK * 1000 / RATE));
    }
    if (audio) fh1_audio_close(audio);
    s_task = NULL;
    vTaskDelete(NULL);
}

static int ensure_task(void)
{
    if (s_task) return 0;
    s_quit = false;
    // 4 KB: its deepest use measured 2.3 KB (8 voices, music); it stays in internal RAM (it must not stall).
    if (xTaskCreatePinnedToCore(mixer, "sfx", 4096, NULL, 5, &s_task, 0) != pdPASS) {
        s_task = NULL;
        return -1;
    }
    return 0;
}

static int play(const int16_t *pcm, const uint8_t *pcm8, uint32_t frames, uint32_t rate, uint8_t volume, bool sys)
{
    if (ensure_task() != 0) return -1;
    portENTER_CRITICAL(&s_mux);
    int k = -1;
    uint64_t oldest = 0;
    for (int i = 0; i < VOICES && k < 0; i++)
        if (!s_v[i].on) k = i;
    if (k < 0)                                              // all busy: the one furthest along goes
        for (int i = 0; i < VOICES; i++)
            if (s_v[i].pos >= oldest) {
                oldest = s_v[i].pos;
                k = i;
            }
    s_v[k] = (voice_t){ .pcm = pcm, .pcm8 = pcm8, .frames = frames, .pos = 0, .step = (uint32_t)(((uint64_t)rate << 16) / RATE),
                        .volume = (uint16_t)(volume + (volume >> 7)), .serial = ++s_serial, .on = true, .sys = sys };
    portEXIT_CRITICAL(&s_mux);
    return k;
}

int fh1_sfx_play(const int16_t *pcm, uint32_t frames, uint32_t rate, uint8_t volume)
{
    return pcm && frames && rate ? play(pcm, NULL, frames, rate, volume, false) : -1;
}

int sfx_play_system(const int16_t *pcm, uint32_t frames, uint32_t rate, uint8_t volume)
{
    return pcm && frames && rate ? play(pcm, NULL, frames, rate, volume, true) : -1;
}

int fh1_sfx_play8(const uint8_t *pcm, uint32_t frames, uint32_t rate, uint8_t volume)
{
    return pcm && frames && rate ? play(NULL, pcm, frames, rate, volume, false) : -1;
}

void fh1_sfx_stop(int voice)
{
    if (voice < 0 || voice >= VOICES) return;
    portENTER_CRITICAL(&s_mux);
    s_v[voice].on = false;
    s_v[voice].serial = ++s_serial;
    portEXIT_CRITICAL(&s_mux);
}

// The app's sounds; a system sound plays on (true when one does).
static bool stop_app_voices(void)
{
    bool sys = false;
    portENTER_CRITICAL(&s_mux);
    for (int k = 0; k < VOICES; k++) {
        if (s_v[k].on && s_v[k].sys) {
            sys = true;
            continue;
        }
        s_v[k].on = false;
        s_v[k].serial = ++s_serial;
    }
    portEXIT_CRITICAL(&s_mux);
    return sys;
}

void fh1_sfx_stop_all(void) { stop_app_voices(); }

// SDK 0.15: a game's event in the system's voice (fh1_ui makes the samples, in the theme's voice).
void fh1_sound(int what) { fh1_ui_event_sound(what); }

bool fh1_sfx_playing(int voice)
{
    if (voice < 0 || voice >= VOICES) return false;
    portENTER_CRITICAL(&s_mux);
    const bool on = s_v[voice].on;
    portEXIT_CRITICAL(&s_mux);
    return on;
}

// ── The stream (SDK 0.14) ──

bool fh1_sfx_stream_open(uint32_t rate, uint32_t buffer_ms)
{
    if (!rate || rate > 96000) return false;
    fh1_sfx_stream_close();
    if (buffer_ms < 50) buffer_ms = 50;
    if (buffer_ms > 2000) buffer_ms = 2000;
    const uint32_t size = (uint32_t)((uint64_t)rate * buffer_ms / 1000);
    int16_t *ring = heap_caps_malloc((size_t)size * 2, MALLOC_CAP_SPIRAM);
    if (!ring) return false;
    if (ensure_task() != 0) {
        heap_caps_free(ring);
        return false;
    }
    portENTER_CRITICAL(&s_mux);
    s_st = (typeof(s_st)){ .ring = ring, .size = size, .step = (uint32_t)(((uint64_t)rate << 16) / RATE), .volume = 256,
                           .on = true };
    portEXIT_CRITICAL(&s_mux);
    return true;
}

uint32_t fh1_sfx_stream_room(void)
{
    portENTER_CRITICAL(&s_mux);
    const uint32_t room = s_st.on ? s_st.size - (s_st.w - s_st.r) : 0;
    portEXIT_CRITICAL(&s_mux);
    return room;
}

uint32_t fh1_sfx_stream_write(const int16_t *pcm, uint32_t frames)
{
    if (!pcm) return 0;
    portENTER_CRITICAL(&s_mux);
    if (!s_st.on) {
        portEXIT_CRITICAL(&s_mux);
        return 0;
    }
    int16_t *ring = s_st.ring;
    const uint32_t size = s_st.size, w = s_st.w, room = size - (w - s_st.r);
    portEXIT_CRITICAL(&s_mux);
    const uint32_t n = frames < room ? frames : room;
    // The free part of the ring is the app's alone: the mixer reads only up to w.
    const uint32_t at = w % size, first = n < size - at ? n : size - at;
    memcpy(ring + at, pcm, (size_t)first * 2);
    memcpy(ring, pcm + first, (size_t)(n - first) * 2);
    portENTER_CRITICAL(&s_mux);
    if (s_st.on && s_st.ring == ring && s_st.w == w) s_st.w = w + n;
    portEXIT_CRITICAL(&s_mux);
    return n;
}

uint64_t fh1_sfx_stream_played(void)
{
    portENTER_CRITICAL(&s_mux);
    const uint64_t p = s_st.played;
    portEXIT_CRITICAL(&s_mux);
    return p;
}

void fh1_sfx_stream_volume(uint8_t volume)
{
    portENTER_CRITICAL(&s_mux);
    s_st.volume = (uint16_t)(volume + (volume >> 7));
    portEXIT_CRITICAL(&s_mux);
}

void fh1_sfx_stream_pause(bool paused)
{
    portENTER_CRITICAL(&s_mux);
    s_st.paused = paused;
    portEXIT_CRITICAL(&s_mux);
}

void fh1_sfx_stream_flush(void)
{
    portENTER_CRITICAL(&s_mux);
    s_st.r = s_st.w;
    s_st.pos = 0;
    portEXIT_CRITICAL(&s_mux);
}

void fh1_sfx_stream_close(void)
{
    portENTER_CRITICAL(&s_mux);
    int16_t *ring = s_st.ring;
    s_st.on = false;
    s_st.ring = NULL;
    s_st.w = s_st.r = 0;
    portEXIT_CRITICAL(&s_mux);
    if (!ring) return;
    // A pass may still be reading it: one block's time (5.8 ms) and then some.
    if (s_task) vTaskDelay(pdMS_TO_TICKS(20));
    heap_caps_free(ring);
}

void sfx_shutdown(void)
{
    const bool sys = stop_app_voices();   // a system sound (an app's goodbye) plays on: the mixer stays for it
    fh1_sfx_stream_close();
    if (!s_task || sys) return;
    s_quit = true;
    // A pass reads the app's samples for at most a block: wait for the task to end (up to 100 ms).
    for (int i = 0; i < 20 && s_task; i++) vTaskDelay(pdMS_TO_TICKS(5));
}

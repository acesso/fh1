// The audio.out class. The handle does not bind to a device: each call looks up the ready
// device, so a device that goes away mid-game turns the handle into the null driver and back.
//
// Sounds over another stream: a handle marked as a side stream (fh1_audio_set_aux: the apps' sound effects) does not
// take the output while another stream plays (the music player, written within the last 80 ms): its frames wait in
// a small ring, and the stream that plays adds them to its own as it writes, resampled to its rate. The output keeps
// one writer and one clock (two writers took turns block by block and switched the clock between their rates: the
// music broke up under every sound). With nothing else playing, a side stream writes to the output itself.
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "fh1_audio.h"
#include "fh1_settings.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

struct fh1_audio {
    uint32_t rate;
    uint8_t volume;
    bool aux;                      // a side stream: mixed into the stream that plays, when one does
};

#define AUX_N 1024                 // frames waiting at most (23 ms at 44.1 kHz); a power of two (wrapping counters)
#define MAIN_GAP_US 80000          // another stream plays: it wrote within this
#define AUX_WAIT_US 60000          // a side stream waits this long at most for room
static int16_t s_aux[AUX_N];       // mono frames
static uint32_t s_aux_w, s_aux_r;  // frames put in, taken out
static uint32_t s_aux_rate = 44100, s_aux_frac;   // 16.16: between s_aux_r and the next frame
static portMUX_TYPE s_aux_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile int64_t s_main_us = -MAIN_GAP_US;

static bool main_playing(void) { return esp_timer_get_time() - s_main_us < MAIN_GAP_US; }

// A side stream's frames into the ring, waiting a little for room (the playing stream takes them at its pace).
static size_t aux_put(fh1_audio_t *a, const int16_t *f, size_t count)
{
    size_t done = 0;
    const int64_t t0 = esp_timer_get_time();
    while (done < count) {
        portENTER_CRITICAL(&s_aux_mux);
        s_aux_rate = a->rate ? a->rate : 44100;
        const uint32_t room = AUX_N - (s_aux_w - s_aux_r);
        const size_t k = count - done < room ? count - done : room;
        for (size_t i = 0; i < k; i++) s_aux[(s_aux_w + i) % AUX_N] = f[done + i];
        s_aux_w += (uint32_t)k;
        portEXIT_CRITICAL(&s_aux_mux);
        done += k;
        if (done < count) {
            if (!main_playing() || esp_timer_get_time() - t0 > AUX_WAIT_US) break;
            vTaskDelay(1);
        }
    }
    return done;
}

// The waiting side frames added into n frames of the playing stream (stereo: L, R pairs), at its rate.
static void aux_mix(int16_t *buf, size_t n, bool stereo, uint32_t rate)
{
    if (!rate) return;
    portENTER_CRITICAL(&s_aux_mux);
    uint32_t r = s_aux_r, avail = s_aux_w - r, frac = s_aux_frac;
    const uint32_t step = (uint32_t)(((uint64_t)s_aux_rate << 16) / rate);
    const int ch = stereo ? 2 : 1;
    for (size_t i = 0; i < n && avail; i++) {
        const int32_t x = s_aux[r % AUX_N];
        for (int c = 0; c < ch; c++) {
            int32_t v = buf[i * ch + c] + x;
            if (v > 24000) v = 24000 + (v - 24000) / 4;          // a soft limit, then a clamp (as the sound mixer)
            else if (v < -24000) v = -24000 + (v + 24000) / 4;
            buf[i * ch + c] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        frac += step;
        const uint32_t adv = frac >> 16;
        frac &= 0xffff;
        if (adv >= avail) r += avail, avail = 0, frac = 0;
        else r += adv, avail -= adv;
    }
    s_aux_r = r;
    s_aux_frac = frac;
    portEXIT_CRITICAL(&s_aux_mux);
}

static bool aux_waiting(void) { return s_aux_w != s_aux_r; }

void fh1_audio_set_aux(fh1_audio_t *a, bool aux)
{
    if (a) a->aux = aux;
}

static fh1_audio_t s_fallback;     // handed out when out of memory: open never returns NULL

static char s_out[16];             // the output chosen in Inputs and outputs ("" = the first ready one)
static bool s_out_loaded;

// The chosen output when it is ready, else the first ready one.
static const fh1_audio_ops_t *ready_ops(fh1_device_t **dev)
{
    if (!s_out_loaded) {
        fh1_settings_get_str("audio", "out", s_out, sizeof(s_out));
        s_out_loaded = true;
    }
    fh1_device_t *d = s_out[0] ? fh1_dev_find(s_out) : NULL;
    if (!d || d->state != FH1_DEV_READY || strncmp(d->cls, "audio.out", 9) != 0) d = fh1_dev_ready_of_class("audio.out");
    *dev = d;
    return d ? (const fh1_audio_ops_t *)d->drv->ops : NULL;
}

void fh1_audio_set_output(const char *dev_id)
{
    snprintf(s_out, sizeof(s_out), "%s", dev_id ? dev_id : "");
    s_out_loaded = true;
    fh1_settings_set_str("audio", "out", s_out);
}

const char *fh1_audio_output(void)
{
    fh1_device_t *d;
    ready_ops(&d);
    return s_out;
}

fh1_audio_t *fh1_audio_open(uint32_t sample_rate)
{
    fh1_audio_t *a = calloc(1, sizeof(*a));
    if (!a) a = &s_fallback;
    a->rate = sample_rate;
    a->volume = 70;
    return a;
}

// Another stream's frames with the waiting side frames added, a piece at a time (frames: mono, or L, R pairs).
static int write_mixed(fh1_audio_t *a, const int16_t *frames, size_t count, bool stereo,
                       int (*out)(fh1_audio_t *a, const int16_t *f, size_t n))
{
    enum { PIECE = 64 };
    int16_t m[PIECE * 2];
    const int ch = stereo ? 2 : 1;
    size_t done = 0;
    while (done < count) {
        const size_t n = count - done < PIECE ? count - done : PIECE;
        memcpy(m, frames + done * ch, n * ch * sizeof(int16_t));
        aux_mix(m, n, stereo, a->rate);
        const int w = out(a, m, n);
        if (w < 0) return done ? (int)done : w;
        done += (size_t)w;
        if ((size_t)w < n) break;
    }
    return (int)done;
}

static int out_mono(fh1_audio_t *a, const int16_t *frames, size_t count)
{
    fh1_device_t *d;
    const fh1_audio_ops_t *ops = ready_ops(&d);
    if (!a || !ops || !ops->write) return FH1_UNAVAILABLE;
    return ops->write(d, frames, count, a->rate);
}

static int out_stereo(fh1_audio_t *a, const int16_t *lr, size_t count);

int fh1_audio_write(fh1_audio_t *a, const int16_t *frames, size_t count)
{
    if (!a) return FH1_UNAVAILABLE;
    if (a->aux) {
        if (main_playing()) {                                   // mixed into the stream that plays
            const size_t put = aux_put(a, frames, count);
            if (put == count || main_playing()) return (int)put;
            frames += put, count -= put;                        // it stopped meanwhile: the rest straight out
        }
        portENTER_CRITICAL(&s_aux_mux);
        s_aux_r = s_aux_w;                                      // nothing left over for the next stream
        portEXIT_CRITICAL(&s_aux_mux);
        return out_mono(a, frames, count);
    }
    s_main_us = esp_timer_get_time();
    return aux_waiting() ? write_mixed(a, frames, count, false, out_mono) : out_mono(a, frames, count);
}

int fh1_audio_write_stereo(fh1_audio_t *a, const int16_t *lr, size_t count)
{
    if (!a) return FH1_UNAVAILABLE;
    if (!a->aux) {
        s_main_us = esp_timer_get_time();
        if (aux_waiting()) return write_mixed(a, lr, count, true, out_stereo);
    }
    return out_stereo(a, lr, count);
}

static int out_stereo(fh1_audio_t *a, const int16_t *lr, size_t count)
{
    fh1_device_t *d;
    const fh1_audio_ops_t *ops = ready_ops(&d);
    if (!a || !ops) return FH1_UNAVAILABLE;
    if (ops->write_stereo) return ops->write_stereo(d, lr, count, a->rate);
    if (!ops->write) return FH1_UNAVAILABLE;
    // A mono-only device: mix down in small pieces.
    int16_t m[128];
    size_t done = 0;
    while (done < count) {
        size_t n = count - done < 128 ? count - done : 128;
        for (size_t i = 0; i < n; i++) m[i] = (int16_t)(((int)lr[2 * (done + i)] + lr[2 * (done + i) + 1]) / 2);
        int w = ops->write(d, m, n, a->rate);
        if (w <= 0) break;
        done += w;
        if ((size_t)w < n) break;
    }
    return (int)done;
}

void fh1_audio_set_volume(fh1_audio_t *a, uint8_t pct)
{
    fh1_device_t *d;
    const fh1_audio_ops_t *ops = ready_ops(&d);
    if (!a) return;
    a->volume = pct;
    if (ops && ops->set_volume) ops->set_volume(d, pct);
}

bool fh1_audio_available(void) { return fh1_dev_ready_of_class("audio.out") != NULL; }

uint8_t fh1_audio_master_volume(void) { return fh1_settings_get_u8("audio", "vol", 70); }

void fh1_audio_preview_volume(uint8_t pct)
{
    fh1_device_t *d;
    const fh1_audio_ops_t *ops = ready_ops(&d);
    if (ops && ops->set_volume) ops->set_volume(d, pct > 100 ? 100 : pct);
}

void fh1_audio_set_master_volume(uint8_t pct)
{
    if (pct > 100) pct = 100;
    fh1_settings_set_u8("audio", "vol", pct);
    fh1_audio_preview_volume(pct);
}

fh1_audio_channels_t fh1_audio_channels(void)
{
    return (fh1_audio_channels_t)(fh1_settings_get_u8("audio", "chan", FH1_AUDIO_STEREO) % FH1_AUDIO_CHANNEL_MODES);
}

bool fh1_audio_in_available(void)
{
    fh1_device_t *d;
    const fh1_audio_ops_t *ops = ready_ops(&d);
    uint32_t rate;
    return ops && ops->read && ops->read(d, NULL, 0, 0, &rate) >= 0;
}

int fh1_audio_in_read(int16_t *lr, size_t count, uint32_t timeout_ms, uint32_t *rate)
{
    fh1_device_t *d;
    const fh1_audio_ops_t *ops = ready_ops(&d);
    uint32_t r = 0;
    const int n = ops && ops->read ? ops->read(d, lr, count, timeout_ms, &r) : -1;
    if (rate) *rate = r;
    return n;
}

bool fh1_audio_is_mono(void)
{
    fh1_device_t *d;
    const fh1_audio_ops_t *ops = ready_ops(&d);
    return ops && ops->is_mono && ops->is_mono(d);
}

void fh1_audio_set_channels(fh1_audio_channels_t mode)
{
    fh1_settings_set_u8("audio", "chan", (uint8_t)(mode % FH1_AUDIO_CHANNEL_MODES));
    fh1_device_t *d;
    const fh1_audio_ops_t *ops = ready_ops(&d);
    if (ops && ops->set_channels) ops->set_channels(d, mode % FH1_AUDIO_CHANNEL_MODES);
}

void fh1_audio_close(fh1_audio_t *a)
{
    if (a && a != &s_fallback) free(a);
}

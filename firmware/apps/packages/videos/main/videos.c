// Vídeos: plays .fhv videos (firmware/tools/fh1video.py makes them) from the SD card's videos/ folder, or from
// /int/videos. Full screen: the list, then the video.
//
// A video is Motion JPEG with its sound: every frame a JPEG (JPEGDEC decodes it straight into a picture) carrying
// the samples heard while it shows. The sound goes ahead into the firmware's sound stream (SDK 0.14, 1.5 s of it);
// the frames wait in a queue, and each is shown when the stream's clock reaches it. A frame that comes too late is
// dropped (the sound never waits for the picture). Without sound, the clock is fh1_millis.
//
// List: up/down choose, red or Start play (from where it was left), blue from the start, yellow leave.
// Playing: red or Start pause, left/right 10 s back/on, L1/R1 a minute, up/down the volume, blue the bar, yellow
// back to the list. Where each video was left is kept per user (posicoes.txt in the app's data folder).
//
// Development commands: "play N" (the list's Nth, from 0), "stats" (logs the playing numbers; they are also
// logged every 10 s while playing), "simd 0" / "simd 1" (the S3's vector colour conversion off / on again).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include "fh1_sdk.h"
#include "fhv.h"
#include "jpeg.h"

#define RGB(r, g, b) (uint16_t)((((r) & 0xf8) << 8) | (((g) & 0xfc) << 3) | ((b) >> 3))
#define BIT(k) (1u << (k))

#define MAX_FILES 64
#define QUEUE 48                       // frames read ahead (the sound is ahead by as much)
#define STREAM_MS 1500
#define LATENCY 1764                   // samples between the stream's count and the speaker (~40 ms)
#define PRIME 12                       // frames read before the sound starts
#define READ_MS 8                      // reading ahead, at most, per frame (a slow card must not hold the picture)
#define OSD_MS 3000
#define SCREEN_MS 20                   // from a decoded picture to the glass, on average (the LCD takes 31 ms a frame)

static const char *const s_dirs[] = { "/sd/videos", "/int/videos" };

typedef struct {
    char path[128];
    const char *name;                  // the file's name (in path)
    char title[81];
    uint32_t frames, ms;
    uint32_t pos;                      // the frame it was left at (0: the start)
} file_t;

static file_t s_files[MAX_FILES];
static int s_nfiles, s_sel, s_top;

typedef struct {
    uint32_t frame, len;
    uint8_t *data;
} slot_t;

static struct {
    bool on;
    file_t *file;
    fhv_t v;
    uint8_t *arena;
    slot_t q[QUEUE];
    int qh, qn;
    int16_t *pcm;
    uint32_t pcm_max;
    bool pending, eof, failed;
    uint32_t p_samples, p_len;         // a record's header read, its sound waiting for room
    uint16_t *pic;                     // the last frame decoded (v.w wide, whole 16-row blocks), 16-byte aligned
    void *pic_mem;                     // its allocation
    bool have_pic;
    uint32_t shown;                    // its frame
    uint64_t base, played0;            // the clock: frame `base` (in samples) when the stream had played played0
    uint32_t ms0, paused_ms;           // without sound
    bool paused, priming, sound;
    uint32_t osd_until, saved_at;
    bool dirty;                        // the screen needs drawing again
    // numbers for the log
    uint32_t st_t, st_shown, st_dropped, st_dec, st_dec_max;
    uint64_t st_played, chk_played;
    uint32_t st_play_ms, chk_ms;
} P;

static uint8_t s_volume = 255;
static uint32_t s_keys_prev, s_hold_t, s_last_ms;
static int s_hold_key = -1;
static char s_msg[96];
static uint32_t s_dec_avg;             // decoding a frame, ms (a running average, kept from video to video; 0: none yet)
static bool s_list_dirty = true;

// ── Where each video was left (per user) ──

static void pos_path(char *out, size_t n) { snprintf(out, n, "%s/posicoes.txt", fh1_app_data_dir()); }

static void pos_load(void)
{
    char path[160], line[160];
    pos_path(path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        char *sp = strchr(line, ' ');
        if (!sp) continue;
        *sp = 0;
        char *name = sp + 1, *nl = strchr(name, '\n');
        if (nl) *nl = 0;
        for (int i = 0; i < s_nfiles; i++)
            if (!strcmp(s_files[i].name, name)) s_files[i].pos = (uint32_t)atol(line);
    }
    fclose(f);
}

static void pos_save(void)
{
    char path[160];
    pos_path(path, sizeof(path));
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < s_nfiles; i++)
        if (s_files[i].pos) fprintf(f, "%lu %s\n", (unsigned long)s_files[i].pos, s_files[i].name);
    fclose(f);
}

// ── The list ──

static int by_title(const void *a, const void *b) { return strcasecmp(((const file_t *)a)->title, ((const file_t *)b)->title); }

static void scan(void)
{
    s_nfiles = 0;
    for (size_t d = 0; d < sizeof(s_dirs) / sizeof(s_dirs[0]); d++) {
        DIR *dir = opendir(s_dirs[d]);
        if (!dir) continue;
        struct dirent *e;
        while ((e = readdir(dir)) != NULL && s_nfiles < MAX_FILES) {
            const size_t l = strlen(e->d_name);
            if (l < 5 || strcasecmp(e->d_name + l - 4, ".fhv") != 0) continue;
            file_t *f = &s_files[s_nfiles];
            if (snprintf(f->path, sizeof(f->path), "%s/%s", s_dirs[d], e->d_name) >= (int)sizeof(f->path)) continue;
            fhv_t v;
            if (!fhv_open(&v, f->path, false)) continue;
            f->name = strrchr(f->path, '/') + 1;
            snprintf(f->title, sizeof(f->title), "%s", v.title[0] ? v.title : f->name);
            f->frames = v.frames;
            f->ms = fhv_ms_of(&v, v.frames);
            f->pos = 0;
            fhv_close(&v);
            s_nfiles++;
        }
        closedir(dir);
    }
    qsort(s_files, s_nfiles, sizeof(file_t), by_title);
    for (int i = 0; i < s_nfiles; i++) s_files[i].name = strrchr(s_files[i].path, '/') + 1;
    pos_load();
}

static void fmt_time(char *out, size_t n, uint32_t ms)
{
    const uint32_t s = ms / 1000;
    if (s >= 3600) snprintf(out, n, "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    else snprintf(out, n, "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}

static void fill(uint16_t *px, int w, int h, int x, int y, int rw, int rh, uint16_t c)
{
    for (int j = y < 0 ? 0 : y; j < y + rh && j < h; j++)
        for (int i = x < 0 ? 0 : x; i < x + rw && i < w; i++) px[j * w + i] = c;
}

static int text_w(const char *t)
{
    int n = 0;
    for (; *t; t++)
        if ((*t & 0xc0) != 0x80) n++;            // UTF-8: one glyph per character
    return n * 8;
}

// A title cut to fit max_w pixels (UTF-8 kept whole), "..." at the end when cut.
static void fit(char *out, size_t n, const char *t, int max_w)
{
    snprintf(out, n, "%s", t);
    if (text_w(out) <= max_w) return;
    size_t l = strlen(out);
    while (l > 0 && text_w(out) + 24 > max_w) {
        do l--;
        while (l > 0 && (out[l] & 0xc0) == 0x80);
        out[l] = 0;
    }
    strlcat(out, "...", n);
}

#define ROW_H 20
#define LIST_Y 30
static int rows_fit(int h) { return (h - LIST_Y - 18) / ROW_H; }

static void hint(uint16_t *px, int w, int h, int *x, int y, int key, const char *t)
{
    *x = fh1_px_key(px, w, h, *x, y, key) + 3;
    *x = fh1_px_text(px, w, h, *x, y + 2, t, 0xa8b4cc, 1) + 10;
}

static void draw_list(uint16_t *px, int w, int h)
{
    fill(px, w, h, 0, 0, w, h, RGB(14, 16, 24));
    fh1_px_text(px, w, h, 8, 6, "Vídeos", 0xffffff, 2);
    if (!s_nfiles) {
        fh1_px_text(px, w, h, 8, 50, "Nenhum vídeo.", 0xe0e0e8, 1);
        fh1_px_text(px, w, h, 8, 70, "Copie arquivos .fhv para a pasta", 0xa8b4cc, 1);
        fh1_px_text(px, w, h, 8, 82, "videos do cartão SD.", 0xa8b4cc, 1);
        fh1_px_text(px, w, h, 8, 102, "No computador, o fh1video.py", 0xa8b4cc, 1);
        fh1_px_text(px, w, h, 8, 114, "converte qualquer vídeo.", 0xa8b4cc, 1);
    }
    const int n = rows_fit(h);
    if (s_sel < s_top) s_top = s_sel;
    if (s_sel >= s_top + n) s_top = s_sel - n + 1;
    for (int i = 0; i < n && s_top + i < s_nfiles; i++) {
        const file_t *f = &s_files[s_top + i];
        const int y = LIST_Y + i * ROW_H;
        const bool sel = s_top + i == s_sel;
        if (sel) fill(px, w, h, 4, y - 3, w - 8, ROW_H - 2, RGB(40, 64, 110));
        char t[96], d[16];
        fmt_time(d, sizeof(d), f->ms);
        const int dw = text_w(d);
        fit(t, sizeof(t), f->title, w - 24 - dw - 12);
        fh1_px_text(px, w, h, 10, y, t, sel ? 0xffffff : 0xd8dce8, 1);
        fh1_px_text(px, w, h, w - 10 - dw, y, d, 0x9fb0d0, 1);
        if (f->pos && f->frames) {                       // where it was left
            const int bw = w - 20, done = (int)((uint64_t)bw * f->pos / f->frames);
            fill(px, w, h, 10, y + 11, bw, 2, RGB(60, 66, 84));
            fill(px, w, h, 10, y + 11, done, 2, RGB(230, 70, 60));
        }
    }
    if (s_msg[0]) fh1_px_text(px, w, h, 8, h - 30, s_msg, 0xffb060, 1);
    int x = 8;
    if (s_nfiles) {
        hint(px, w, h, &x, h - 15, FH1_KEY_RED, "ver");
        hint(px, w, h, &x, h - 15, FH1_KEY_BLUE, "do início");
    }
    hint(px, w, h, &x, h - 15, FH1_KEY_YELLOW, "sair");
}

// ── Playing ──

static void play_stop(bool keep_pos);

static uint64_t clock_now(void)
{
    if (P.sound) {
        const uint64_t played = fh1_sfx_stream_played() - P.played0;
        return P.base + (played > LATENCY ? played - LATENCY : 0);
    }
    const uint32_t ms = P.paused || P.priming ? P.paused_ms : fh1_millis() - P.ms0;
    return P.base + (uint64_t)ms * 44100 / 1000;
}

static void queue_clear(void)
{
    P.qh = P.qn = 0;
    P.pending = false;
}

// Read ahead: records into the queue, their sound into the stream, while both have room and for READ_MS at most
// (as long as it takes while priming).
static void read_ahead(void)
{
    const uint32_t t0 = fh1_millis();
    while (P.qn < QUEUE && !P.eof && (P.priming || fh1_millis() - t0 < READ_MS)) {
        if (!P.pending) {
            if (!fhv_next(&P.v, &P.p_samples, &P.p_len)) {
                P.eof = true;
                break;
            }
            if (P.p_samples > P.pcm_max || P.p_len > P.v.largest || !P.p_len) {
                P.eof = P.failed = true;
                break;
            }
            P.pending = true;
        }
        if (P.sound && P.p_samples > fh1_sfx_stream_room()) break;
        slot_t *s = &P.q[(P.qh + P.qn) % QUEUE];
        if (!fhv_read(&P.v, P.pcm, P.p_samples * 2) || !fhv_read(&P.v, s->data, P.p_len)) {
            P.eof = P.failed = true;
            break;
        }
        if (P.sound) fh1_sfx_stream_write(P.pcm, P.p_samples);
        s->frame = P.v.next - 1;
        s->len = P.p_len;
        P.qn++;
        P.pending = false;
    }
}

static void start_clock(void)
{
    P.priming = false;
    P.played0 = P.chk_played = fh1_sfx_stream_played();
    P.ms0 = fh1_millis() - P.paused_ms;
    P.chk_ms = fh1_millis();
    if (P.sound) fh1_sfx_stream_pause(P.paused);
}

// To frame (or the indexed frame before it): the queue and the waiting sound dropped, read again from there.
static void seek_to(int64_t frame)
{
    if (frame < 0) frame = 0;
    if (frame >= P.v.frames) frame = P.v.frames - 1;
    const int32_t at = fhv_seek(&P.v, (uint32_t)frame);
    if (at < 0) return;
    queue_clear();
    P.eof = false;
    if (P.sound) {
        fh1_sfx_stream_pause(true);
        fh1_sfx_stream_flush();
    }
    P.base = fhv_sample_of(&P.v, (uint32_t)at);
    P.paused_ms = 0;
    P.have_pic = false;
    P.priming = true;
    P.osd_until = fh1_millis() + OSD_MS;
}

static bool play_start(file_t *f, bool from_start)
{
    memset(&P, 0, sizeof(P));
    P.file = f;
    if (!fhv_open(&P.v, f->path, true)) {
        snprintf(s_msg, sizeof(s_msg), "Não foi possível abrir %.40s", f->name);
        return false;
    }
    P.pcm_max = P.v.rate ? (uint32_t)((uint64_t)P.v.rate * P.v.fps_den / P.v.fps_num) + 2 : 0;
    const int rows = (P.v.h + 15) & ~15;
    P.pic_mem = malloc((size_t)P.v.w * rows * 2 + 512 + 15);
    P.pic = P.pic_mem ? (uint16_t *)(((uintptr_t)P.pic_mem + 15) & ~(uintptr_t)15) : NULL;
    P.arena = malloc((size_t)QUEUE * P.v.largest);
    P.pcm = P.pcm_max ? malloc(P.pcm_max * 2) : NULL;
    if (!P.pic || !P.arena || (P.pcm_max && !P.pcm) || !vjpeg_init()) {
        snprintf(s_msg, sizeof(s_msg), "Sem memória para este vídeo.");
        play_stop(true);
        return false;
    }
    for (int i = 0; i < QUEUE; i++) P.q[i].data = P.arena + (size_t)i * P.v.largest;
    P.sound = P.v.rate && fh1_sfx_stream_open(P.v.rate, STREAM_MS);
    if (P.sound) fh1_sfx_stream_volume(s_volume);
    P.on = true;
    s_msg[0] = 0;
    fh1_keep_awake(true);
    seek_to(from_start || f->pos + P.v.step >= P.v.frames ? 0 : f->pos);
    P.st_t = fh1_millis();
    P.saved_at = fh1_millis();
    return true;
}

static void play_stop(bool keep_pos)
{
    if (P.file) {
        P.file->pos = keep_pos && P.have_pic && P.shown > 0 ? P.shown : 0;
        pos_save();
    }
    if (P.sound) fh1_sfx_stream_close();
    fh1_keep_awake(false);
    fhv_close(&P.v);
    free(P.pic_mem);
    free(P.arena);
    free(P.pcm);
    vjpeg_free();
    memset(&P, 0, sizeof(P));
    s_list_dirty = true;
}

static void log_stats(void)
{
    const uint32_t dt = fh1_millis() - P.st_t;
    if (!dt) return;
    // The sound's gaps: playing time it did not fill (a few ms either way: the mixer takes 6 ms blocks).
    const int32_t gaps = P.sound ? (int32_t)P.st_play_ms - (int32_t)(P.st_played * 1000 / P.v.rate) : 0;
    fh1_log("videos: %s: frame %lu/%lu, %lu.%lu fps shown, %lu dropped, decode %lu ms avg (max %lu), sound gaps %ld ms",
            P.file ? P.file->name : "-", (unsigned long)P.shown, (unsigned long)P.v.frames,
            (unsigned long)(P.st_shown * 1000 / dt), (unsigned long)(P.st_shown * 10000 / dt % 10),
            (unsigned long)P.st_dropped, (unsigned long)(P.st_shown ? P.st_dec / P.st_shown : 0),
            (unsigned long)P.st_dec_max, (long)(gaps > 0 ? gaps : 0));
    P.st_t = fh1_millis();
    P.st_shown = P.st_dropped = P.st_dec = P.st_dec_max = 0;
    P.st_play_ms = 0;
    P.st_played = 0;
}

static void draw_osd(uint16_t *px, int w, int h)
{
    const uint32_t total = fhv_ms_of(&P.v, P.v.frames), now = fhv_ms_of(&P.v, P.shown);
    fill(px, w, h, 0, h - 22, w, 22, RGB(8, 10, 16));
    char a[16], b[16], line[40];
    fmt_time(a, sizeof(a), now);
    fmt_time(b, sizeof(b), total);
    snprintf(line, sizeof(line), "%s / %s", a, b);
    fh1_px_text(px, w, h, 6, h - 18, P.paused ? "||" : ">", 0xffffff, 1);
    fh1_px_text(px, w, h, 30, h - 18, line, 0xe0e4f0, 1);
    char vol[12];
    snprintf(vol, sizeof(vol), "vol %d", (s_volume * 100 + 127) / 255);
    fh1_px_text(px, w, h, w - 6 - text_w(vol), h - 18, vol, 0x9fb0d0, 1);
    const int bw = w - 12, done = total ? (int)((uint64_t)bw * now / total) : 0;
    fill(px, w, h, 6, h - 6, bw, 3, RGB(60, 66, 84));
    fill(px, w, h, 6, h - 6, done, 3, RGB(230, 70, 60));
    char t[96];
    fit(t, sizeof(t), P.file->title, w - 12);
    fill(px, w, h, 0, 0, w, 14, RGB(8, 10, 16));
    fh1_px_text(px, w, h, 6, 3, t, 0xffffff, 1);
}

static void compose(uint16_t *px, int w, int h)
{
    const int x0 = (w - P.v.w) / 2, y0 = (h - P.v.h) / 2;
    if (y0 > 0) {
        memset(px, 0, (size_t)w * y0 * 2);
        memset(px + (size_t)(y0 + P.v.h) * w, 0, (size_t)w * (h - y0 - P.v.h) * 2);
    }
    for (int y = 0; y < P.v.h; y++) {
        uint16_t *d = px + (size_t)(y0 + y) * w;
        if (x0 > 0) {
            memset(d, 0, x0 * 2);
            memset(d + x0 + P.v.w, 0, (w - x0 - P.v.w) * 2);
        }
        if (P.have_pic) memcpy(d + x0, P.pic + (size_t)y * P.v.w, P.v.w * 2);
        else memset(d + x0, 0, P.v.w * 2);
    }
    if (P.paused || fh1_millis() < P.osd_until || P.priming) draw_osd(px, w, h);
}

static void toggle_pause(void)
{
    P.paused = !P.paused;
    if (P.sound && !P.priming) fh1_sfx_stream_pause(P.paused);
    if (!P.sound && !P.priming) {
        if (P.paused) P.paused_ms = fh1_millis() - P.ms0;
        else P.ms0 = fh1_millis() - P.paused_ms;
    }
    fh1_keep_awake(!P.paused);
    if (P.paused && P.file) {                               // left on pause: kept where it is
        P.file->pos = P.shown;
        pos_save();
    }
    P.dirty = true;
}

static int play_frame(uint16_t *px, int w, int h, uint32_t edge, uint32_t keys)
{
    const int32_t fps = (int32_t)((P.v.fps_num + P.v.fps_den / 2) / P.v.fps_den);
    if (edge & BIT(FH1_KEY_YELLOW)) {
        play_stop(true);
        return FH1_FRAME_SHOW;
    }
    if (edge & (BIT(FH1_KEY_RED) | BIT(FH1_KEY_START))) toggle_pause();
    int64_t jump = 0;
    if (edge & BIT(FH1_KEY_LEFT)) jump = -10;
    if (edge & BIT(FH1_KEY_RIGHT)) jump = 10;
    if (edge & BIT(FH1_KEY_L1)) jump = -60;
    if (edge & BIT(FH1_KEY_R1)) jump = 60;
    // Held left or right: on every 0.3 s after half a second.
    const int held = keys & BIT(FH1_KEY_LEFT) ? FH1_KEY_LEFT : keys & BIT(FH1_KEY_RIGHT) ? FH1_KEY_RIGHT : -1;
    if (held != s_hold_key) s_hold_key = held, s_hold_t = fh1_millis() + 500;
    else if (held >= 0 && fh1_millis() >= s_hold_t) {
        jump = held == FH1_KEY_LEFT ? -10 : 10;
        s_hold_t = fh1_millis() + 300;
    }
    if (jump) {
        const uint32_t from = P.have_pic ? P.shown : (uint32_t)(P.base * P.v.fps_num / ((P.v.rate ? P.v.rate : 44100) * (uint64_t)P.v.fps_den));
        // A step back lands on the index entry before; one more step so 10 s back is felt even near an entry.
        seek_to((int64_t)from + jump * fps + (jump < 0 ? 0 : (int64_t)P.v.step - 1));
    }
    if (edge & (BIT(FH1_KEY_UP) | BIT(FH1_KEY_DOWN))) {
        const int v = s_volume + (edge & BIT(FH1_KEY_UP) ? 26 : -26);
        s_volume = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        if (P.sound) fh1_sfx_stream_volume(s_volume);
        char t[8];
        snprintf(t, sizeof(t), "%d", s_volume);
        fh1_setting_set("volume", t);
        P.osd_until = fh1_millis() + OSD_MS;
    }
    if (edge & BIT(FH1_KEY_BLUE)) P.osd_until = fh1_millis() < P.osd_until ? 0 : fh1_millis() + OSD_MS;
    if (edge) P.dirty = true;

    read_ahead();
    if (P.priming && (P.qn >= PRIME || P.eof)) start_clock();
    // The sound's gaps (the card too slow): the time spent playing against the sound played, for the log.
    {
        const uint64_t played = P.sound ? fh1_sfx_stream_played() : 0;
        if (P.sound && !P.paused && !P.priming && !P.eof) {
            P.st_play_ms += fh1_millis() - P.chk_ms;
            P.st_played += played - P.chk_played;
        }
        P.chk_ms = fh1_millis();
        P.chk_played = played;
    }
    // The frame due: the last one whose time has come (the ones before it are dropped); the first at once after a
    // start or a jump. Picked ahead by what decoding and the screen take, so it shows as its sound is heard.
    const uint64_t t = clock_now();
    const uint64_t ahead = (uint64_t)(s_dec_avg + SCREEN_MS) * (P.v.rate ? P.v.rate : 44100) / 1000;
    int pick = -1;
    if (P.qn && !P.have_pic) pick = 0;
    else
        for (int i = 0; i < P.qn && !P.paused; i++) {
            if (fhv_sample_of(&P.v, P.q[(P.qh + i) % QUEUE].frame) > t + ahead) break;
            pick = i;
        }
    if (pick >= 0) {
        slot_t *s = &P.q[(P.qh + pick) % QUEUE];
        const uint32_t t0 = fh1_millis();
        if (vjpeg_decode(s->data, (int)s->len, P.pic, P.v.w)) {
            P.have_pic = true;
            P.shown = s->frame;
            P.dirty = true;
        }
        const uint32_t dec = fh1_millis() - t0;
        P.st_dec += dec;
        if (dec > P.st_dec_max) P.st_dec_max = dec;
        s_dec_avg = s_dec_avg ? (s_dec_avg * 3 + dec + 2) / 4 : dec;
        P.st_shown++;
        P.st_dropped += pick;
        P.qh = (P.qh + pick + 1) % QUEUE;
        P.qn -= pick + 1;
    }
    // The OSD's time moves once a second while it shows.
    static uint32_t osd_sec;
    if ((P.paused || fh1_millis() < P.osd_until) && fhv_ms_of(&P.v, P.shown) / 1000 != osd_sec) {
        osd_sec = fhv_ms_of(&P.v, P.shown) / 1000;
        P.dirty = true;
    }
    static bool osd_was;
    const bool osd = P.paused || P.priming || fh1_millis() < P.osd_until;
    if (osd != osd_was) P.dirty = true;
    osd_was = osd;
    if (fh1_millis() - P.st_t >= 10000 && !P.paused) log_stats();
    if (!P.paused && fh1_millis() - P.saved_at >= 60000) {     // where it is, now and then (a switch-off keeps it)
        P.saved_at = fh1_millis();
        P.file->pos = P.shown;
        pos_save();
    }
    // The end: everything shown and heard. The stream's count stops when it runs dry, a speaker's delay short of the
    // last sample (and short of more when a read failed): with sound, the end is the stream drained.
    const bool heard = P.sound ? fh1_sfx_stream_room() >= (uint32_t)((uint64_t)P.v.rate * STREAM_MS / 1000)
                               : t >= fhv_sample_of(&P.v, P.v.frames);
    if (P.eof && !P.qn && !P.priming && !P.paused && heard) {
        if (P.failed) snprintf(s_msg, sizeof(s_msg), "Erro ao ler %.40s", P.file->name);
        play_stop(P.failed);
        return FH1_FRAME_SHOW;
    }
    if (!P.dirty) return FH1_FRAME_SAME;
    P.dirty = false;
    compose(px, w, h);
    return FH1_FRAME_SHOW;
}

// ── The frame ──

static void command(const char *cmd)
{
    int n;
    if (sscanf(cmd, "play %d", &n) == 1 && n >= 0 && n < s_nfiles) {
        if (P.on) play_stop(true);
        s_sel = n;
        play_start(&s_files[n], false);
    } else if (sscanf(cmd, "simd %d", &n) == 1) {         // the S3's vector colour conversion, to compare
        vjpeg_simd(n != 0);
        fh1_log("videos: vector colour conversion %s", n ? "on" : "off");
    } else if (!strcmp(cmd, "stats")) {
        if (P.on) log_stats();
        else fh1_log("videos: not playing; %d videos", s_nfiles);
    } else {
        fh1_log("videos: not understood: %s", cmd);
    }
}

static int frame(uint16_t *px, int w, int h, uint32_t dt_ms, void *user)
{
    (void)dt_ms, (void)user;
    char cmd[48];
    while (fh1_dev_command(cmd, sizeof(cmd))) command(cmd);
    uint32_t keys = 0;
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (k != FH1_KEY_MENU && fh1_input_is_down(k)) keys |= BIT(k);
    const uint32_t edge = keys & ~s_keys_prev;
    s_keys_prev = keys;
    s_last_ms = fh1_millis();
    if (P.on) return play_frame(px, w, h, edge, keys);

    if (edge & BIT(FH1_KEY_YELLOW)) return FH1_FRAME_END;
    if (s_nfiles) {
        if (edge & BIT(FH1_KEY_UP)) s_sel = (s_sel + s_nfiles - 1) % s_nfiles, s_list_dirty = true;
        if (edge & BIT(FH1_KEY_DOWN)) s_sel = (s_sel + 1) % s_nfiles, s_list_dirty = true;
        if (edge & (BIT(FH1_KEY_RED) | BIT(FH1_KEY_START) | BIT(FH1_KEY_BLUE))) {
            if (play_start(&s_files[s_sel], (edge & BIT(FH1_KEY_BLUE)) != 0)) return play_frame(px, w, h, 0, keys);
            s_list_dirty = true;
        }
    }
    if (!s_list_dirty) return FH1_FRAME_SAME;
    s_list_dirty = false;
    draw_list(px, w, h);
    return FH1_FRAME_SHOW;
}

static void closed(void *user)
{
    (void)user;
    if (P.on) play_stop(true);
    fh1_app_exit();
}

int app_main(int argc, char *argv[])
{
    (void)argc, (void)argv;
    char v[8];
    if (fh1_setting_get("volume", v, sizeof(v))) s_volume = (uint8_t)atoi(v);
    scan();
    for (int k = 0; k <= FH1_KEY_R1; k++)
        if (k != FH1_KEY_MENU && fh1_input_is_down(k)) s_keys_prev |= BIT(k);
    if (!fh1_screen_open(10, frame, closed, NULL)) fh1_ui_message("Vídeos", "Não foi possível usar a tela.");
    return 0;
}

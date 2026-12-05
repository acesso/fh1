// Vídeos on the PC, for checking the player without an FH1: the SDK stubbed (the FH1's 8 x 8 font for text), the
// sound stream played by a simulated mixer (44.1 samples a millisecond), the app driven by a script, screenshots saved
// as BMP files. Reading the card costs time as on the FH1 (10 MB/s, on the player's own core); so can decoding.
//
//   make -C host && host/host SCRIPT SDDIR OUTDIR        (from the package's folder; see host/Makefile, host/suite.sh)
//
// SDDIR stands for the card (/sd): its videos/ folder holds the .fhv files. Script lines:
//   key KEY            press and release (UP DOWN LEFT RIGHT RED YELLOW BLUE GREEN START SELECT L1 R1)
//   hold KEY MS        held for MS
//   wait MS            time passes
//   shot NAME          the screen to OUTDIR/NAME.bmp
//   cmd TEXT           a development command ("play 0", "stats")
//   decode MS          what decoding a frame costs from now on (0: nothing)
//   card KBPS          the card's speed in KB/s (10000: the FH1's SDMMC, as it starts)
//   sync [MAX]         the picture against the sound since the last "sync": every frame shown is timed against when
//                      its first sample reached the speaker (synth.py's videos carry the frame's number in every
//                      sample); prints the frames shown and the lag (ms; positive: the picture late). With MAX, the
//                      run stops (exit 3) when a lag is over MAX ms either way. Not counted: the first picture after
//                      a start or a jump (shown before its sound) and the first after a pause (its sound was already
//                      in the speaker when the pause came)
//   expect WHAT        stop the run (exit 3) unless: playing, list, awake, asleep, ended (the app left)
// Lines starting with # are comments. Every allocation has guard bytes on both sides, checked when it is freed and
// after every frame: a write outside one stops the run (on the FH1 it would corrupt memory and crash later).
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fh1_sdk.h"

#include "font.inc"                      // glyph_bitmap[], from firmware/components/fh1_ui/fh1_font8.c
static const uint8_t *glyph(uint32_t cp)
{
    if (cp >= 0x20 && cp <= 0x7E) return &glyph_bitmap[(cp - 0x20) * 8];
    if (cp >= 0xA0 && cp <= 0xFF) return &glyph_bitmap[(95 + cp - 0xA0) * 8];
    return &glyph_bitmap[0];
}

#define W 320
#define H 240
#define TICK 10                          // the screen's period (videos.c opens it at 10 ms)
#define LATENCY_MS 40                    // from the mixer to the speaker (videos.c's LATENCY: 1764 samples)
#define SCREEN_MS 20                     // from a decoded picture to the glass, on average (the LCD: 31 ms a frame)

static uint32_t s_ms, s_keys;
static fh1_frame_fn s_frame;
static void (*s_closed)(void *);
static void *s_user;
static const char *s_out = ".", *s_sd = ".";
static char s_data[512];
static bool s_awake, s_ended;
static uint32_t s_decode_ms, s_card_kbps = 10000;
static bool s_in_frame;
static uint16_t s_px[W * H];
static int s_shows;
int app_main(int argc, char *argv[]);

uint32_t fh1_millis(void) { return s_ms; }
void fh1_log(const char *f, ...) { va_list ap; va_start(ap, f); printf("[%6.2f s] ", s_ms / 1000.0); vprintf(f, ap); va_end(ap); printf("\n"); }
void fh1_keep_awake(bool on) { s_awake = on; }
void fh1_ui_message(const char *a, const char *b) { printf("message: %s: %s\n", a, b); }
void fh1_app_exit(void) {}
const char *fh1_app_data_dir(void) { return s_data; }
bool fh1_input_is_down(int k) { return s_keys & (1u << k); }
bool fh1_screen_open(uint32_t p, fh1_frame_fn f, void (*c)(void *), void *u) { (void)p; s_frame = f; s_closed = c; s_user = u; return true; }

static char s_cmd[8][64];
static int s_ncmd;
bool fh1_dev_command(char *out, size_t n)
{
    if (!s_ncmd) return false;
    snprintf(out, n, "%s", s_cmd[0]);
    memmove(s_cmd[0], s_cmd[1], sizeof(s_cmd[0]) * (size_t)--s_ncmd);
    return true;
}

static char s_set_k[8][32], s_set_v[8][128];
bool fh1_setting_get(const char *key, char *value, size_t n)
{
    for (int i = 0; i < 8; i++)
        if (!strcmp(s_set_k[i], key)) return snprintf(value, n, "%s", s_set_v[i]) >= 0;
    return false;
}
bool fh1_setting_set(const char *key, const char *value)
{
    for (int i = 0; i < 8; i++)
        if (!s_set_k[i][0] || !strcmp(s_set_k[i], key)) {
            snprintf(s_set_k[i], sizeof(s_set_k[i]), "%s", key);
            snprintf(s_set_v[i], sizeof(s_set_v[i]), "%s", value);
            return true;
        }
    return false;
}

int fh1_px_text(uint16_t *px, int w, int h, int x, int y, const char *text, uint32_t rgb, int scale)
{
    const uint16_t c = (uint16_t)(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
    if (scale < 1) scale = 1;
    for (const unsigned char *p = (const unsigned char *)text; *p && x < w;) {
        uint32_t cp = *p++;
        if ((cp & 0xE0) == 0xC0 && *p) cp = ((cp & 0x1F) << 6) | (*p++ & 0x3F);
        const uint8_t *g = glyph(cp);
        for (int gy = 0; gy < 8 * scale; gy++)
            for (int gx = 0; gx < 8 * scale; gx++)
                if (g[gy / scale] & (0x80 >> (gx / scale)) && x + gx >= 0 && x + gx < w && y + gy >= 0 && y + gy < h)
                    px[(y + gy) * w + x + gx] = c;
        x += 8 * scale;
    }
    return x;
}

int fh1_px_key(uint16_t *px, int w, int h, int x, int y, int key)
{
    static const uint32_t caps[4] = { 0xe5302c, 0xf4c21f, 0x2f6fe8, 0x2fb36a };
    const bool face = key >= FH1_KEY_RED && key <= FH1_KEY_GREEN;
    const int cw = face ? 11 : 13;
    const uint32_t bg = face ? caps[key - FH1_KEY_RED] : 0xf2f2f2;
    const uint16_t f = (uint16_t)(((bg >> 8) & 0xF800) | ((bg >> 5) & 0x07E0) | ((bg >> 3) & 0x001F));
    for (int yy = 0; yy < 11; yy++)
        for (int xx = 0; xx < cw; xx++) {
            const int cx = xx < 5 ? 5 : xx > cw - 6 ? cw - 6 : xx, dx = 2 * (xx - cx), dy = 2 * yy - 10;
            if (dx * dx + dy * dy <= 121 && x + xx >= 0 && x + xx < w && y + yy >= 0 && y + yy < h)
                px[(y + yy) * w + x + xx] = dx * dx + dy * dy > 81 ? 0x0841 : f;
        }
    return x + cw;
}

// ── Guarded allocations (host/Makefile wraps malloc, calloc, realloc and free) ──

void *__real_malloc(size_t n);
void __real_free(void *p);
#define GUARD 64
#define MAX_LIVE 4096
static uint8_t *s_live[MAX_LIVE];
static void guard_fail(const uint8_t *b, const char *where)
{
    fprintf(stderr, "WRITE OUTSIDE AN ALLOCATION of %zu bytes (%s), at %.2f s\n", *(const size_t *)b, where,
            fh1_millis() / 1000.0);
    exit(2);
}
static void guard_check(const uint8_t *b)
{
    const size_t n = *(const size_t *)b;
    for (int i = sizeof(size_t); i < GUARD; i++)
        if (b[i] != 0xA5) guard_fail(b, "before it");
    for (int i = 0; i < GUARD; i++)
        if (b[GUARD + n + i] != 0xA5) guard_fail(b, "after it");
}
static void guard_all(void)
{
    for (int i = 0; i < MAX_LIVE; i++)
        if (s_live[i]) guard_check(s_live[i]);
}
void *__wrap_malloc(size_t n)
{
    uint8_t *b = __real_malloc(n + 2 * GUARD);
    if (!b) return NULL;
    memset(b, 0xA5, GUARD);
    memset(b + GUARD, 0x5A, n);                            // not zero: reading memory never written shows
    memset(b + GUARD + n, 0xA5, GUARD);
    *(size_t *)b = n;
    for (int i = 0; i < MAX_LIVE; i++)
        if (!s_live[i]) {
            s_live[i] = b;
            break;
        }
    return b + GUARD;
}
void __wrap_free(void *p)
{
    if (!p) return;
    uint8_t *b = (uint8_t *)p - GUARD;
    guard_check(b);
    for (int i = 0; i < MAX_LIVE; i++)
        if (s_live[i] == b) s_live[i] = NULL;
    __real_free(b);
}
void *__wrap_calloc(size_t n, size_t size)
{
    void *p = __wrap_malloc(n * size);
    if (p) memset(p, 0, n * size);
    return p;
}
void *__wrap_realloc(void *old, size_t n)
{
    void *p = __wrap_malloc(n);
    if (p && old) {
        const size_t was = *(size_t *)((uint8_t *)old - GUARD);
        memcpy(p, old, was < n ? was : n);
        __wrap_free(old);
    }
    return p;
}

// ── The card: /sd is SDDIR; reads cost time ──

FILE *__real_fopen(const char *path, const char *mode);
DIR *__real_opendir(const char *path);
size_t __real_fread(void *p, size_t size, size_t n, FILE *f);
static const char *card_path(const char *path, char *buf, size_t n)
{
    if (!strncmp(path, "/sd/", 4)) {
        snprintf(buf, n, "%s/%s", s_sd, path + 4);
        return buf;
    }
    if (!strncmp(path, "/int/", 5)) {
        snprintf(buf, n, "%s/no-internal-storage/%s", s_out, path + 5);
        return buf;
    }
    return path;
}
FILE *__wrap_fopen(const char *path, const char *mode) { char b[1024]; return __real_fopen(card_path(path, b, sizeof(b)), mode); }
DIR *__wrap_opendir(const char *path) { char b[1024]; return __real_opendir(card_path(path, b, sizeof(b))); }
static uint64_t s_read_bytes;
size_t __wrap_fread(void *p, size_t size, size_t n, FILE *f)
{
    const size_t got = __real_fread(p, size, n, f);
    if (s_in_frame && s_card_kbps) {
        static uint64_t carry;                            // whole milliseconds, the rest kept
        carry += (uint64_t)got * size;
        s_read_bytes += (uint64_t)got * size;
        const uint64_t per_ms = s_card_kbps;               // bytes a millisecond
        s_ms += (uint32_t)(carry / per_ms);
        carry %= per_ms;
    }
    return got;
}

// ── The sound stream, played by a simulated mixer ──

static struct {
    int16_t *ring;
    uint32_t size, w, r;
    uint64_t played;
    uint8_t volume;
    bool on, paused;
} st;
static uint32_t s_mixed_to;              // the mixer has taken the sound due up to this time (ms)
static int64_t s_first_heard[1 << 16];  // when each frame's first sample reached the speaker (ms), -1: not yet

static void settle(bool final);
bool fh1_sfx_stream_open(uint32_t rate, uint32_t buffer_ms)
{
    settle(true);
    if (rate != 44100) {
        printf("host: only 44.1 kHz streams (asked %u)\n", rate);
        return false;
    }
    free(st.ring);
    memset(&st, 0, sizeof(st));
    st.size = rate * buffer_ms / 1000;
    st.ring = calloc(st.size, 2);
    st.volume = 255;
    st.on = true;
    s_mixed_to = s_ms;
    return st.ring != NULL;
}
uint32_t fh1_sfx_stream_room(void) { return st.on ? st.size - (st.w - st.r) : 0; }
uint32_t fh1_sfx_stream_write(const int16_t *pcm, uint32_t frames)
{
    const uint32_t room = fh1_sfx_stream_room(), n = frames < room ? frames : room;
    for (uint32_t i = 0; i < n; i++) st.ring[(st.w + i) % st.size] = pcm[i];
    st.w += n;
    return n;
}
uint64_t fh1_sfx_stream_played(void) { return st.played; }
void fh1_sfx_stream_volume(uint8_t v) { st.volume = v; }
static bool s_resumed;
void fh1_sfx_stream_pause(bool p)
{
    if (st.paused && !p) s_resumed = true;
    st.paused = p;
}
void fh1_sfx_stream_flush(void)
{
    st.r = st.w;
    settle(true);
}
void fh1_sfx_stream_close(void)
{
    settle(true);
    free(st.ring);
    memset(&st, 0, sizeof(st));
}

static void mix_to(uint32_t ms)
{
    if (ms <= s_mixed_to) return;
    // 44.1 samples a millisecond: the samples due between s_mixed_to and ms
    const uint64_t from = (uint64_t)s_mixed_to * 441 / 10, to = (uint64_t)ms * 441 / 10;
    for (uint64_t s = from; s < to; s++) {
        if (!st.on || st.paused || st.w == st.r) continue;
        const int16_t v = st.ring[st.r % st.size];
        if (v >= 1000 && v < 1000 + (1 << 16) && s_first_heard[v - 1000] < 0)
            s_first_heard[v - 1000] = (int64_t)(s * 10 / 441) + LATENCY_MS;
        st.r++;
        st.played++;
    }
    s_mixed_to = ms;
}

// ── Frames shown: which frame of which file (by the JPEG's bytes), and when ──

typedef struct { uint64_t hash; uint32_t frame; } known_t;
static known_t *s_known;
static size_t s_nknown;
static uint64_t fnv(const uint8_t *d, int n)
{
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < n; i++) h = (h ^ d[i]) * 1099511628211ull;
    return h;
}
static int by_hash(const void *a, const void *b)
{
    const uint64_t x = ((const known_t *)a)->hash, y = ((const known_t *)b)->hash;
    return x < y ? -1 : x > y;
}
// The JPEGs of every .fhv on the card, by hash (a frame's number from its bytes; synth.py's frames all differ).
static void learn(void)
{
    char dir[1024];
    snprintf(dir, sizeof(dir), "%s/videos", s_sd);
    DIR *d = __real_opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        const size_t l = strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".fhv")) continue;
        char path[2048];
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        FILE *f = __real_fopen(path, "rb");
        uint8_t hd[128], r[8];
        if (!f || __real_fread(hd, 1, 128, f) != 128) goto next;
        const uint32_t frames = hd[20] | hd[21] << 8 | hd[22] << 16 | (uint32_t)hd[23] << 24;
        for (uint32_t k = 0; k < frames && __real_fread(r, 1, 8, f) == 8; k++) {
            const uint32_t ns = r[0] | r[1] << 8 | r[2] << 16 | (uint32_t)r[3] << 24;
            const uint32_t nj = r[4] | r[5] << 8 | r[6] << 16 | (uint32_t)r[7] << 24;
            fseek(f, (long)ns * 2, SEEK_CUR);
            uint8_t *j = malloc(nj);
            if (!j || __real_fread(j, 1, nj, f) != nj) {
                free(j);
                break;
            }
            s_known = realloc(s_known, (s_nknown + 1) * sizeof(known_t));
            s_known[s_nknown++] = (known_t){ fnv(j, (int)nj), k };
            free(j);
        }
    next:
        if (f) fclose(f);
    }
    closedir(d);
    qsort(s_known, s_nknown, sizeof(known_t), by_hash);
}

typedef struct { uint32_t frame, at; bool resumed; } shown_t;
static shown_t s_shown[1 << 16];
static int s_back;                      // jumps back seen
static uint32_t s_prev_frame;
static int s_nshown;
bool __real_vjpeg_decode(const uint8_t *data, int len, uint16_t *px, int pitch);
bool __wrap_vjpeg_decode(const uint8_t *data, int len, uint16_t *px, int pitch)
{
    const bool ok = __real_vjpeg_decode(data, len, px, pitch);
    s_ms += s_decode_ms;
    known_t key = { fnv(data, len), 0 };
    const known_t *k = bsearch(&key, s_known, s_nknown, sizeof(known_t), by_hash);
    if (k && s_nshown < (1 << 16)) {
        if (k->frame < s_prev_frame) s_back++;
        s_prev_frame = k->frame;
        s_shown[s_nshown++] = (shown_t){ k->frame, s_ms + SCREEN_MS, s_resumed };
    }
    s_resumed = false;
    if (!ok) printf("host: a JPEG did not decode (%d bytes)\n", len);
    return ok;
}

// Frames shown are timed against their sound once it is heard; a flush (a jump) or a new stream starts afresh, the
// frames shown and never heard counted apart.
static int s_lag[1 << 16], s_nlag, s_unheard, s_resumed_n;
static void settle(bool final)
{
    int keep = 0;
    for (int i = 0; i < s_nshown; i++) {
        const shown_t *sh = &s_shown[i];
        if (sh->resumed) s_resumed_n++;
        else if (s_first_heard[sh->frame] >= 0) {
            if (s_nlag < (1 << 16)) s_lag[s_nlag++] = (int)((int64_t)sh->at - s_first_heard[sh->frame]);
        } else if (final) s_unheard++;
        else s_shown[keep++] = *sh;
    }
    s_nshown = keep;
    if (final)
        for (size_t i = 0; i < sizeof(s_first_heard) / sizeof(s_first_heard[0]); i++) s_first_heard[i] = -1;
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static bool sync_report(int max)
{
    settle(false);
    int *lag = s_lag, n = s_nlag, late = 0, early = 0;
    qsort(lag, n, sizeof(int), cmp_int);
    for (int i = 0; i < n; i++) late += lag[i] > 45, early += lag[i] < -5;
    printf("sync: %d frames timed (%d shown before a jump took their sound, %d first after a pause, %d jumps back); "
           "lag ms: min %d, median %d, 95%% %d, max %d; %d over 45 ms late, %d early\n", n, s_unheard, s_resumed_n,
           s_back, n ? lag[0] : 0, n ? lag[n / 2] : 0, n ? lag[n * 95 / 100] : 0, n ? lag[n - 1] : 0, late, early);
    const bool ok = !max || !n || (lag[n - 1] <= max && lag[0] >= -max);
    s_nlag = s_unheard = s_resumed_n = s_back = 0;
    return ok;
}

// ── Running it ──

static void ticks(uint32_t ms)
{
    // As the firmware's screen task: a frame every TICK ms (xTaskDelayUntil); a late one waits a millisecond only.
    static uint32_t wake;
    const uint32_t until = s_ms + ms;
    if (wake < s_ms) wake = s_ms;
    while (s_ms < until && !s_ended) {
        wake += TICK;
        if (wake > s_ms) s_ms = wake;
        else wake = ++s_ms;
        mix_to(s_ms);
        s_in_frame = true;
        const int r = s_frame(s_px, W, H, TICK, s_user);
        s_in_frame = false;
        mix_to(s_ms);                                      // the time the frame took
        guard_all();
        if (r == FH1_FRAME_SHOW) s_shows++;
        if (r == FH1_FRAME_END) {
            printf("[%6.2f s] the app left\n", s_ms / 1000.0);
            s_ended = true;
            s_closed(s_user);
        }
    }
}

static void shot(const char *name)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s.bmp", s_out, name);
    FILE *f = __real_fopen(path, "wb");
    if (!f) return;
    const int row = W * 3, size = 54 + row * H;
    uint8_t hd[54] = { 'B', 'M', (uint8_t)size, (uint8_t)(size >> 8), (uint8_t)(size >> 16), 0, 0, 0, 0, 0, 54, 0, 0, 0,
                       40, 0, 0, 0, W & 255, W >> 8, 0, 0, H & 255, H >> 8, 0, 0, 1, 0, 24 };
    fwrite(hd, 1, 54, f);
    for (int y = H - 1; y >= 0; y--)
        for (int x = 0; x < W; x++) {
            const uint16_t v = s_px[y * W + x];
            const uint8_t bgr[3] = { (uint8_t)((v & 31) << 3), (uint8_t)(((v >> 5) & 63) << 2), (uint8_t)((v >> 11) << 3) };
            fwrite(bgr, 1, 3, f);
        }
    fclose(f);
}

static int key_of(const char *k)
{
    static const char *names[] = { "UP", "DOWN", "LEFT", "RIGHT", "RED", "YELLOW", "BLUE", "GREEN", "START", "SELECT",
                                   "MENU", "L1", "R1" };
    for (int i = 0; i < 13; i++)
        if (!strcmp(k, names[i])) return i;
    fprintf(stderr, "no key %s\n", k);
    exit(1);
}

int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "host SCRIPT SDDIR OUTDIR\n");
        return 1;
    }
    s_sd = argv[2];
    s_out = argv[3];
    snprintf(s_data, sizeof(s_data), "%s", s_out);
    FILE *sc = __real_fopen(argv[1], "r");
    if (!sc) return 1;
    for (size_t i = 0; i < sizeof(s_first_heard) / sizeof(s_first_heard[0]); i++) s_first_heard[i] = -1;
    learn();
    app_main(0, NULL);
    if (!s_frame) return 1;
    ticks(30);
    char line[256];
    int lineno = 0;
    while (fgets(line, sizeof(line), sc)) {
        lineno++;
        char cmd[32] = "", a[64] = "";
        int n = 0;
        if (line[0] == '#' || sscanf(line, "%31s", cmd) != 1) continue;
        if (s_ended && strcmp(cmd, "expect") && strcmp(cmd, "sync")) {
            fprintf(stderr, "line %d: the app has left\n", lineno);
            return 3;
        }
        if (!strcmp(cmd, "key") && sscanf(line, "%*s %63s", a) == 1) {
            s_keys = 1u << key_of(a);
            ticks(60);
            s_keys = 0;
            ticks(60);
        } else if (!strcmp(cmd, "hold") && sscanf(line, "%*s %63s %d", a, &n) == 2) {
            s_keys = 1u << key_of(a);
            ticks((uint32_t)n);
            s_keys = 0;
            ticks(20);
        } else if (!strcmp(cmd, "wait") && sscanf(line, "%*s %d", &n) == 1) ticks((uint32_t)n);
        else if (!strcmp(cmd, "shot") && sscanf(line, "%*s %63s", a) == 1) shot(a);
        else if (!strcmp(cmd, "cmd")) {
            char *t = line + 4;
            t[strcspn(t, "\n")] = 0;
            if (s_ncmd < 8) snprintf(s_cmd[s_ncmd++], sizeof(s_cmd[0]), "%.63s", t);
            ticks(20);
        } else if (!strcmp(cmd, "decode") && sscanf(line, "%*s %d", &n) == 1) s_decode_ms = (uint32_t)n;
        else if (!strcmp(cmd, "card") && sscanf(line, "%*s %d", &n) == 1) s_card_kbps = (uint32_t)n;
        else if (!strcmp(cmd, "sync")) {
            n = 0;
            sscanf(line, "%*s %d", &n);
            if (!sync_report(n)) {
                fprintf(stderr, "line %d: a lag over %d ms\n", lineno, n);
                return 3;
            }
        }
        else if (!strcmp(cmd, "expect") && sscanf(line, "%*s %63s", a) == 1) {
            const bool playing = st.on || s_awake;
            const bool ok = !strcmp(a, "playing") ? playing && !s_ended
                          : !strcmp(a, "list") ? !playing && !s_ended
                          : !strcmp(a, "awake") ? s_awake
                          : !strcmp(a, "asleep") ? !s_awake
                          : !strcmp(a, "ended") ? s_ended : false;
            if (!ok) {
                fprintf(stderr, "line %d: expected %s at %.2f s\n", lineno, a, s_ms / 1000.0);
                return 3;
            }
        } else {
            fprintf(stderr, "line %d? %s", lineno, line);
            return 1;
        }
    }
    printf("host: %.1f s simulated, %d screens shown, %.1f MB read\n", s_ms / 1000.0, s_shows, s_read_bytes / 1e6);
    return 0;
}

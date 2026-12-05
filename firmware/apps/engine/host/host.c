// A full-screen game on the PC, shared by the games that use it (host.mk): the SDK stubbed (the FH1's own 8 x 8 font
// for text, its mixer for sound), the game driven by a script, screenshots as BMP files, its sound as a WAV file.
//
//   make -C host && host/host SCRIPT OUTDIR       (from the package's folder; its host/Makefile includes host.mk)
//
// Script lines (a frame is the period the game asked for):
//   key K            K pressed for 2 frames, then 6 frames let go (K: UP DOWN LEFT RIGHT RED YELLOW BLUE GREEN
//                    START SELECT MENU L1 R1; A B X Y are RED YELLOW BLUE GREEN)
//   hold K N         K held for N frames      down K / up K: held until let go (several at once)
//   wait N           N frames                 ms N: about N milliseconds of frames
//   shot NAME        OUTDIR/NAME.bmp           stick X Y: player 1's left stick (-512..511; 0 0 lets go)
//   user NAME        player 1's user (their saves and records are their own)
//   pad fh1|xbox|nintendo|ps                   the controller's style for the key icons
//   dev TEXT         a development command for the game (fh1_dev_command)
//   cues N           the next N light cues hit a third of the way into their window, then missed (-1: all hit)
//   expect-sound S   fails the run unless the game played the system sound S (START, WIN...) since the last check
//   seed N           srand(N)
//   anything else    the game's own (host_command, when it has one), or an error
// Lines starting with # are comments. The frame buffer has guard zones around it: a frame that writes outside it
// stops the run (exit 2; on the FH1 that write would corrupt memory and crash later, somewhere else). A frame that
// returns FH1_FRAME_END ends it (exit 0). sounds.txt in OUTDIR lists the system sounds played, with their times.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "fh1_sdk.h"

// A game's own script commands and report (weak: a game without them has none).
__attribute__((weak)) bool host_command(const char *line) { (void)line; return false; }

#include "font.inc"                      // glyph_bitmap[], from firmware/components/fh1_ui/fh1_font8.c
static const uint8_t *glyph(uint32_t cp)
{
    if (cp >= 0x20 && cp <= 0x7E) return &glyph_bitmap[(cp - 0x20) * 8];
    if (cp >= 0xA0 && cp <= 0xFF) return &glyph_bitmap[(95 + cp - 0xA0) * 8];
    return &glyph_bitmap[0];
}

static uint32_t s_ms, s_keys, s_period = 33;
static fh1_frame_fn s_frame;
static void (*s_closed)(void *);
static void *s_user;
static const char *s_dir = ".";
static FILE *s_sounds;

uint32_t fh1_millis(void) { return s_ms; }
uint32_t fh1_sdk_version(void) { return (FH1_SDK_MAJOR << 16) | FH1_SDK_MINOR; }
const char *fh1_app_id(void) { return "host"; }
void fh1_keep_awake(bool on) { (void)on; }
bool fh1_input_is_down(int k) { return k != FH1_KEY_MENU && (s_keys & (1u << k)); }

// ── Settings and saves, per user, in memory ──
static char s_player[24] = "surya";
#define SLOTS 32
static struct { char user[24], name[32]; char *data; int len; } s_state[SLOTS];
static struct { char user[24], key[32], value[128]; } s_set[SLOTS];

bool fh1_user(int player, char *name, size_t n)
{
    if (player || !s_player[0]) return false;
    snprintf(name, n, "%s", s_player);
    return true;
}
bool fh1_setting_get(const char *key, char *value, size_t n)
{
    for (int i = 0; i < SLOTS; i++)
        if (!strcmp(s_set[i].user, s_player) && !strcmp(s_set[i].key, key)) return snprintf(value, n, "%s", s_set[i].value) >= 0;
    return false;
}
bool fh1_setting_set(const char *key, const char *value)
{
    for (int i = 0; i < SLOTS; i++)
        if (!s_set[i].key[0] || (!strcmp(s_set[i].user, s_player) && !strcmp(s_set[i].key, key))) {
            snprintf(s_set[i].user, sizeof(s_set[i].user), "%s", s_player);
            snprintf(s_set[i].key, sizeof(s_set[i].key), "%s", key);
            snprintf(s_set[i].value, sizeof(s_set[i].value), "%s", value);
            return true;
        }
    return false;
}
int fh1_state_save(const char *name, const void *d, size_t l)
{
    for (int i = 0; i < SLOTS; i++)
        if (!s_state[i].name[0] || (!strcmp(s_state[i].user, s_player) && !strcmp(s_state[i].name, name))) {
            snprintf(s_state[i].user, sizeof(s_state[i].user), "%s", s_player);
            snprintf(s_state[i].name, sizeof(s_state[i].name), "%s", name);
            s_state[i].data = realloc(s_state[i].data, l ? l : 1);
            memcpy(s_state[i].data, d, l);
            s_state[i].len = (int)l;
            return 0;
        }
    return -1;
}
int fh1_state_load(const char *name, void *d, size_t m)
{
    for (int i = 0; i < SLOTS; i++)
        if (!strcmp(s_state[i].user, s_player) && !strcmp(s_state[i].name, name)) {
            if ((size_t)s_state[i].len > m) return -1;
            memcpy(d, s_state[i].data, s_state[i].len);
            return s_state[i].len;
        }
    return -1;
}
const char *fh1_app_data_dir(void)
{
    static char p[512];
    snprintf(p, sizeof(p), "%s/data-%s", s_dir, s_player);
    mkdir(p, 0755);
    return p;
}
const char *fh1_app_dir(void) { return "."; }
const char *fh1_asset_dir(const char *id)
{
    static char p[256];
    snprintf(p, sizeof(p), "../../../../assets/pools/%s", id);
    return p;
}
void fh1_notify(const char *t) { printf("notify: %s\n", t); }
void fh1_ui_message(const char *a, const char *b) { printf("message: %s: %s\n", a, b); }
void fh1_log(const char *f, ...) { va_list ap; va_start(ap, f); vprintf(f, ap); va_end(ap); printf("\n"); }
void fh1_app_exit(void) {}

// ── Development commands: from the script's "dev" lines ──
static char s_dev[8][256];
static int s_dev_n;
bool fh1_dev_command(char *out, size_t n)
{
    if (!s_dev_n) return false;
    snprintf(out, n, "%s", s_dev[0]);
    memmove(s_dev[0], s_dev[1], sizeof(s_dev[0]) * (size_t)--s_dev_n);
    return true;
}

// ── Controllers: player 1's stick from the script; the keys as the FH1's own ──
static int s_lx, s_ly, s_style;
bool fh1_pad(int player, fh1_pad_t *out)
{
    if (player) return false;
    memset(out, 0, sizeof(*out));
    out->keys = s_keys & ~(1u << FH1_KEY_MENU);
    out->lx = (int16_t)s_lx, out->ly = (int16_t)s_ly;
    out->time_ms = s_ms;
    return true;
}
bool fh1_pad_info(int player, char *name, size_t n, uint32_t *rgb, bool *motion)
{
    if (player) return false;
    if (name && n) snprintf(name, n, "FH1");
    if (rgb) *rgb = 0;
    if (motion) *motion = false;
    return true;
}
bool fh1_pad_stick(int player, fh1_pad_stick_t *out) { (void)player; (void)out; return false; }
void fh1_pad_motion(bool on) { (void)on; }
void fh1_pad_hold_keys(bool hold) { (void)hold; }
bool fh1_pad_rumble(int player, int weak, int strong, int ms)
{
    if (!player) printf("rumble %d %d %d\n", weak, strong, ms);
    return !player;
}
int fh1_pad_style(void) { return s_style; }

// ── Text and key icons, as the firmware draws them ──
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
    static const char *const names[4][4] = { { "", "", "", "" }, { "B", "A", "Y", "X" }, { "A", "B", "X", "Y" }, { "O", "x", "^", "#" } };
    static const uint32_t ink[4][4] = { { 0 }, { 0xe5302c, 0x5cc23a, 0xf4c21f, 0x3a78e0 }, { 0xffffff, 0xffffff, 0xffffff, 0xffffff },
                                        { 0xff5a5a, 0x5a8cff, 0x3cd4a0, 0xf07cc0 } };
    const bool face = key >= FH1_KEY_RED && key <= FH1_KEY_GREEN;
    const int cw = face ? 11 : key >= 100 ? 11 : 13;
    const uint32_t bg = face ? (s_style ? 0x26282c : caps[key - FH1_KEY_RED]) : key >= 100 ? 0x6a6f78 : key == FH1_KEY_MENU ? 0x26282c : 0xf2f2f2;
    const uint16_t f = (uint16_t)(((bg >> 8) & 0xF800) | ((bg >> 5) & 0x07E0) | ((bg >> 3) & 0x001F));
    for (int yy = 0; yy < 11; yy++)
        for (int xx = 0; xx < cw; xx++) {
            const int cx = xx < 5 ? 5 : xx > cw - 6 ? cw - 6 : xx, dx = 2 * (xx - cx), dy = 2 * yy - 10;
            if (dx * dx + dy * dy <= 121 && x + xx >= 0 && x + xx < w && y + yy >= 0 && y + yy < h)
                px[(y + yy) * w + x + xx] = dx * dx + dy * dy > 81 ? 0x0841 : f;
        }
    if (face && s_style) fh1_px_text(px, w, h, x + 2, y + 2, names[s_style][key - FH1_KEY_RED], ink[s_style][key - FH1_KEY_RED], 1);
    else if (!face) fh1_px_text(px, w, h, x + 3, y + 2, key == FH1_KEY_START ? ">" : key == FH1_KEY_SELECT ? "-" : key == 100 ? "<" : key == 101 ? "^" : "=", 0x101010, 1);
    return x + cw;
}

// ── The button lights: none on the PC; cues timed as the firmware does, answered as the script says ──
static int s_cue_hits = -1;
static uint32_t s_cue_on, s_cue_off, s_lit;
static int s_cue_state;
uint32_t fh1_lights_available(void) { return 0; }
void fh1_lights_set(uint32_t on) { s_lit = on; }
void fh1_lights_auto(void) { s_lit = 0; }
void fh1_lights_blink(uint32_t l, int t, int on, int off) { (void)l; (void)t; (void)on; (void)off; }
void fh1_lights_pattern(uint32_t l, int p) { (void)l; (void)p; }
void fh1_lights_sequence(const fh1_lights_step_t *s, int n) { (void)s; (void)n; }
uint32_t fh1_lights_shown(void) { return 0; }
void fh1_lights_cue(uint32_t light, uint32_t delay_ms, uint32_t window_ms)
{
    (void)light;
    s_cue_on = s_ms + delay_ms;
    s_cue_off = s_cue_on + window_ms;
    const bool hit = s_cue_hits != 0;
    if (s_cue_hits > 0) s_cue_hits--;
    s_cue_state = hit ? FH1_CUE_WAITING : -FH1_CUE_WAITING;
}
int fh1_lights_cue_result(int *offset_ms)
{
    const bool hit = s_cue_state > 0;
    if (!s_cue_state) return FH1_CUE_NONE;
    if (s_ms < s_cue_on) return FH1_CUE_WAITING;
    const uint32_t at = s_cue_on + (s_cue_off - s_cue_on) / 3;
    if (hit && s_ms >= at) {
        if (offset_ms) *offset_ms = (int)(at - s_cue_on);
        s_cue_state = 0;
        return FH1_CUE_HIT;
    }
    if (!hit && s_ms >= s_cue_off) {
        s_cue_state = 0;
        return FH1_CUE_MISS;
    }
    return FH1_CUE_OPEN;
}
void fh1_lights_cue_cancel(void) { s_cue_state = 0; }

// ── Sound: the FH1's mixer (8 voices, 44.1 kHz, rates resampled by nearest sample) into OUTDIR/audio.wav; the
// system sounds listed in sounds.txt ──
#define VOICES 8
static struct { const int16_t *pcm; uint32_t frames; uint64_t pos, step; uint16_t vol; bool on; } s_voice[VOICES];
static int16_t *s_audio;
static size_t s_audio_n, s_audio_cap;
int fh1_sfx_play(const int16_t *pcm, uint32_t frames, uint32_t rate, uint8_t volume)
{
    if (!pcm || !frames || !rate) return -1;
    int k = -1;
    for (int i = 0; i < VOICES && k < 0; i++)
        if (!s_voice[i].on) k = i;
    if (k < 0) k = 0;
    s_voice[k].pcm = pcm;
    s_voice[k].frames = frames;
    s_voice[k].pos = 0;
    s_voice[k].step = ((uint64_t)rate << 16) / 44100;
    s_voice[k].vol = volume + (volume >> 7);
    s_voice[k].on = true;
    return k;
}
void fh1_sfx_stop(int v) { if (v >= 0 && v < VOICES) s_voice[v].on = false; }
void fh1_sfx_stop_all(void) { for (int v = 0; v < VOICES; v++) s_voice[v].on = false; }
bool fh1_sfx_playing(int v) { return v >= 0 && v < VOICES && s_voice[v].on; }

static const char *const s_snd_names[] = { "MOVE", "SELECT", "BACK", "ALERT", "NOTE", "OPEN", "START", "PAUSE", "RESUME",
                                          "EXIT", "SCORE", "LEVEL", "WIN", "LOSE", "HIT", "ERROR" };
#define SND_N (int)(sizeof(s_snd_names) / sizeof(s_snd_names[0]))
static uint32_t s_snd_seen;                              // bit per sound since the last expect-sound
void fh1_sound(int what)
{
    if (what < 0 || what >= SND_N) return;
    s_snd_seen |= 1u << what;
    if (s_sounds) fprintf(s_sounds, "%u %s\n", (unsigned)s_ms, s_snd_names[what]);
}

static void mix(int frames)
{
    if (s_audio_n + frames > s_audio_cap) {
        s_audio_cap = (s_audio_n + frames) * 2;
        s_audio = realloc(s_audio, s_audio_cap * 2);
    }
    for (int i = 0; i < frames; i++) {
        int32_t acc = 0;
        for (int k = 0; k < VOICES; k++) {
            if (!s_voice[k].on) continue;
            const uint64_t f = s_voice[k].pos >> 16;
            if (f >= s_voice[k].frames) {
                s_voice[k].on = false;
                continue;
            }
            acc += (s_voice[k].pcm[f] * (int32_t)s_voice[k].vol) >> 8;
            s_voice[k].pos += s_voice[k].step;
        }
        if (acc > 24000) acc = 24000 + (acc - 24000) / 4;
        else if (acc < -24000) acc = -24000 + (acc + 24000) / 4;
        s_audio[s_audio_n++] = (int16_t)(acc > 32767 ? 32767 : acc < -32768 ? -32768 : acc);
    }
}

static void write_audio(void)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/audio.wav", s_dir);
    FILE *f = s_audio_n ? fopen(path, "wb") : NULL;
    if (!f) return;
    const uint32_t bytes = (uint32_t)s_audio_n * 2, rate = 44100, brate = rate * 2, riff = 36 + bytes, fmt_len = 16;
    const uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f), fwrite(&riff, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt_len, 4, 1, f), fwrite(&pcm, 2, 1, f), fwrite(&ch, 2, 1, f), fwrite(&rate, 4, 1, f);
    fwrite(&brate, 4, 1, f), fwrite(&align, 2, 1, f), fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f), fwrite(&bytes, 4, 1, f), fwrite(s_audio, 2, s_audio_n, f);
    fclose(f);
}

// ── Full screen ──
bool fh1_screen_open(uint32_t p, fh1_frame_fn f, void (*c)(void *), void *u)
{
    s_frame = f, s_closed = c, s_user = u;
    s_period = p < 10 ? 10 : p;
    return true;
}
void fh1_screen_close(void) { s_frame = NULL; }

#define W 320
#define H 240
#define GUARD 8192
static uint16_t s_mem[GUARD + W * H + GUARD];
static uint16_t *const s_px = s_mem + GUARD;

static void finish(int code)
{
    write_audio();
    if (s_sounds) fclose(s_sounds);
    if (s_closed) s_closed(s_user);
    exit(code);
}

static void guard_check(void)
{
    for (int i = 0; i < GUARD; i++)
        if (s_mem[i] != 0xA5A5 || s_mem[GUARD + W * H + i] != 0xA5A5) {
            fprintf(stderr, "WRITE OUTSIDE THE FRAME BUFFER (%s the frame, offset %d)\n", s_mem[i] != 0xA5A5 ? "before" : "after", i);
            exit(2);
        }
}

static void frames(int n)
{
    for (int i = 0; i < n; i++) {
        s_ms += s_period;
        mix((int)(44100u * s_period / 1000));
        if (!s_frame) finish(0);
        if (s_frame(s_px, W, H, s_period, s_user) == FH1_FRAME_END) {
            printf("the game ended\n");
            finish(0);
        }
        guard_check();
    }
}

static void shot(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.bmp", s_dir, name);
    FILE *f = fopen(path, "wb");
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
    static const char *alias[] = { "A", "B", "X", "Y" };
    for (int i = 0; i < 13; i++)
        if (!strcmp(k, names[i])) return i;
    for (int i = 0; i < 4; i++)
        if (!strcmp(k, alias[i])) return FH1_KEY_RED + i;
    fprintf(stderr, "no such key: %s\n", k);
    exit(1);
}

int app_main(int argc, char *argv[]);

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "host SCRIPT [OUTDIR]\n");
        return 1;
    }
    if (argc > 2) s_dir = argv[2];
    mkdir(s_dir, 0755);
    FILE *sc = fopen(argv[1], "r");
    if (!sc) {
        fprintf(stderr, "no script %s\n", argv[1]);
        return 1;
    }
    char path[512];
    snprintf(path, sizeof(path), "%s/sounds.txt", s_dir);
    s_sounds = fopen(path, "w");
    srand(1);
    for (int i = 0; i < GUARD; i++) s_mem[i] = s_mem[GUARD + W * H + i] = 0xA5A5;
    app_main(0, NULL);
    if (!s_frame) {
        fprintf(stderr, "the game opened no screen\n");
        return 1;
    }
    frames(3);
    char line[256];
    int lineno = 0;
    while (fgets(line, sizeof(line), sc)) {
        lineno++;
        line[strcspn(line, "\r\n")] = 0;
        char cmd[32] = "", a[128] = "";
        int n[2] = { 0 };
        if (line[0] == '#' || sscanf(line, "%31s", cmd) != 1) continue;
        if (!strcmp(cmd, "key") && sscanf(line, "%*s %127s", a) == 1) {
            const uint32_t k = 1u << key_of(a);
            s_keys |= k;
            frames(2);
            s_keys &= ~k;
            frames(6);
        } else if (!strcmp(cmd, "hold") && sscanf(line, "%*s %127s %d", a, &n[0]) == 2) {
            const uint32_t k = 1u << key_of(a);
            s_keys |= k;
            frames(n[0]);
            s_keys &= ~k;
        } else if (!strcmp(cmd, "down") && sscanf(line, "%*s %127s", a) == 1) s_keys |= 1u << key_of(a);
        else if (!strcmp(cmd, "up") && sscanf(line, "%*s %127s", a) == 1) s_keys &= ~(1u << key_of(a));
        else if (!strcmp(cmd, "wait") && sscanf(line, "%*s %d", &n[0]) == 1) frames(n[0]);
        else if (!strcmp(cmd, "ms") && sscanf(line, "%*s %d", &n[0]) == 1) frames((int)((n[0] + s_period - 1) / s_period));
        else if (!strcmp(cmd, "shot") && sscanf(line, "%*s %127s", a) == 1) shot(a);
        else if (!strcmp(cmd, "stick") && sscanf(line, "%*s %d %d", &n[0], &n[1]) == 2) s_lx = n[0], s_ly = n[1];
        else if (!strcmp(cmd, "user") && sscanf(line, "%*s %23s", s_player) == 1) {
        } else if (!strcmp(cmd, "pad") && sscanf(line, "%*s %127s", a) == 1)
            s_style = !strcmp(a, "xbox") ? 1 : !strcmp(a, "nintendo") ? 2 : !strcmp(a, "ps") ? 3 : 0;
        else if (!strcmp(cmd, "dev") && s_dev_n < 8) snprintf(s_dev[s_dev_n++], sizeof(s_dev[0]), "%s", line + 4);
        else if (!strcmp(cmd, "cues") && sscanf(line, "%*s %d", &n[0]) == 1) s_cue_hits = n[0] < 0 ? -1 : n[0];
        else if (!strcmp(cmd, "seed") && sscanf(line, "%*s %d", &n[0]) == 1) srand((unsigned)n[0]);
        else if (!strcmp(cmd, "expect-sound") && sscanf(line, "%*s %127s", a) == 1) {
            int k = 0;
            while (k < SND_N && strcmp(s_snd_names[k], a)) k++;
            if (k == SND_N || !(s_snd_seen & (1u << k))) {
                fprintf(stderr, "line %d: the sound %s was not played\n", lineno, a);
                write_audio();
                return 3;
            }
            s_snd_seen = 0;
        } else if (!host_command(line)) {
            fprintf(stderr, "line %d: not understood: %s\n", lineno, line);
            return 1;
        }
    }
    finish(0);
}

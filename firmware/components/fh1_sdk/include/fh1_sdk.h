// The FH1 SDK: the only API a packaged app may call (firmware/PLAN.md, "App packages").
// Apps include this header and the standard C headers. The firmware exports exactly these functions, plus
// this part of the C library: malloc calloc realloc free, printf snprintf vsnprintf sscanf, fopen fclose
// fread fwrite fgets fprintf fputs fseek ftell fflush remove rename, memcpy memset memmove memcmp, strlen
// strcmp strncmp strchr strrchr strstr strncpy strlcpy strlcat strncat, atoi strtol strtoul strtod, qsort
// rand srand time clock_gettime, sinf cosf sqrtf floorf atan2f fabsf asinf, opendir readdir closedir; SDK 0.15:
// fmodf ceilf roundf lroundf tanf acosf atanf expf logf powf hypotf.
// Anything else fails to load ("can't find symbol").
//
// Versioning: a minor version only adds functions; a major version means apps must be rebuilt.
// The installer refuses an app built for another major, or for a newer minor than the firmware.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define FH1_SDK_MAJOR 0
#define FH1_SDK_MINOR 15              // 2: gamepads with motion, a canvas to draw on. 3: triangles, text width.
                                      // 4: users (who plays, their face), notifications, settings, saved states
                                      // 5: full screen, the app's own folder
                                      // 6: development commands from the console
                                      // 7: asset packages, sound effects
                                      // 8: the controller's button pictures; data follows player 1
                                      // 9: the players' looks, network play
                                      // 10: more of the C library for ported games (string, ctype, stdio, 64-bit division)
                                      // 11: the button lights, each on or off
                                      // 12: the lights' timing: blinks, patterns, sequences, cues timed against presses
                                      // 13: rumble on the players' controllers
                                      // 14: a sound stream (a video's or a song's sound), keeping the screen awake,
                                      //     listing a folder (opendir readdir closedir)
                                      // 15: the system's sounds for a game's events (fh1_sound), the sticks' filter
                                      //     (fh1_pad_stick), more maths (fmodf powf expf ...)

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fh1_win fh1_win_t;
typedef struct _lv_obj_t lv_obj_t;        // a widget; apps only pass it around
typedef bool (*fh1_win_key_cb)(fh1_win_t *win, int key, void *user);   // return true if handled
typedef void (*fh1_win_close_cb)(fh1_win_t *win, void *user);

// ── App lifecycle ──
uint32_t fh1_sdk_version(void);           // (major << 16) | minor of the running firmware
const char *fh1_app_id(void);
const char *fh1_app_data_dir(void);       // the app's own folder for saved data (player 1's user's, SDK 0.4)
void fh1_app_exit(void);                  // close the app's windows and unload it
uint32_t fh1_millis(void);
int fh1_app_timer(uint32_t period_ms, void (*cb)(void *user), void *user);   // id, or -1; freed on unload
void fh1_app_timer_stop(int id);
void fh1_log(const char *fmt, ...);
// SDK 0.14: true keeps the FH1 awake without keys (a video playing): no dimming, no dark screen, no rest. Back to
// normal with false, and when the app unloads.
void fh1_keep_awake(bool on);

// ── Windows and widgets ──
fh1_win_t *fh1_app_window(const char *title, int w, int h);    // owned by the app, closed when it unloads
lv_obj_t *fh1_win_body(fh1_win_t *win);
void fh1_win_set_title(fh1_win_t *win, const char *title);
void fh1_win_close(fh1_win_t *win);
void fh1_win_on_key(fh1_win_t *win, fh1_win_key_cb cb, void *user);
void fh1_win_on_close(fh1_win_t *win, fh1_win_close_cb cb, void *user);
lv_obj_t *fh1_ui_label(lv_obj_t *parent, const char *text);
void fh1_ui_label_set(lv_obj_t *label, const char *text);
lv_obj_t *fh1_ui_button(fh1_win_t *win, lv_obj_t *parent, const char *text, void (*cb)(void *user), void *user);
void fh1_ui_button_set_text(lv_obj_t *btn, const char *text);
void fh1_ui_dim(lv_obj_t *obj, bool dim);
void fh1_ui_message(const char *title, const char *text);
void fh1_ui_confirm(const char *title, const char *text, void (*cb)(bool yes, void *user), void *user);

#ifndef FH1_FIRMWARE      // the firmware has these in its own headers
// ── Keys (as passed to a window's key callback) ──
enum { FH1_KEY_UP, FH1_KEY_DOWN, FH1_KEY_LEFT, FH1_KEY_RIGHT, FH1_KEY_RED, FH1_KEY_YELLOW, FH1_KEY_BLUE, FH1_KEY_GREEN,
       FH1_KEY_START, FH1_KEY_SELECT, FH1_KEY_MENU, FH1_KEY_L1, FH1_KEY_R1 };   // L1, R1: the shoulders (SDK 0.11)
bool fh1_input_is_down(int key);

// ── Capabilities ──
enum {
    FH1_CAP_DISPLAY = 1u << 0, FH1_CAP_BACKLIGHT = 1u << 1, FH1_CAP_BUTTONS = 1u << 2, FH1_CAP_STICK_ANALOG = 1u << 3,
    FH1_CAP_TOUCH = 1u << 4, FH1_CAP_AUDIO_OUT = 1u << 5, FH1_CAP_AUDIO_IN = 1u << 6, FH1_CAP_SD = 1u << 7,
    FH1_CAP_WIFI = 1u << 8, FH1_CAP_BLE = 1u << 9, FH1_CAP_LORA = 1u << 10, FH1_CAP_IMU = 1u << 11,
    FH1_CAP_RTC = 1u << 12, FH1_CAP_BATTERY = 1u << 13, FH1_CAP_BUTTON_LIGHTS = 1u << 14,
};
uint32_t fh1_caps(void);
const char *fh1_cap_name(uint32_t cap_bit);

// ── Audio out: always safe to call; FH1_UNAVAILABLE when there is no sound device ──
#define FH1_UNAVAILABLE (-2)
typedef struct fh1_audio fh1_audio_t;
fh1_audio_t *fh1_audio_open(uint32_t sample_rate);
int fh1_audio_write(fh1_audio_t *a, const int16_t *frames, size_t count);
void fh1_audio_set_volume(fh1_audio_t *a, uint8_t pct);
bool fh1_audio_available(void);
void fh1_audio_close(fh1_audio_t *a);
#endif

// ── Gamepads (SDK 0.2) ──
// The players' controllers, as System > Inputs and outputs assigns them (player 0 is player 1). Their full
// state: buttons by position, sticks, analog triggers and motion. Motion streams fully only while asked for
// (over a bridge's Wi-Fi it costs link capacity); asking is undone when the app unloads, as is holding the
// keys (while held, player 1's controller does not drive the menus: a game reads it instead).
typedef struct {
    uint32_t keys;              // as FH1 keys (1 << FH1_KEY_*)
    uint32_t buttons;           // FH1_PAD_BTN_*
    int16_t lx, ly, rx, ry;     // -512..511, y down positive
    uint16_t l2, r2;            // 0..1023
    int16_t gyro[3];            // rad/s x 1000: X pitch, Y yaw, Z roll
    int16_t accel[3];           // m/s^2 x 100: X right, Y up (+981 at rest), Z back
    uint32_t time_ms;           // when it arrived
} fh1_pad_t;
#ifndef FH1_FIRMWARE
enum {
    FH1_PAD_BTN_A = 1 << 0, FH1_PAD_BTN_B = 1 << 1, FH1_PAD_BTN_X = 1 << 2, FH1_PAD_BTN_Y = 1 << 3,
    FH1_PAD_BTN_L1 = 1 << 4, FH1_PAD_BTN_R1 = 1 << 5, FH1_PAD_BTN_L2 = 1 << 6, FH1_PAD_BTN_R2 = 1 << 7,
    FH1_PAD_BTN_L3 = 1 << 8, FH1_PAD_BTN_R3 = 1 << 9,
    FH1_PAD_BTN_SYSTEM = 1 << 10, FH1_PAD_BTN_SELECT = 1 << 11, FH1_PAD_BTN_START = 1 << 12, FH1_PAD_BTN_CAPTURE = 1 << 13,
    FH1_PAD_BTN_UP = 1 << 14, FH1_PAD_BTN_DOWN = 1 << 15, FH1_PAD_BTN_LEFT = 1 << 16, FH1_PAD_BTN_RIGHT = 1 << 17,
};
#endif
bool fh1_pad(int player, fh1_pad_t *out);                          // false: no controller for that player
bool fh1_pad_info(int player, char *name, size_t n, uint32_t *rgb, bool *motion);   // its name, colour (0xRRGGBB), motion
void fh1_pad_motion(bool on);
void fh1_pad_hold_keys(bool hold);
// SDK 0.13: a player's controller rumbles: its weak (high, light) and strong (low, heavy) motors 0-255, for ms (up to
// 5000; a new call replaces the last, 0 stops it). False: no local controller for that player or one without rumble
// (a network guest's is not reached).
bool fh1_pad_rumble(int player, int weak, int strong, int ms);
// The left stick around its filter (SDK 0.15). The firmware makes every stick steady before lx and ly: its centre
// found at the start and followed while it rests, small moves smoothed (on the FH1's own stick), a round dead zone,
// the direction keys by angle. For tests and calibration screens: the reading as it came, the centre followed, lx
// and ly as given, and the direction keys (1 << FH1_KEY_*) it gives. False: no controller, or a network guest's.
typedef struct { int16_t raw_x, raw_y, centre_x, centre_y, x, y; uint32_t keys; } fh1_pad_stick_t;
bool fh1_pad_stick(int player, fh1_pad_stick_t *out);

// ── Button lights (SDK 0.11) ──
// The FH1's lit buttons, each on or off (no dimming). By default each is on while its button is held; an app that
// sets them owns them until it calls fh1_lights_auto() or is unloaded. Lights the FH1 lacks are ignored.
#ifndef FH1_FIRMWARE
enum { FH1_LIGHT_RED = 1 << 0, FH1_LIGHT_YELLOW = 1 << 1, FH1_LIGHT_BLUE = 1 << 2, FH1_LIGHT_GREEN = 1 << 3, FH1_LIGHT_L1 = 1 << 4,
       FH1_LIGHT_R1 = 1 << 5 };
#endif
uint32_t fh1_lights_available(void);      // the FH1_LIGHT_* it has (0: none, as on the Guition)
void fh1_lights_set(uint32_t on);         // exactly these on, the others off
void fh1_lights_auto(void);               // back to each on while its button is held

// ── The lights' timing (SDK 0.12) ──
// Run by the firmware every 10 ms, so they keep time whatever the app's frame rate. Layers, top first: a cue, a
// sequence, a blink, a pattern, then what the app set (or each lit while held); each ends by itself and hands back to
// the one below. On a board without lights everything still runs and is timed: fh1_lights_shown() tells what would
// be lit, for the app to draw. Every layer is cleared when the app is unloaded.
enum { FH1_LIGHTS_NO_PATTERN, FH1_LIGHTS_HEARTBEAT, FH1_LIGHTS_ALARM, FH1_LIGHTS_CHASE };
typedef struct { uint8_t lights; uint16_t ms; } fh1_lights_step_t;   // FH1_LIGHT_* lit for ms
void fh1_lights_blink(uint32_t lights, int times, int on_ms, int off_ms);   // then back to what was below
// Repeats until another pattern or FH1_LIGHTS_NO_PATTERN: HEARTBEAT (two beats a second), ALARM (250 ms on, 250 off),
// CHASE (one of the lights at a time, 150 ms each, in turn).
void fh1_lights_pattern(uint32_t lights, int pattern);
void fh1_lights_sequence(const fh1_lights_step_t *steps, int n);           // played once (up to 16 steps)
// A cue: after delay_ms one light comes on for window_ms and the firmware times the presses against it. Its own
// button before the light: EARLY; while lit: HIT (another face button or shoulder: WRONG); a little after (up to half
// the window, 150 ms at most): LATE; nothing: MISS. One cue at a time: a new one replaces it.
enum { FH1_CUE_NONE, FH1_CUE_WAITING, FH1_CUE_OPEN, FH1_CUE_HIT = 4, FH1_CUE_EARLY, FH1_CUE_LATE, FH1_CUE_WRONG, FH1_CUE_MISS };
void fh1_lights_cue(uint32_t light, uint32_t delay_ms, uint32_t window_ms);
int fh1_lights_cue_result(int *offset_ms);   // FH1_CUE_*; *offset_ms: the press from the light coming on (- early)
void fh1_lights_cue_cancel(void);
uint32_t fh1_lights_shown(void);             // what the timing layers light now (0: none of them running)

// ── Canvas (SDK 0.2) ──
// A picture to draw on, in the same units as windows (scaled to the screen): fill, rectangles, lines, filled
// circles and text, then show. Colours 0xRRGGBB. Freed with its window.
lv_obj_t *fh1_canvas(lv_obj_t *parent, int w, int h);
void fh1_canvas_fill(lv_obj_t *c, uint32_t rgb);
void fh1_canvas_rect(lv_obj_t *c, int x, int y, int w, int h, uint32_t rgb);
void fh1_canvas_line(lv_obj_t *c, int x0, int y0, int x1, int y1, int width, uint32_t rgb);
void fh1_canvas_circle(lv_obj_t *c, int x, int y, int r, uint32_t rgb);
void fh1_canvas_text(lv_obj_t *c, int x, int y, const char *text, uint32_t rgb);   // the interface's font
void fh1_canvas_show(lv_obj_t *c);
// SDK 0.3: a filled triangle, and how wide a text is (units) to place it.
void fh1_canvas_tri(lv_obj_t *c, int x0, int y0, int x1, int y1, int x2, int y2, uint32_t rgb);
int fh1_canvas_text_width(lv_obj_t *c, const char *text);

// ── Users, settings and saved states (SDK 0.4) ──
// Apps need nothing to be per user: the system shows who plays when an app starts (their faces, over it), and
// the app's data folder belongs to player 1's user (every user keeps their own saves). From SDK 0.8 it is player 1's
// user now: when another user takes player 1's controller over while the app runs, settings and saved states go
// to that user's folder at once; an app that keeps progress in memory watches fh1_user(0, ...) to load theirs. These are for apps that
// want more, and they cost nothing to the ones that do not call them.
//
// Who plays: the user of a player's controller (player 0 is player 1, who also uses the menus). false: nobody
// (the FH1 has no users, or no one plays as that player).
bool fh1_user(int player, char *name, size_t n);
// Their face, animated (size 16 or 32 units), in a window; NULL when nobody plays as that player (or a network
// guest does: fh1_user_look has their look).
lv_obj_t *fh1_user_face(lv_obj_t *parent, int player, int size);
// A notification with player 1's face (a small box at the top right for 4 s).
void fh1_notify(const char *text);
// Settings: short texts by key (letters, digits, _ . -; up to 31), kept in the data folder. get: false if unset.
bool fh1_setting_get(const char *key, char *value, size_t n);
bool fh1_setting_set(const char *key, const char *value);       // up to 127 characters, no line breaks
// Saved states (a game's save slots): whole blobs by name (like the keys), checked when loaded.
int fh1_state_save(const char *name, const void *data, size_t len);   // 0, or -1
int fh1_state_load(const char *name, void *data, size_t max);        // its size, or -1: none, damaged, too big

// ── Full screen (SDK 0.5) ──
// The app owns the whole display, for games. frame() runs on a task of its own (core 1), every period_ms at
// most, and draws into px: the logical screen (w x h pixels, RGB565, row by row), a back buffer in PSRAM that
// keeps what was drawn between frames. dt_ms is the time since the previous frame. It returns what to do:
enum {
    FH1_FRAME_END = 0,                    // leave full screen; closed(user) then runs as the windows come back
    FH1_FRAME_SHOW = 1,                   // show px
    FH1_FRAME_SAME = 2,                   // nothing changed: px is not copied to the screen
    FH1_FRAME_SHOW_REDRAW = 3,            // show px; the next frame draws every pixel again (SDK 0.10, 256 colours:
                                          // px then need not start as this picture, which saves a copy of it)
};
typedef int (*fh1_frame_fn)(uint16_t *px, int w, int h, uint32_t dt_ms, void *user);
// From the app's own code (app_main, a timer, a key callback): false if full screen is already open or there is
// no memory. frame() may read keys and gamepads, play sound and save; it must not touch windows or canvases.
// The app stays loaded while full screen is open. An overlay (a file arriving) pauses frames for a moment.
bool fh1_screen_open(uint32_t period_ms, fh1_frame_fn frame, void (*closed)(void *user), void *user);
// In 256 colours (SDK 0.10), for ported and retro games: the app draws w x h pixels of one byte each (centred on
// the screen, black around it), and the firmware turns them into the screen's own pixels through the palette as
// it shows them: only the rows that changed, on the other core while the app draws its next frame. px is one of
// two pictures taking turns, each starting as a copy of the one before (kept between frames), unless frame()
// returned FH1_FRAME_SHOW_REDRAW. frame() returns as above. The palette: 256 RGB565 colours, set from frame() or
// before the screen opens; a new one is shown with the next frame, all of it.
typedef int (*fh1_frame8_fn)(uint8_t *px, int w, int h, uint32_t dt_ms, void *user);
bool fh1_screen_open8(uint32_t period_ms, int w, int h, fh1_frame8_fn frame, void (*closed)(void *user), void *user);
void fh1_screen_palette(const uint16_t rgb565[256]);
void fh1_screen_close(void);              // frame() is not called again; closed(user) follows
// The app's installed folder, /int/apps/<id>: its package's assets/ are there.
const char *fh1_app_dir(void);
// Text in the interface's 8 x 8 pixel font (ASCII and Latin-1, UTF-8) into a full-screen buffer, each pixel
// scale x scale, only the letters drawn (no background), clipped to w x h. Returns the x after the text.
int fh1_px_text(uint16_t *px, int w, int h, int x, int y, const char *text, uint32_t rgb, int scale);

// ── Development commands (SDK 0.6) ──
// Text sent from the dev console (`fh1dev.py op dev "TEXT"`) to the running app, to reach a scene or a state
// without playing to it. The app takes the oldest one waiting (from any task, its frame() included): false if none.
bool fh1_dev_command(char *out, size_t n);

// ── Asset packages and sound effects (SDK 0.7) ──
// An asset package ("kind": "assets" in its manifest) holds assets shared by every app that names it in its
// manifest's "uses": installed once, on the SD card or in internal storage. Its folder, or NULL when missing (an
// app whose "uses" are missing does not start).
const char *fh1_asset_dir(const char *id);
// Sounds: mono 16-bit samples the app keeps in its memory (PSRAM is fine) while they play; up to 8 at once, mixed
// by the firmware at 44.1 kHz (other rates are resampled). play returns the voice, or -1; when 8 play, the one
// furthest along stops for the new one. volume: 0..255. Everything stops when the app closes.
int fh1_sfx_play(const int16_t *pcm, uint32_t frames, uint32_t rate, uint8_t volume);
// The same from unsigned 8-bit samples (128 is silence), as old games keep them (SDK 0.10): half the memory.
int fh1_sfx_play8(const uint8_t *pcm, uint32_t frames, uint32_t rate, uint8_t volume);
void fh1_sfx_stop(int voice);
void fh1_sfx_stop_all(void);
bool fh1_sfx_playing(int voice);
// A sound stream (SDK 0.14): one stream of mono 16-bit samples the app keeps writing (a video's sound, a song it
// decodes), mixed with the sounds above at 44.1 kHz (other rates resampled); alone, it plays untouched. The firmware
// keeps buffer_ms of it (50 to 2000) in PSRAM. Writing never waits: it takes what fits. Run dry, it plays silence
// until written again. played counts the frames taken from it since it opened: the clock a picture keeps time with
// (the speaker is about 40 ms behind it). A second open replaces the first; closed when the app unloads.
bool fh1_sfx_stream_open(uint32_t rate, uint32_t buffer_ms);        // false: no memory, or no such rate
uint32_t fh1_sfx_stream_write(const int16_t *pcm, uint32_t frames); // frames taken
uint32_t fh1_sfx_stream_room(void);                                 // frames that fit now
uint64_t fh1_sfx_stream_played(void);
void fh1_sfx_stream_volume(uint8_t volume);                         // 0..255 (255 when opened)
void fh1_sfx_stream_pause(bool paused);                             // held where it is (played stops)
void fh1_sfx_stream_flush(void);                                    // what waits is dropped (a seek); played stays
void fh1_sfx_stream_close(void);
// The system's sounds for a game's events (SDK 0.15): short tunes in the voice of the theme in use, the same in
// every app, so a game sounds like the FH1 without sounds of its own. They play whatever the system sounds' setting
// (they are the game's), under the sound volume, and play on after the app closes (FH1_SND_EXIT as it leaves).
// The first six are the interface's own: for a game's menus.
enum {
    FH1_SND_MOVE,       // the cursor moves
    FH1_SND_SELECT,     // a choice is made
    FH1_SND_BACK,       // back, cancel
    FH1_SND_ALERT,      // something needs the player now
    FH1_SND_NOTE,       // a notice, a message
    FH1_SND_OPEN,       // a window, a panel opens (only some voices have it: silent in the others)
    FH1_SND_START,      // a game, a round, a level starts
    FH1_SND_PAUSE,      // paused
    FH1_SND_RESUME,     // playing again
    FH1_SND_EXIT,       // leaving the game
    FH1_SND_SCORE,      // points, a coin, an item picked up
    FH1_SND_LEVEL,      // a level up, a level cleared, a new record
    FH1_SND_WIN,        // won
    FH1_SND_LOSE,       // lost, game over
    FH1_SND_HIT,        // a blow taken or dealt
    FH1_SND_ERROR,      // not allowed, a wrong move
};
void fh1_sound(int what);

// ── Player 1's controller in pictures (SDK 0.8) ──
// How player 1's controller shows its buttons: the FH1's coloured caps (its own keys, plain controllers), an Xbox
// controller's letters in their colours, a Nintendo one's letters, a PlayStation one's shapes. It changes when
// another controller takes player 1 over: ask again (it is cheap) rather than keeping it. FH1 keys are by
// position (FH1_KEY_RED is the right face button), and each style names the button that sends them.
enum { FH1_PAD_STYLE_FH1, FH1_PAD_STYLE_XBOX, FH1_PAD_STYLE_NINTENDO, FH1_PAD_STYLE_PLAYSTATION };
int fh1_pad_style(void);
// A key's icon in that style into a full-screen buffer (as the windows' footers draw it), 11 pixels high: the face
// buttons round, Start, Select and Menu pills, the D-pad's pairs and L1/R1. Returns the x after it.
#ifndef FH1_HINT_LEFTRIGHT
#define FH1_HINT_LEFTRIGHT 100        // the D-pad's left and right
#define FH1_HINT_UPDOWN 101           // its up and down
#define FH1_HINT_L1R1 102             // the shoulder buttons, L1 and R1 (SDK 0.11)
#endif
int fh1_px_key(uint16_t *px, int w, int h, int x, int y, int key);

// ── The players' looks (SDK 0.9) ──
// What a player's user looks like as their avatar shows them (System > Users): its body, hair, clothes and
// accessories as choices, and its colours, for a game to dress its own character the same. The choices are in
// the avatar editor's order. A user who has not made their avatar has the one the system draws for them.
// false: nobody plays as that player.
enum { FH1_LOOK_MALE, FH1_LOOK_FEMALE };
enum { FH1_LOOK_HAIR_SPIKY, FH1_LOOK_HAIR_SHORT, FH1_LOOK_HAIR_BOB, FH1_LOOK_HAIR_LONG, FH1_LOOK_HAIR_TWIN_TAILS,
       FH1_LOOK_HAIR_PONYTAIL };
enum { FH1_LOOK_TOP_TSHIRT, FH1_LOOK_TOP_HOODIE, FH1_LOOK_TOP_JACKET, FH1_LOOK_TOP_GI, FH1_LOOK_TOP_SAILOR };
enum { FH1_LOOK_BOTTOM_TROUSERS, FH1_LOOK_BOTTOM_SHORTS, FH1_LOOK_BOTTOM_SKIRT, FH1_LOOK_BOTTOM_LONG_SKIRT };
enum {                                    // accessories, as flags
    FH1_LOOK_ROUND_GLASSES = 1 << 0, FH1_LOOK_SQUARE_GLASSES = 1 << 1, FH1_LOOK_EARRINGS = 1 << 2,
    FH1_LOOK_SCARF = 1 << 3, FH1_LOOK_NECKLACE = 1 << 4, FH1_LOOK_FACE_MARKS = 1 << 5,
};
typedef struct {
    uint8_t body, hair_style, top, bottom, acc;
    uint32_t skin, hair, eyes, top_colour, bottom_colour, acc_colour;   // 0xRRGGBB
} fh1_look_t;
bool fh1_user_look(int player, fh1_look_t *out);

// ── Network play (SDK 0.9) ──
// FH1 units on the same Wi-Fi network play one game together: one hosts it, the others join it as guests. The
// host runs the game. Each guest's player 1 (its controller, or the unit's own keys as a controller's buttons)
// becomes one of the host's players, and for that player fh1_pad, fh1_pad_info, fh1_user and fh1_user_look
// answer for the guest as they would for a local one: a game made for two local players plays over the network
// as it is. What the guests see, the host sends them (fh1_net_state_send, a blob of the game's own making, the
// newest one wins); a guest's game draws what it gets (fh1_net_state_recv). Sessions are of one app: a guest
// finds the games of its own app only. Everything ends when the app closes (or fh1_net_close).
// A guest that has not been heard from for 3 s is dropped; a host not heard from for 3 s is lost.
enum { FH1_NET_OFF, FH1_NET_HOSTING, FH1_NET_JOINING, FH1_NET_GUEST, FH1_NET_LOST };
#define FH1_NET_PLAYERS 4                 // players in a session, the host's included
#define FH1_NET_STATE_MAX 1024            // a state's bytes, at most
typedef struct {
    char name[24];                        // its host's player 1 (their user's name, or the unit's)
    uint32_t addr;                        // its address (IPv4, network order)
    uint8_t players, seats;               // players in it, seats still free
} fh1_net_game_t;
// Host: guests join as players first_player, first_player + 1... (seats of them). false: no network, or busy.
bool fh1_net_host(int first_player, int seats);
// Guest: look for this app's games on the network (answers come in over about a second), then list them.
bool fh1_net_find(void);
int fh1_net_games(fh1_net_game_t *out, int max);
bool fh1_net_join(const fh1_net_game_t *game);   // FH1_NET_JOINING, then FH1_NET_GUEST (or FH1_NET_LOST)
int fh1_net_status(void);                 // FH1_NET_*
int fh1_net_me(void);                     // a guest's player number at the host; -1 elsewhere
bool fh1_net_remote(int player);          // host: a guest plays as that player
// A session's players, as the host numbers them (on the host and its guests alike): their name; their user's
// look (false: no such player, or one playing without a user).
bool fh1_net_player(int player, char *name, size_t n);
bool fh1_net_look(int player, fh1_look_t *look);
bool fh1_net_state_send(const void *data, size_t len);   // host: to every guest
int fh1_net_state_recv(void *data, size_t max);          // guest: the newest state not read yet; -1 none
void fh1_net_close(void);

#ifdef __cplusplus
}
#endif

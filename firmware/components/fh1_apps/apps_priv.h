#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include "esp_err.h"

#define FH1_USES_MAX 4
typedef struct {
    char id[48];                       // short and unique on the device: "taticas-da-ilha"
    char publisher[48];                // who makes it, reverse-DNS ("org.fh1"); "" when the manifest has none
    char name[32];
    char version[16];
    uint32_t needs, wants;
    bool assets;                       // an asset package ("kind": "assets"): no code, installed once for every app
    bool on_sd;                        // an asset package's "where": "sd" (else internal)
    bool home_sd;                      // installed on the SD card (FH1_SD_APPS_DIR), else in internal storage
    uint8_t nuses;
    char uses[FH1_USES_MAX][48];       // an app's asset packages ("uses")
} fh1_manifest_t;
void sfx_shutdown(void);                   // sfx.c: the app's sounds stopped, the mixer ended (the app is going)
int sfx_play_system(const int16_t *pcm, uint32_t frames, uint32_t rate, uint8_t volume);   // firmware samples: kept past an unload

// pkg.c
esp_err_t pkg_manifest_parse(const char *json, fh1_manifest_t *m, char *err, size_t n);
esp_err_t pkg_peek(const char *path, fh1_manifest_t *m, char *err, size_t n);
// to_sd: on the SD card when one is in (else internal storage); false: internal storage.
esp_err_t pkg_install(const char *path, fh1_manifest_t *m, bool to_sd, char *err, size_t n);
// A package read from `in` as it comes (len bytes; an upload), no copy of it kept.
esp_err_t pkg_install_stream(FILE *in, size_t len, fh1_manifest_t *m, char *err, size_t n);
esp_err_t pkg_uninstall(const char *id, bool keep_data);   // keep_data: every user's saved data of it stays
// An installed app's folder: /sd/apps/<id> or /int/apps/<id>.
void pkg_app_dir(const fh1_manifest_t *m, char *out, size_t n);
void pkg_migrate_ids(void);              // ids that carried their publisher ("org.fh1.isotest") to their short ones

// apps_prefs.c: each user's settings (theme, language, sounds, volume) follow them (a UI timer)
void prefs_init(void);

// lights.c: the app is gone, every light layer cleared; the system asleep, every light off
void lights_reset(void);
void lights_dark(bool dark);

// power.c: sleeping when nothing is pressed (a UI timer); off at once (Desligar)
void power_init(void);
void power_off(void);

// run.c (UI task only)
void run_init(void);
esp_err_t run_start(const fh1_manifest_t *m, char *err, size_t n);
void run_stop(void);
const char *run_current(void);       // id of the running packaged app, or NULL

// apps_games.c: the game library apps, one per console (UI task only)
#include "fh1_ui.h"
extern const fh1_ui_span_t s_gbc_name[6];     // "GameBoy Color", its menu entry and window title
void games_open_gameboy(void);
void games_open_nes(void);
void games_open_sms(void);

// apps_music.c: the music player: the library window and the full-screen deck (UI task only)
void music_open(void);
void music_stop_for_game(void);      // a game takes the sound: the music stops
void music_init(void);

// apps_bridges.c: System > Bridges, the extension boards and their devices (UI task only)
void bridges_open(void);

// apps_io.c: System > Inputs and outputs, which device each role uses for every app (UI task only)
void io_open(void);
void pad_open(const char *id);          // a controller's window (apps_io.c), by its gamepad id
void pair_all_cb(void *u);              // every bridge waits for a new controller (apps_io.c)

// apps_users.c: the Users menu, the people on this FH1 (UI task only)
void users_ui_init(void (*menu_changed)(void));          // menu_changed: refill the Users menu
void users_menu_fill(fh1_win_t *win);                      // the Users menu, in the launcher
void users_pick_for_pad(const char *pad_id);                        // whose a controller is
void users_pad_owner_text(const char *pad_id, char *out, size_t n);   // "ana#3FQ1", or ""

// apps_users.c, for the network and the launcher
void users_notify_contact(const char *id, const char *text);         // a notification with their face
void users_announce_players(void);                                   // who plays, as an app starts
lv_obj_t *users_face_widget(lv_obj_t *parent, const char *id, int size);   // an animated face (16 or 32)
void users_notify_player(int player, const char *text);              // a notification with a player's face
bool run_dev_push(const char *text);                                // SDK 0.6: a console line for the app
void io_claim_init(void);                                           // Menu held 3 s on a controller: player 1
void users_net_changed(void);                                        // contacts or statements changed
void users_trust_arrived(const char *local, const char *from, uint8_t level);

// apps_net.c: users between units (U4, U5)
void net_start(void);
void saves_start(void);                // POST /fh1/state: a saved state from another unit (apps_saves.c)
void install_start(void);              // POST /fh1/install: a package installed as it is uploaded (apps_install.c)
void apps_installed_changed(void);     // installed apps changed off the UI task: rescanned there (apps.c)
void net_kick(void);                    // look for other units and deliver the outbox now

// stress.c (dev tool)
#include <stdbool.h>
esp_err_t stress_start(int seconds, bool psram, bool flash, bool ui);

// FH1 start-up: settings → board → devices → storage → UI → launcher (firmware/PLAN.md, "Layers").
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "fh1_mem.h"
#include "fh1_board.h"
#include "fh1_devices.h"
#include "fh1_input.h"
#include "fh1_events.h"
#include "fh1_settings.h"
#include "fh1_app.h"
#include "fh1_i18n.h"
#include "fh1_storage.h"
#include "fh1_ui.h"
#include "fh1_post.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_psram.h"
#include "esp_heap_caps.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "esp_sleep.h"
#include "lvgl.h"
#include "fh1_apps.h"
#include "fh1_ota.h"
#include "esp_timer.h"
#include "fh1_devconsole.h"
#include "serial_keys.h"
#include "fh1_bridge.h"
#include "fh1_gamepad.h"
#include "fh1_users.h"
#include "fh1_audio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_system.h"

static const char *TAG = "fh1";

static fh1_device_t s_wifi = { .id = "wifi0", .cls = "net.wifi", .caps = FH1_CAP_WIFI, .drv = &fh1_wifi_driver,
                               .default_on = true, .ma = 90 };
// The extension board (Bluetooth controllers over BLE): off until enabled in Devices (Bluetooth costs RAM).
static fh1_device_t s_bridge = { .id = "bridge0", .cls = "link.bridge", .caps = FH1_CAP_BLE, .drv = &fh1_bridge_driver,
                                 .default_on = false, .ma = 10 };
// Bridges over Wi-Fi (UDP on the FH1's network): on by default, it costs a small task and a socket.
static fh1_device_t s_bridge_net = { .id = "bridge1", .cls = "link.bridge.wifi", .caps = 0, .drv = &fh1_bridge_net_driver,
                                     .default_on = true, .ma = 0 };
// A bridge's speaker as a sound output (System > Inputs and outputs > Sound): ready while a bridge with one
// is linked over Wi-Fi. Two, for two such bridges.
static fh1_device_t s_baudio[2] = {
    { .id = "baudio0", .cls = "audio.out", .caps = FH1_CAP_AUDIO_OUT, .drv = &fh1_bridge_audio_driver, .default_on = true },
    { .id = "baudio1", .cls = "audio.out", .caps = FH1_CAP_AUDIO_OUT, .drv = &fh1_bridge_audio_driver, .default_on = true },
};
static fh1_device_t s_devinput = { .id = "devinput0", .cls = "input.buttons", .caps = FH1_CAP_BUTTONS,
                                   .drv = &fh1_devinput_driver, .default_on = true, .essential = true };

// The UI's theme, changed on its own task (no restart: it applies at once).
static void set_theme(void *id) { fh1_ui_set_theme(id); }

// !tone [seconds [fade ms]]: 440 Hz on the sound output (2 s, up to 60): a square wave, or a sine faded in and out, for checking the audio path (the UI's sounds aside).
static int s_tone_fade = -1;          // !tone <s> <fade ms>: a sine faded in and out over that; -1: the square wave

static void tone_task(void *arg)
{
    const int secs = (int)(intptr_t)arg;
    const int fade = s_tone_fade * 32;    // in samples
    ESP_LOGI(TAG, "tone: output %s, available %d, master volume %u%%", fh1_audio_output() ? fh1_audio_output() : "-",
             fh1_audio_available(), fh1_audio_master_volume());
    fh1_audio_t *a = fh1_audio_open(32000);
    static int16_t buf[320];
    int sent = 0;
    for (int n = 0; n < 32000 * secs; n += 320) {
        for (int i = 0; i < 320; i++) {
            const int k = (n + i) % 32000 * 440 % 32000;          // phase in 1/32000 of a cycle
            if (s_tone_fade < 0) {
                buf[i] = k < 16000 ? 12000 : -12000;                // a square wave, plain to hear
            } else {
                const int t = n + i, left = 32000 * secs - t;
                float g = 1.0f;
                if (fade > 0 && t < fade) g = (float)t / fade;
                if (fade > 0 && left < fade) g = (float)left / fade;
                buf[i] = (int16_t)(20000.0f * g * sinf(6.2831853f * 440.0f * t / 32000.0f));
            }
        }
        const int w = fh1_audio_write(a, buf, 320);
        if (w < 0) break;
        sent += w;
    }
    fh1_audio_close(a);
    ESP_LOGI(TAG, "tone: %d frames sent", sent);
    vTaskDelete(NULL);
}

// Serial console commands: !wifi [<ssid> <password>], !bl <percent>, !mode <native|fh1>, !theme <gen1|gen2|hex|...> (at once),
// !sounds <off|low|high>, !tone [s], !key <name>, !soundtest, !dev <id> <on|off> (a device switched, kept), and the board's own (the FH1: !i2c, !power)
// The lights' timing (fh1_apps/lights.c, the SDK's): for the dev commands below.
void fh1_lights_blink(uint32_t lights, int times, int on_ms, int off_ms);
void fh1_lights_pattern(uint32_t lights, int pattern);
void fh1_lights_cue(uint32_t light, uint32_t delay_ms, uint32_t window_ms);

// Light names (red yellow blue green l1 r1, or "all") as FH1_LIGHT_* bits.
static uint32_t light_bits(const char *s)
{
    static const char *const names[6] = { "red", "yellow", "blue", "green", "l1", "r1" };
    if (!strcmp(s, "all")) return 0x3F;
    uint32_t m = 0;
    char w[64];
    strlcpy(w, s, sizeof(w));
    for (char *t = strtok(w, ","); t; t = strtok(NULL, ","))
        for (int i = 0; i < 6; i++)
            if (!strcmp(t, names[i])) m |= 1u << i;
    return m;
}

static void on_command(const char *line)
{
    char ssid[33], pass[65];
    int pct, sd_khz = 0, sd_width = 0, sd_tmo = 0, sd_drive = -1;
    // An empty command ("!" then Enter) does nothing: scripts end a line of keys with '!' so the newline
    // after it is not taken as Start (the emulator's UART0 lines, tools/keys.py).
    if (!line[0]) return;
    if (sscanf(line, "wifi %32s %64s", ssid, pass) == 2) {
        fh1_wifi_set_credentials(ssid, pass);
    } else if (strcmp(line, "wifi") == 0) {
        char ip[16];
        int rssi = 0;
        const bool up = fh1_wifi_status(ssid, sizeof(ssid), ip, sizeof(ip), &rssi);
        ESP_LOGI(TAG, "wifi: %s%s, %d dBm", up ? "connected to " : "not connected", up ? ssid : "", rssi);
    } else if (sscanf(line, "bl %d", &pct) == 1) {
        fh1_board_backlight(pct < 0 ? 0 : pct);
        ESP_LOGI(TAG, "backlight %d%%", pct);
    } else if (sscanf(line, "mode %15s", ssid) == 1) {
        fh1_settings_set_str("display", "mode", ssid);
        ESP_LOGI(TAG, "screen mode %s, restarting", ssid);
        fh1_system_restart();
    } else if (sscanf(line, "sounds %4s", ssid) == 1) {             // off, low, high (on: high)
        fh1_ui_set_sound_level(!strcmp(ssid, "low") ? 1 : !strcmp(ssid, "high") || !strcmp(ssid, "on") ? 2 : 0);
        ESP_LOGI(TAG, "system sounds %s", (const char *[]){ "off", "low", "high" }[fh1_ui_sound_level()]);
    } else if (sscanf(line, "theme %15s", ssid) == 1) {
        static char theme[16];                  // read by the UI task, after this returns
        strlcpy(theme, ssid, sizeof(theme));
        fh1_ui_async(set_theme, theme);
        ESP_LOGI(TAG, "theme %s", theme);
    } else if (sscanf(line, "dev %32s %3s", ssid, pass) == 2) {
        const esp_err_t e = fh1_dev_set_enabled(ssid, strcmp(pass, "on") == 0);
        ESP_LOGI(TAG, "device %s %s: %s", ssid, pass, esp_err_to_name(e));
    } else if (strcmp(line, "tone") == 0 || strncmp(line, "tone ", 5) == 0) {
        int secs = 2, fade = -1;
        sscanf(line, "tone %d %d", &secs, &fade);
        s_tone_fade = fade;
        xTaskCreate(tone_task, "tone", 3072, (void *)(intptr_t)(secs > 0 && secs <= 60 ? secs : 2), 5, NULL);
    } else if (strncmp(line, "key ", 4) == 0) {
        // !key <UP|DOWN|LEFT|RIGHT|RED|YELLOW|BLUE|GREEN|START|SELECT|MENU>: one press, as from the keys (drive the UI remotely).
        const int k = fh1_key_from_name(line + 4);
        if (k < 0) {
            ESP_LOGW(TAG, "key: unknown %s", line + 4);
        } else {
            fh1_input_post((fh1_key_t)k, true);
            vTaskDelay(pdMS_TO_TICKS(80));
            fh1_input_post((fh1_key_t)k, false);
        }
    } else if (strcmp(line, "soundtest") == 0) {
        fh1_apps_test_sound();
    } else if (sscanf(line, "lblink %32s %d %d %d", ssid, &pct, &sd_khz, &sd_width) == 4) {
        // !lblink <lights> <times> <on ms> <off ms>: a blink over the lights (names joined by commas, or "all")
        fh1_lights_blink(light_bits(ssid), pct, sd_khz, sd_width);
    } else if (sscanf(line, "lpattern %32s %d", ssid, &pct) == 2) {
        // !lpattern <lights> <0 off, 1 heartbeat, 2 alarm, 3 chase>
        fh1_lights_pattern(light_bits(ssid), pct);
    } else if (sscanf(line, "lcue %32s %d %d", ssid, &pct, &sd_khz) == 3) {
        // !lcue <light> <delay ms> <window ms>: the result goes to the log ("lights: cue: hit (+120 ms)")
        fh1_lights_cue(light_bits(ssid), pct, sd_khz);
    } else if (strncmp(line, "readbench ", 10) == 0) {
        // !readbench <path> [chunk KB]: read a file through in chunks (default 32 KB) and time it, to compare
        // internal storage with the SD card.
        char path[128];
        int kb = 32;
        if (sscanf(line + 10, "%127s %d", path, &kb) < 1 || kb < 1 || kb > 256) kb = 32;
        uint8_t *buf = heap_caps_malloc(kb * 1024, MALLOC_CAP_SPIRAM);
        FILE *f = buf ? fopen(path, "rb") : NULL;
        if (!f) {
            ESP_LOGW(TAG, "readbench: %s: %s", path, buf ? strerror(errno) : "no buffer");
        } else {
            size_t total = 0, n;
            const int64_t t0 = esp_timer_get_time();
            while ((n = fread(buf, 1, kb * 1024, f)) > 0) total += n;
            const int64_t us = esp_timer_get_time() - t0;
            fclose(f);
            ESP_LOGI(TAG, "readbench: %s, %u KB in %d ms with %d KB reads: %d KB/s", path, (unsigned)(total / 1024),
                     (int)(us / 1000), kb, (int)(total * 1000000LL / 1024 / (us + 1)));
        }
        heap_caps_free(buf);
    } else if (sscanf(line, "sdtest %d %d %d %d %d", &pct, &sd_khz, &sd_width, &sd_tmo, &sd_drive) >= 1) {
        fh1_sd_selftest(pct, sd_khz, sd_width, sd_tmo, sd_drive);
    } else if (fh1_board_command(line)) {
    } else {
        ESP_LOGW(TAG, "unknown command: %s (try: !wifi <ssid> <password>, !bl <percent>, !mode <native|fh1>, !theme <gen1|gen2|hex|garden|scifi>, !sounds <off|low|high>)", line);
    }
}

static void start_apps(void *arg) { fh1_apps_start(); }

// A new firmware counts as good once it has run for 10 s with the UI up; before that, a crash
// sends the bootloader back to the previous firmware.
static void mark_valid(void *arg) { fh1_ota_mark_valid(); }

// What the bottom bar shows.
static void ui_status(fh1_ui_status_t *st)
{
    char ssid[33], ip[16];
    st->wifi_up = fh1_wifi_status(ssid, sizeof(ssid), ip, sizeof(ip), &st->wifi_rssi);
    st->sd = (fh1_caps() & FH1_CAP_SD) != 0;
    fh1_board_battery_t b;
    if ((fh1_caps() & FH1_CAP_BATTERY) && fh1_board_battery(&b)) {
        st->battery = true;
        st->battery_pct = b.full ? 100 : b.pct;
        st->charging = b.charging;
        st->charged = b.full;
    }
    // The tray: the connected gamepads (shape, colour, battery) and the sound's volume.
    // A board's keys only while someone plays with them.
    fh1_gamepad_info_t g;
    int player;
    for (int i = 0; st->pads < 4 && fh1_gamepad_at(i, &g, &player); i++) {
        if (g.manual && player < 0) continue;
        const int k = st->pads++;
        st->pad[k].kind = g.kind;
        st->pad[k].rgb = g.rgb;
        st->pad[k].battery = g.battery ? (int8_t)(g.battery * 100 / 255) : -1;
    }
    st->sound = fh1_audio_available();
    st->volume = fh1_audio_master_volume();
}

void app_main(void)
{
    fh1_console_log_init();
    fh1_mem_diag_start();                      // where internal RAM goes (the console's "heap" op)
    // Why it started: a crash, a watchdog or a brownout shows here on the next boot (the console's log has it).
    static const char *const why[] = { "unknown", "power on", "external pin", "software restart", "crash (panic)",
                                       "interrupt watchdog", "task watchdog", "other watchdog", "deep sleep",
                                       "brownout", "SDIO", "USB", "JTAG", "eFuse error", "power glitch",
                                       "CPU lockup" };
    const esp_reset_reason_t rr = esp_reset_reason();
    ESP_LOGI(TAG, "FH1 starting (last reset: %s)", (unsigned)rr < sizeof(why) / sizeof(why[0]) ? why[rr] : "?");
    if (rr == ESP_RST_DEEPSLEEP) {                     // woken from being switched off: by what
        const esp_sleep_wakeup_cause_t wc = esp_sleep_get_wakeup_cause();
        ESP_LOGI(TAG, "woken from off by %s (pins 0x%llx)", wc == ESP_SLEEP_WAKEUP_EXT1 ? "a pin" : wc == ESP_SLEEP_WAKEUP_TIMER ? "the timer" : "?",
                 wc == ESP_SLEEP_WAKEUP_EXT1 ? (unsigned long long)esp_sleep_get_ext1_wakeup_status() : 0ULL);
    }
    // The boot screen: each step reports what it found (shown once the display is up).
    fh1_post_begin(7);
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t flash = 0;
    esp_flash_get_size(NULL, &flash);
    fh1_post(FH1_POST_INFO, "FH1", "BIOS %s", esp_app_get_description()->version);
    fh1_post(FH1_POST_OK, "CPU", "S3 r%d.%d %dx%dMHz", chip.revision / 100, chip.revision % 100, chip.cores,
             CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
    fh1_post(FH1_POST_OK, "Flash", "%luMB QIO %s", (unsigned long)(flash >> 20), CONFIG_ESPTOOLPY_FLASHFREQ);
    fh1_post(esp_psram_get_size() ? FH1_POST_OK : FH1_POST_FAIL, "PSRAM", "%uKB oct %dMHz",
             (unsigned)(esp_psram_get_size() / 1024), CONFIG_SPIRAM_SPEED);
    fh1_post(FH1_POST_OK, "RAM", "%uKB free", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    fh1_post_step();
    fh1_settings_init();
    fh1_i18n_init();
    fh1_post(FH1_POST_OK, "Settings", "NVS, lang %s", fh1_lang());
    fh1_post_step();
    // Local time: Brazil (UTC-3, no daylight saving) unless set otherwise.
    char tz[40];
    if (!fh1_settings_get_str("time", "tz", tz, sizeof(tz))) strlcpy(tz, "<-03>3", sizeof(tz));
    setenv("TZ", tz, 1);
    tzset();
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    fh1_input_init();
    fh1_events_init();
    esp_err_t st = fh1_storage_init();
    fh1_fs_info_t fi = { 0 };
    if (st == ESP_OK) fh1_int_info(&fi);
    fh1_post(st == ESP_OK ? FH1_POST_OK : FH1_POST_FAIL, "Storage", "/int %llu/%lluKB", fi.used / 1024, fi.total / 1024);
    fh1_post_step();
    fh1_users_init();                  // users and their data folders (after storage and settings)
    fh1_post(FH1_POST_OK, "Users", "%d, unit %.4s", fh1_users_count(), fh1_users_unit_id());
    esp_err_t disp = fh1_board_init();
    fh1_post_display_ready();
    fh1_post(disp == ESP_OK ? FH1_POST_OK : FH1_POST_FAIL, "Board", "%s", fh1_board_name());
    fh1_post(FH1_POST_OK, "Screen", "%dx%d %s", fh1_board_display_mode()->w, fh1_board_display_mode()->h,
             fh1_board_display_mode()->id);
    fh1_post_step();
    fh1_dev_register(&s_devinput);
    fh1_dev_register(&s_wifi);
    fh1_dev_register(&s_bridge);
    fh1_dev_register(&s_bridge_net);
    fh1_dev_register(&s_baudio[0]);
    fh1_dev_register(&s_baudio[1]);
    fh1_post(FH1_POST_INFO, "Devices", "%s", "");
    fh1_dev_start_all();
    for (size_t i = 0; i < fh1_dev_count(); i++) {      // each device as probed: what it found, or why not
        fh1_device_t *d = fh1_dev_at(i);
        fh1_post(d->state == FH1_DEV_READY ? FH1_POST_OK : d->state == FH1_DEV_ABSENT ? FH1_POST_WARN :
                 d->state == FH1_DEV_DISABLED ? FH1_POST_OFF : FH1_POST_FAIL,
                 d->id, "%s", d->state == FH1_DEV_READY ? d->info : d->reason);
    }
    fh1_post_step();
    fh1_post(FH1_POST_OK, "Caps", "0x%04lx", (unsigned long)fh1_caps());
    fh1_post(FH1_POST_INFO, "UI", "LVGL %d.%d, starting", LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR);
    fh1_post_step();
    fh1_post_end(900);                 // a moment to read it, then the window system draws over it
    ESP_ERROR_CHECK(fh1_ui_start());
    fh1_ui_set_status_fn(ui_status);
    fh1_ui_async(start_apps, NULL);
    serial_keys_start(on_command);
    fh1_console_set_command_fn(on_command);
    esp_timer_handle_t t;
    esp_timer_create_args_t ta = { .callback = mark_valid, .name = "ota_valid" };
    if (esp_timer_create(&ta, &t) == ESP_OK) esp_timer_start_once(t, 10 * 1000000);
    ESP_LOGI(TAG, "board: %s, capabilities 0x%08lx, console code %s", fh1_board_name(), (unsigned long)fh1_caps(),
             fh1_console_token());
}

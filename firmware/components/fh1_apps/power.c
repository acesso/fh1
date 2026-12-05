// Sleeping when nothing is pressed (any key from any source counts). Dimmed after a while, the screen dark after
// longer: a full-screen program frozen (it lends the screen, fh1_ui_sleep), the button lights off; any key wakes it
// and does nothing else. On every board; sooner on the cell than on USB. On the cell, a board that can (the FH1:
// fh1_board_can_rest) then rests: the CPU stopped, the screen asleep, the amp and the stick's power off, until a
// button; after OFF_AFTER_MS asleep it switches off (deep sleep: a button starts it again). Not while Bluetooth
// bridges run (resting would drop their links). "Desligar" in the System menu switches off at once.
#include "lvgl.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "fh1_ota.h"
#include "fh1_board.h"
#include "fh1_bridge.h"
#include "fh1_input.h"
#include "fh1_ui.h"
#include "fh1_events.h"
#include "fh1_sdk.h"
#include "apps_priv.h"
#include "fh1_app.h"

static const char *TAG = "power";

#define CELL_DIM_MS (60 * 1000)
#define CELL_DARK_MS (3 * 60 * 1000)
#define USB_DIM_MS (3 * 60 * 1000)
#define USB_DARK_MS (10 * 60 * 1000)
#define OFF_AFTER_MS (15 * 60 * 1000)        // dark that long on the cell: off
#define WAKE_WAIT_MS 2000                    // a rest ended: this long for the waking key, then rest again

enum { AWAKE, DIMMED, DARK };
static int s_state;
static uint8_t s_level;                      // the backlight before dimming
static int64_t s_dark_since, s_rest_end;     // ms

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

// A transfer coming in (a firmware update, a package, a file over Wi-Fi) keeps it awake: resting would cut it off.
static volatile int64_t s_busy_until;
static void on_transfer(fh1_event_id_t id, const void *data, size_t len, void *user) { s_busy_until = now_ms() + 20000; }

// An app that asks (SDK 0.14: a video playing) keeps it awake too, until it lets go or unloads.
static volatile bool s_app_awake;
void fh1_keep_awake(bool on) { s_app_awake = on; }

static bool on_cell(void)
{
    fh1_board_battery_t b;
    return fh1_board_battery(&b) && !b.charging && !b.full;
}

static void wake(void *arg)
{
    if (s_state == AWAKE) return;
    fh1_board_backlight_preview(s_level);
    if (s_state == DARK) {
        lights_dark(false);
        fh1_ui_sleep(false, NULL);
        ESP_LOGI(TAG, "awake");
    }
    s_state = AWAKE;
}

static void go_dark(void)
{
    fh1_board_backlight_preview(0);
    lights_dark(true);
    fh1_ui_sleep(true, wake);
    s_state = DARK;
    s_dark_since = s_rest_end = now_ms();
    ESP_LOGI(TAG, "dark (no key for a while)");
}

// The last step of the shutdown when switching off (fh1_system_power_off): the board's deep sleep. A firmware update
// not yet confirmed (main.c confirms it 10 s after starting) is confirmed first: the bootloader would take a start
// from off with the update still unconfirmed for a failed start and go back to the firmware before it.
static void off_now(void)
{
    fh1_ota_mark_valid();
    ESP_LOGI(TAG, "switching off");
    esp_wifi_stop();
    fh1_board_power_off();
}

// Switch off as the system restarts: the app closes and saves, the windows close one by one, then off.
void power_off(void) { fh1_system_power_off(); }

static void tick(lv_timer_t *t)
{
    const uint32_t idle = fh1_input_idle_ms();
    const bool cell = on_cell();
    if (now_ms() < s_busy_until || s_app_awake) {                     // receiving, or an app's video: awake
        if (s_state != AWAKE) wake(NULL);
        return;
    }
    if (s_state == DIMMED && idle < 1000) {                          // a key while dimmed: back at once
        wake(NULL);
        return;
    }
    if (s_state == AWAKE && idle >= (cell ? CELL_DIM_MS : USB_DIM_MS)) {
        s_level = fh1_board_backlight_level();
        fh1_board_backlight_preview(s_level / 4 > 3 ? s_level / 4 : 3);
        s_state = DIMMED;
    } else if (s_state == DIMMED && idle >= (cell ? CELL_DARK_MS : USB_DARK_MS)) {
        go_dark();
    } else if (s_state == DARK && cell && fh1_board_can_rest() && !fh1_bridge_ble_on() && now_ms() - s_rest_end >= WAKE_WAIT_MS) {
        const int64_t left = OFF_AFTER_MS - (now_ms() - s_dark_since);
        if (left <= 0) {
            power_off();
            return;
        }
        const bool wifi = esp_wifi_stop() == ESP_OK;
        const bool by_button = fh1_board_rest((uint32_t)(left < 1000 ? 1000 : left));
        if (wifi) esp_wifi_start();
        s_rest_end = now_ms();
        if (!by_button) power_off();                                  // asleep long enough: off
        // A button: the screen stays dark until its key comes through (it wakes the system and does nothing else).
    }
}

void power_init(void)
{
    fh1_event_subscribe(FH1_EV_TRANSFER, on_transfer, NULL);
    if (fh1_board_can_rest()) fh1_system_set_power_off(off_now);
    lv_timer_create(tick, 500, NULL);
}

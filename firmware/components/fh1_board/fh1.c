// The FH1 itself (hardware/wiring.md): an ST7789 320 x 240 over SPI, the face buttons and their lights on
// MCP23017 #1 (Menu too), the stick on the ADC as the D-pad, a PCF8563 clock and the codec's I2S, with the
// amplifier switched on through MCP23017 #2 and the ES8311's DAC set up over I2C, the micro-SD on the S3's SDMMC
// host (4-bit), the battery on the ADC and the QMI8658 IMU. Not yet: the radio. The SD card-detect
// line is MCP #1 GPB5. The button lights, L1's and R1's among them, each on or off (fh1_board_lights), by default lit while its
// button is held.
//
// The display is fed as the dev board's RGB panel is: everything draws into one 320 x 240 screen in PSRAM (the
// UI's flush, full-screen apps, the emulators), and a task sends it to the panel about 30 times a second over
// SPI DMA, in bands of lines copied (byte-swapped: the ST7789 takes the high byte first) into internal RAM.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>
#include "fh1_board.h"
#include "fh1_app.h"
#include "fh1_pcm5102a.h"
#include "fh1_devices.h"
#include "fh1_input.h"
#include "fh1_gamepad.h"
#include "fh1_settings.h"
#include "fh1_storage.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali_scheme.h"
#include "driver/pulse_cnt.h"
#include "soc/gpio_reg.h"
#include "soc/io_mux_reg.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "driver/rtc_io.h"

static const char *TAG = "board";

// GPIOs (hardware/wiring.md, "GPIO map").
#define PIN_LCD_SCK   12                // SPI2's IO_MUX pins (FSPICLK, FSPID): the bus can run past 40 MHz
#define PIN_LCD_MOSI  11
#define PIN_LCD_RST   48
#define PIN_LCD_DC    47
#define PIN_LCD_CS    38
#define PIN_LCD_BL    40
#define PIN_I2S_BCK   16
#define PIN_I2S_WS    10
#define PIN_I2S_DOUT  8                 // to the module's "DO" pin: its labels are the MCU's side (DO = the DAC's input)
#define PIN_I2S_MCK   18
#define PIN_I2S_DIN   14                // from the module's "DI" pin: the codec's ADC out (the mic)
#define PIN_I2C_SCL   1
#define PIN_I2C_SDA   3
#define PIN_STICK_X   2
#define PIN_STICK_Y   5
#define PIN_BATTERY   4                 // B+ through a 220k / 220k divider on the second board
#define PIN_MENU      0                 // the S3 mini's BOOT button, also Menu (the Menu switch is on MCP #1 GPA3)
#define PIN_INT       6                 // the expanders' interrupt (both, open-drain, mirrored): wakes the CPU from sleep
#define PIN_SD_CLK    45                // strapping pin: fine for CLK, which has no pull-up
#define PIN_SD_CMD    41
#define PIN_SD_D0     39
#define PIN_SD_D1     43                // UART0 TX: the console is on the USB port instead (sdkconfig.defaults.fh1)
#define PIN_SD_D2     42
#define PIN_SD_D3     44                // UART0 RX

#define LCD_W 320
#define LCD_H 240
#define BAND 20                         // lines per SPI transfer: two bands in internal RAM, 25 KB
// The display's SPI clock: 40 MHz. The built board shows artifacts at 80 (its hand-wired lanes; the module alone ran
// clean there), and the S3's SPI divides 80 MHz, so nothing lies between. Settable ("display"/"spi_mhz", !lcdmhz),
// read at start.
static int s_lcd_hz = 40 * 1000 * 1000;
// The shortest time between two sends to the panel: what the link carries a full frame in (31 ms at 40 MHz, 17 at
// 80), so at 80 MHz up to 60 changed screens a second, 30 at 40.
#define FRAME_MS (s_lcd_hz >= 80 * 1000 * 1000 ? 16 : s_lcd_hz >= 40 * 1000 * 1000 ? 33 : 66)

static const fh1_display_mode_t s_modes[] = { { "native", "FH1 320x240", LCD_W, LCD_H, 1, 1, 1 } };

int fh1_board_display_modes(const fh1_display_mode_t **modes)
{
    *modes = s_modes;
    return 1;
}
const fh1_display_mode_t *fh1_board_display_mode(void) { return &s_modes[0]; }
void fh1_board_display_set_mode(const char *id) {}
const char *fh1_board_name(void) { return "FH1"; }
const char *fh1_board_hostname(void) { return "fh1"; }
void fh1_board_frame_begin(void) {}
void fh1_board_frame_end(void) {}

// ── Display (display): the ST7789 and the task that keeps it fed ──

static esp_lcd_panel_handle_t s_panel;
// The board resting (fh1_board_rest): the keys and screen tasks hold still, then report it.
static volatile bool s_rest, s_keys_still, s_push_still, s_resync;
static uint16_t *s_src;                         // the screen, PSRAM
static uint16_t *s_band[2];                     // DMA bands, internal RAM
static SemaphoreHandle_t s_band_free[2];
static volatile uint32_t st_frames, st_fills, st_late, st_max_fill_us;
static int s_sending;                           // the band whose transfer completes next
#define BANDS (LCD_H / BAND)
// What changed since it was last sent, as one rectangle per band (x1 > x2: nothing): only that rectangle goes to
// the panel, so a blinking cursor costs its own pixels, not a band of 320 x 20. While a full-screen program draws
// into the framebuffer directly (s_direct), every band goes whole each frame.
typedef struct { int16_t x1, y1, x2, y2; } rect_t;
static rect_t s_dirty[BANDS] = { [0 ... BANDS - 1] = { 1, 0, 0, 0 } };   // empty: x1 > x2
static portMUX_TYPE s_dirty_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool s_direct;

static void mark(int x1, int y1, int x2, int y2)
{
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 >= LCD_W) x2 = LCD_W - 1;
    if (y2 >= LCD_H) y2 = LCD_H - 1;
    if (x1 > x2 || y1 > y2) return;
    taskENTER_CRITICAL(&s_dirty_mux);
    for (int b = y1 / BAND; b <= y2 / BAND; b++) {
        rect_t *r = &s_dirty[b];
        const int by1 = y1 > b * BAND ? y1 : b * BAND, by2 = y2 < b * BAND + BAND - 1 ? y2 : b * BAND + BAND - 1;
        if (r->x1 > r->x2) *r = (rect_t){ x1, by1, x2, by2 };
        else {
            if (x1 < r->x1) r->x1 = x1;
            if (x2 > r->x2) r->x2 = x2;
            if (by1 < r->y1) r->y1 = by1;
            if (by2 > r->y2) r->y2 = by2;
        }
    }
    taskEXIT_CRITICAL(&s_dirty_mux);
}

static bool on_band_sent(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *ed, void *ctx)
{
    BaseType_t woke = pdFALSE;
    xSemaphoreGiveFromISR(s_band_free[s_sending], &woke);
    s_sending ^= 1;
    return woke == pdTRUE;
}

static void push_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    int k = 0;
    rect_t todo[BANDS];
    for (;;) {
        if (s_rest) {                                    // the board resting: nothing sent
            s_push_still = true;
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        s_push_still = false;
        bool any = false;
        if (s_direct) {
            for (int b = 0; b < BANDS; b++) todo[b] = (rect_t){ 0, b * BAND, LCD_W - 1, b * BAND + BAND - 1 };
            any = true;
        } else {
            taskENTER_CRITICAL(&s_dirty_mux);
            for (int b = 0; b < BANDS; b++) {
                todo[b] = s_dirty[b];
                if (todo[b].x1 <= todo[b].x2) any = true;
                s_dirty[b] = (rect_t){ 1, 0, 0, 0 };
            }
            taskEXIT_CRITICAL(&s_dirty_mux);
        }
        for (int b = 0; b < BANDS && any; b++) {
            rect_t r = todo[b];
            if (r.x1 > r.x2) continue;
            // never more than the band: the DMA buffer holds one
            if (r.y1 < b * BAND) r.y1 = b * BAND;
            if (r.y2 > b * BAND + BAND - 1) r.y2 = b * BAND + BAND - 1;
            const int w = r.x2 - r.x1 + 1, h = r.y2 - r.y1 + 1;
            xSemaphoreTake(s_band_free[k], portMAX_DELAY);
            const int64_t t0 = esp_timer_get_time();
            uint16_t *dst = s_band[k];
            for (int y = 0; y < h; y++) {
                const uint16_t *src = s_src + (r.y1 + y) * LCD_W + r.x1;
                for (int x = 0; x < w; x++) *dst++ = (uint16_t)((src[x] >> 8) | (src[x] << 8));
            }
            const uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
            st_fills++;
            if (us > st_max_fill_us) st_max_fill_us = us;
            if (esp_lcd_panel_draw_bitmap(s_panel, r.x1, r.y1, r.x2 + 1, r.y2 + 1, s_band[k]) != ESP_OK) {
                xSemaphoreGive(s_band_free[k]);
                st_late++;
            }
            k ^= 1;
        }
        if (any) st_frames++;
        vTaskDelayUntil(&last, pdMS_TO_TICKS(FRAME_MS));
    }
}

static esp_err_t lcd_init(void)
{
    const int mhz = fh1_settings_get_u8("display", "spi_mhz", 40);
    s_lcd_hz = (mhz >= 10 && mhz <= 80 ? mhz : 40) * 1000 * 1000;
    s_src = heap_caps_calloc(LCD_W * LCD_H, 2, MALLOC_CAP_SPIRAM);
    for (int k = 0; k < 2; k++) {
        s_band[k] = heap_caps_malloc(BAND * LCD_W * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        s_band_free[k] = xSemaphoreCreateBinary();
        if (!s_band[k] || !s_band_free[k]) return ESP_ERR_NO_MEM;
        xSemaphoreGive(s_band_free[k]);
    }
    if (!s_src) return ESP_ERR_NO_MEM;
    const spi_bus_config_t bus = { .mosi_io_num = PIN_LCD_MOSI, .miso_io_num = -1, .sclk_io_num = PIN_LCD_SCK,
                                   .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = BAND * LCD_W * 2 };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi bus");
    esp_lcd_panel_io_handle_t io;
    const esp_lcd_panel_io_spi_config_t ioc = { .cs_gpio_num = PIN_LCD_CS, .dc_gpio_num = PIN_LCD_DC, .spi_mode = 0,
                                                .pclk_hz = s_lcd_hz, .trans_queue_depth = 4,
                                                .on_color_trans_done = on_band_sent, .lcd_cmd_bits = 8, .lcd_param_bits = 8 };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &ioc, &io), TAG, "panel io");
    const esp_lcd_panel_dev_config_t pc = { .reset_gpio_num = PIN_LCD_RST, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
                                            .bits_per_pixel = 16 };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(io, &pc, &s_panel), TAG, "st7789");
    esp_lcd_panel_reset(s_panel);
    esp_lcd_panel_init(s_panel);
    esp_lcd_panel_invert_color(s_panel, false);          // the chosen 2.8" module shows true colours without INVON
    esp_lcd_panel_swap_xy(s_panel, true);                // the 240 x 320 module, landscape
    esp_lcd_panel_mirror(s_panel, false, true);
    esp_lcd_panel_disp_on_off(s_panel, true);
    mark(0, 0, LCD_W - 1, LCD_H - 1);                    // the first frame: all of it
    xTaskCreatePinnedToCore(push_task, "lcd_push", 3072, NULL, 4, NULL, 0);
    return ESP_OK;
}

uint16_t *fh1_board_framebuffer(int *w, int *h)
{
    *w = LCD_W;
    *h = LCD_H;
    return s_src;
}

void fh1_board_flush(int x1, int y1, int x2, int y2, const uint16_t *px)
{
    const int w = x2 - x1 + 1;
    for (int y = y1; y <= y2; y++) memcpy(s_src + y * LCD_W + x1, px + (y - y1) * w, w * 2);
    mark(x1, y1, x2, y2);            // after the copy: an area the push task is sending meanwhile goes again next frame
}

void fh1_board_changed(int y1, int y2) { mark(0, y1, LCD_W - 1, y2); }

void fh1_board_direct(bool on)
{
    s_direct = on;
    if (!on) mark(0, 0, LCD_W - 1, LCD_H - 1);       // the program's last picture, once more
}

void fh1_board_display_stats(fh1_display_stats_t *out, bool reset)
{
    memset(out, 0, sizeof(*out));
    out->frames = st_frames;
    out->fills = st_fills;
    out->late_fills = st_late;
    out->max_fill_us = st_max_fill_us;
    if (reset) st_frames = st_fills = st_late = st_max_fill_us = 0;
}

static esp_err_t disp_probe(fh1_device_t *d)
{
    snprintf(d->info, sizeof(d->info), "ST7789 320x240, SPI %d MHz", s_lcd_hz / 1000000);
    return s_panel ? ESP_OK : ESP_FAIL;
}
static const fh1_driver_t s_disp_drv = { .name = "st7789", .probe = disp_probe };

// ── Backlight (display.backlight): PWM on GPIO40 ──

static bool s_backlight_ready;
uint8_t fh1_board_backlight_level(void) { return fh1_settings_get_u8("display", "bl", 80); }

static void bl_apply(uint8_t pct)
{
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, (pct * 1023) / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void pwm_init(int pin, ledc_timer_t timer, ledc_channel_t ch, uint32_t hz)
{
    gpio_hold_dis(pin);                                  // held low through a deep sleep (fh1_board_power_off)
    const ledc_timer_config_t t = { .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
                                    .timer_num = timer, .freq_hz = hz, .clk_cfg = LEDC_AUTO_CLK };
    const ledc_channel_config_t c = { .gpio_num = pin, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = ch,
                                      .timer_sel = timer, .duty = 0 };
    ledc_timer_config(&t);
    ledc_channel_config(&c);
}

static esp_err_t bl_probe(fh1_device_t *d)
{
    static bool done;
    if (!done) pwm_init(PIN_LCD_BL, LEDC_TIMER_0, LEDC_CHANNEL_0, 5000), done = true;
    strlcpy(d->info, "PWM on GPIO40", sizeof(d->info));
    return ESP_OK;
}
static esp_err_t bl_start(fh1_device_t *d) { s_backlight_ready = true; bl_apply(fh1_board_backlight_level()); return ESP_OK; }
static void bl_stop(fh1_device_t *d) { bl_apply(0); s_backlight_ready = false; }
void fh1_board_backlight_preview(uint8_t pct) { if (s_backlight_ready) bl_apply(pct > 100 ? 100 : pct); }
void fh1_board_backlight(uint8_t pct)
{
    fh1_settings_set_u8("display", "bl", pct > 100 ? 100 : pct);
    if (s_backlight_ready) bl_apply(pct > 100 ? 100 : pct);
}
static const fh1_driver_t s_bl_drv = { .name = "ledc", .probe = bl_probe, .start = bl_start, .stop = bl_stop };

// ── I2C (SDA 3, SCL 1): the codec, both expanders, the clock and the IMU ──

static i2c_master_bus_handle_t s_i2c;
static i2c_master_dev_handle_t s_mcp1, s_mcp2;

enum { MCP_GPINTENA = 0x04, MCP_GPINTENB = 0x05 };
enum { MCP_IODIRA = 0x00, MCP_IODIRB = 0x01, MCP_IOCON = 0x0A, MCP_GPPUA = 0x0C, MCP_GPPUB = 0x0D, MCP_GPIOA = 0x12, MCP_GPIOB = 0x13, MCP_OLATA = 0x14,
       MCP_OLATB = 0x15 };
// MCP #1's outputs besides the lights (it lies chip down: its B side is the row nearer the single row,
// hardware/wiring.md): the stick powered (GPB1).
#define MCP1_GPA_FIXED 0x00
#define MCP1_GPB_FIXED 0x02
// The face buttons' LEDs on MCP #1, in FH1_LIGHT_* order (red, yellow, blue, green); port 0 = GPA, 1 = GPB.
static const struct { uint8_t port, bit; } s_face_led[4] = { { 0, 7 }, { 0, 4 }, { 1, 4 }, { 1, 7 } };
// Which of them are lit by a high pin (anode on the pin, resistor to GND); the others by a low one (cathode on the
// pin, resistor to VSYS). Changed at run time with !ledhi.
static volatile uint32_t s_led_hi = FH1_LIGHT_RED | FH1_LIGHT_YELLOW | FH1_LIGHT_BLUE | FH1_LIGHT_GREEN;

// MCP #1's GPA and GPB levels with these face lights (FH1_LIGHT_*) lit.
static void mcp1_levels(uint32_t lit, uint8_t out[2])
{
    out[0] = MCP1_GPA_FIXED;
    out[1] = MCP1_GPB_FIXED;
    for (int k = 0; k < 4; k++)
        if (((lit >> k) & 1) == ((s_led_hi >> k) & 1)) out[s_face_led[k].port] |= 1u << s_face_led[k].bit;
}

static esp_err_t mcp_write(i2c_master_dev_handle_t d, uint8_t reg, uint8_t v)
{
    const uint8_t b[2] = { reg, v };
    return i2c_master_transmit(d, b, 2, 50);
}

static esp_err_t mcp_read2(i2c_master_dev_handle_t d, uint8_t reg, uint8_t out[2])
{
    return i2c_master_transmit_receive(d, &reg, 1, out, 2, 50);
}

static i2c_master_dev_handle_t i2c_dev(uint8_t addr)
{
    i2c_master_dev_handle_t h = NULL;
    if (i2c_master_probe(s_i2c, addr, 30) != ESP_OK) return NULL;
    const i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addr, .scl_speed_hz = 400000 };
    return i2c_master_bus_add_device(s_i2c, &dc, &h) == ESP_OK ? h : NULL;
}

// MCP #2 (on the second board), set up once it answers: at boot, or later from !i2c.
// MCP #2's GPB: the amp on (B5). L1's LED on A3 and R1's on A1 (high = lit), their buttons on A2 and A0.
#define MCP2_GPB_IDLE 0x20
#define MCP2_LED_L1   0x08
#define MCP2_LED_R1   0x02
#define MCP2_BTN_L1   0x04
#define MCP2_BTN_R1   0x01
#define MCP2_GPPUA    0x45        // A0 R1, A2 L1, A6 free; CHRG's and STDBY's (A4, A5) only while read
static uint8_t s_mcp2_olata;
static volatile int s_stick_xy[2] = { -1, -1 };   // the stick's last reading, as the device's x and y (!stick)
static fh1_stick_info_t s_stick_info;              // and through its filter (!stick)
static volatile int32_t s_lights_on = -1;   // fh1_board_lights: -1 each lit while its button is held, else FH1_LIGHT_*

static void mcp2_setup(void)
{
    if (!s_mcp2) return;
    // On the second board, at 0x20 (A0-A2 free; MCP #1 takes 0x21). Its INT pins mirrored and open-drain: ITB joins
    // MCP #1's INT on GPIO6. Outputs: B5 the amp enable (on), L1's LED on A3 and R1's on A1 (off; high = lit), the
    // output-only A7 and B7 (free, low). The rest inputs with pull-ups: A2 L1, A0 R1, B4 the gyro's INT, B1 the RTC's
    // INT (low = pressed or active); A6, B0, B2, B3, B6 free.
    // A4 the charger's CHRG and A5 its STDBY (low = charging / charged) get their pull-ups only while read
    // (charger_read): held up, they feed the charger chip through its pins with no USB in, and its red LED glows.
    mcp_write(s_mcp2, MCP_IOCON, 0x44);
    mcp_write(s_mcp2, MCP_OLATA, 0x00);
    mcp_write(s_mcp2, MCP_IODIRA, 0x75);
    mcp_write(s_mcp2, MCP_GPPUA, MCP2_GPPUA);
    mcp_write(s_mcp2, MCP_OLATB, MCP2_GPB_IDLE);
    mcp_write(s_mcp2, MCP_IODIRB, 0x5F);
    mcp_write(s_mcp2, MCP_GPPUB, 0x5F);
    s_mcp2_olata = 0;
}

// MCP #2's GPIOA and GPIOB, with CHRG's and STDBY's pull-ups on just for the read.
static esp_err_t charger_read(uint8_t ab[2])
{
    esp_err_t err = mcp_write(s_mcp2, MCP_GPPUA, MCP2_GPPUA | 0x30);
    if (err == ESP_OK) err = mcp_read2(s_mcp2, MCP_GPIOA, ab);
    mcp_write(s_mcp2, MCP_GPPUA, MCP2_GPPUA);
    return err;
}

// The ES8311 (0x18), on the second board: its DAC on, fed by the S3's I2S as a slave with MCLK at 256 x the rate
// (GPIO18), which every rate shares (the clock dividers stay 1). Registers as in Espressif's esp_codec_dev driver.
static i2c_master_dev_handle_t s_codec;

// The codec's clock: made inside from BCK (32 fs, times 8; the default), or MCLK on GPIO18 (256 fs). Over the
// board-to-board cable the 8 MHz MCLK arrives too ragged to clock the codec and rings into SCL; from BCK it plays
// clean, and the MCK wire, held low, shields SCL (setting audio/clk_bck, !codecclk).
static bool s_clk_bck;

static void es8311_setup(void)
{
    if (!s_codec) s_codec = i2c_dev(0x18);
    i2c_master_dev_handle_t c = s_codec;
    if (!c) {
        ESP_LOGW(TAG, "ES8311 missing");
        return;
    }
    static const uint8_t regs[][2] = {
        { 0x45, 0x00 },
        { 0x01, 0x30 }, { 0x02, 0x00 }, { 0x03, 0x10 }, { 0x16, 0x24 }, { 0x04, 0x10 }, { 0x05, 0x00 },
        { 0x0B, 0x00 }, { 0x0C, 0x00 }, { 0x10, 0x1F }, { 0x11, 0x7F },
        { 0x00, 0x80 },                 // slave, powered up
        { 0x01, 0x3F },                 // all clocks on, MCLK from the MCLK pin
        { 0x06, 0x03 },                 // SCLK not inverted; BCLK divider (master only)
        { 0x13, 0x10 }, { 0x1B, 0x0A }, { 0x1C, 0x6A },
        // MCLK = 256 fs: pre-divider and multiplier 1, ADC and DAC dividers 1, single speed, LRCK = MCLK / 256
        { 0x02, 0x00 }, { 0x05, 0x00 }, { 0x03, 0x10 }, { 0x04, 0x10 }, { 0x07, 0x00 }, { 0x08, 0xFF },
        { 0x09, 0x0C },                 // DAC in: I2S, 16-bit, not muted
        { 0x0A, 0x0C },                 // ADC out: I2S, 16-bit
        { 0x17, 0xBF }, { 0x0E, 0x02 }, { 0x12, 0x00 }, { 0x14, 0x1A }, { 0x0D, 0x01 }, { 0x15, 0x40 },
        { 0x37, 0x48 }, { 0x45, 0x00 },     // DAC: EQ bypassed, soft ramp on mute and volume (rate 4)
        { 0x31, 0x00 },                 // DAC not muted
        { 0x32, 0xBF },                 // DAC volume 0 dB (the system volume scales the samples)
    };
    esp_err_t err = ESP_OK;
    for (size_t i = 0; i < sizeof(regs) / sizeof(regs[0]) && err == ESP_OK; i++) {
        const uint8_t b[2] = { regs[i][0], regs[i][1] };
        err = i2c_master_transmit(c, b, 2, 50);
    }
    // From BCK: MCLK_SEL to SCLK, and the clock multiplied by 8 (16-bit stereo: BCK = 32 fs, the dividers want 256 fs).
    static const uint8_t from_bck[][2] = { { 0x01, 0xBF }, { 0x02, 0x18 } };
    for (size_t i = 0; s_clk_bck && i < 2 && err == ESP_OK; i++) err = i2c_master_transmit(c, from_bck[i], 2, 50);
    uint8_t id[2] = { 0 }, r = 0xFD;
    i2c_master_transmit_receive(c, &r, 1, &id[0], 1, 50);
    r = 0xFE;
    i2c_master_transmit_receive(c, &r, 1, &id[1], 1, 50);
    ESP_LOGI(TAG, "ES8311: chip id %02X%02X, clock from %s, DAC %s", id[0], id[1], s_clk_bck ? "BCK" : "MCLK",
             err == ESP_OK ? "on" : esp_err_to_name(err));
}

// The system volume in the codec's DAC volume (0.5 dB steps, 0xBF = 0 dB): the samples go out at full scale, so a low
// volume keeps all 16 bits. The same curve as the samples' gain was (pct squared: 40 log10 dB), 0 % muted.
static void es8311_volume(uint8_t pct)
{
    if (!s_codec) return;
    int reg = 0;
    if (pct > 0) {
        reg = 0xBF + (int)lroundf(2.0f * 40.0f * log10f(pct / 100.0f));
        if (reg < 1) reg = 1;
    }
    const uint8_t b[2] = { 0x32, (uint8_t)reg };
    i2c_master_transmit(s_codec, b, 2, 50);
}

// Around a sample rate change: BCK, which clocks the codec, stops and comes back at another rate, and the DAC pops.
// Muted (the codec's soft ramp, reg 0x37) before, unmuted once its clock has settled.
static void es8311_clock_change(bool before)
{
    if (!s_codec) return;
    if (!before) vTaskDelay(pdMS_TO_TICKS(40));
    const uint8_t b[2] = { 0x31, before ? 0x60 : 0x00 };
    i2c_master_transmit(s_codec, b, 2, 50);
    if (before) vTaskDelay(pdMS_TO_TICKS(10));         // the ramp down
}

static void i2c_init(void)
{
    const i2c_master_bus_config_t bc = { .i2c_port = 0, .sda_io_num = PIN_I2C_SDA, .scl_io_num = PIN_I2C_SCL,
                                         .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
                                         .flags.enable_internal_pullup = true };
    if (i2c_new_master_bus(&bc, &s_i2c) != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus failed");
        return;
    }
    s_mcp1 = i2c_dev(0x21);
    s_mcp2 = i2c_dev(0x20);
    if (s_mcp1) {
        // Chip down, its pin rows facing the buttons (hardware/wiring.md). Its INT pins mirrored and open-drain, INTB
        // on GPIO6 with MCP #2's. Inputs with pull-ups: GPA6 red, GPA5 yellow, GPB6 blue, GPB3 green, GPA2 Start,
        // GPB2 Select, GPA3 Menu, GPB5 card detect; GPA1, GPA0 and GPB0 spare (inputs, so a switch soldered there is safe).
        // Outputs: the LEDs' anodes (high = lit), GPA7 red (output only), GPA4 yellow, GPB4 blue, GPB7 green (output only); GPB1 the
        // stick's power.
        uint8_t lv[2];
        mcp1_levels(0, lv);
        mcp_write(s_mcp1, MCP_IOCON, 0x44);
        mcp_write(s_mcp1, MCP_OLATA, lv[0]);
        mcp_write(s_mcp1, MCP_IODIRA, 0x6F);
        mcp_write(s_mcp1, MCP_GPPUA, 0x6F);
        mcp_write(s_mcp1, MCP_OLATB, lv[1]);
        mcp_write(s_mcp1, MCP_IODIRB, 0x6D);
        mcp_write(s_mcp1, MCP_GPPUB, 0x6D);
    }
    mcp2_setup();
    es8311_setup();
    ESP_LOGI(TAG, "I2C: MCP23017 #1 %s, #2 %s", s_mcp1 ? "found" : "missing", s_mcp2 ? "found" : "missing");
}

// The battery (read below, by the keys task).
static adc_channel_t s_ch_bat;
static adc_cali_handle_t s_bat_cali;
static volatile bool s_bat_adc;
static volatile int s_bat_mv, s_bat_pct = -1;      // 0 / -1: unknown (the line not wired: the pin floats)
static volatile uint8_t s_bat_chg;                 // bit 0: CHRG low (charging), bit 1: STDBY low (charged)
static void battery_poll(void);

// Serial commands for bring-up (main.c's !commands): !i2c lists every address that answers and sets MCP #2 up if
// it answers late (a bus fixed with the power on); !power reads the charger's status through MCP #2 and the battery; !imu reads
// the motion sensor; !rtc [set] reads the clock (set: from the system time); !lcdmhz <10-80>
// sets the display's SPI clock and restarts; !codec sets the ES8311 up again; !codecclk bck|mck picks its clock
// (restarts); !i2sdrive <0-4> the I2S pins' drive strength (restarts); !clocks counts the
// I2S pins' edges.
static i2c_master_dev_handle_t s_rtc, s_imu;
static time_t rtc_read(bool *lost);
static esp_err_t rtc_write(time_t t);
static esp_err_t imu_read(int a[3], int g[3], int *temp);
static int s_bat_raw, s_bat_lo, s_bat_hi;              // the last read's average (B+, mV), lowest and highest sample

bool fh1_board_command(const char *line)
{
    if (!s_i2c) return false;
    if (strcmp(line, "i2c") == 0) {
        char found[128] = "";
        for (int a = 0x08; a < 0x78; a++) {
            if (i2c_master_probe(s_i2c, a, 20) == ESP_OK) {
                char t[8];
                snprintf(t, sizeof(t), " 0x%02X", a);
                strlcat(found, t, sizeof(found));
            }
        }
        ESP_LOGI(TAG, "I2C scan (SDA %d, SCL %d):%s", PIN_I2C_SDA, PIN_I2C_SCL, found[0] ? found : " nothing");
        if (!s_mcp2 && (s_mcp2 = i2c_dev(0x20)) != NULL) {
            mcp2_setup();
            ESP_LOGI(TAG, "MCP23017 #2 found, set up");
        }
        return true;
    }
    int mhz;
    if (sscanf(line, "lcdmhz %d", &mhz) == 1) {
        if (mhz < 10 || mhz > 80) {
            ESP_LOGW(TAG, "lcdmhz: 10 to 80");
        } else {
            fh1_settings_set_u8("display", "spi_mhz", mhz);
            ESP_LOGI(TAG, "display SPI %d MHz from the next start; restarting", mhz);
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_restart();
        }
        return true;
    }
    if (strcmp(line, "codecclk bck") == 0 || strcmp(line, "codecclk mck") == 0) {
        fh1_settings_set_u8("audio", "clk_bck", line[9] == 'b');
        ESP_LOGI(TAG, "codec clock from %s from the next start; restarting", line[9] == 'b' ? "BCK" : "MCLK");
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    }
    if (strncmp(line, "clocks", 6) == 0 && (line[6] == 0 || line[6] == ' ')) {
        const int glitch_ns = line[6] ? atoi(line + 7) : 0;     // !clocks <ns>: ignore pulses shorter than that
        // What the S3 puts out on the I2S pins, counted on the pins themselves (the pulse counter reads an output
        // pad): rising edges in 2 ms, as a frequency. The sound output must be on.
        static const struct { int pin; const char *name; } pins[] = {
            { PIN_I2S_MCK, "MCK" }, { PIN_I2S_BCK, "BCK" }, { PIN_I2S_WS, "WS" }, { PIN_I2S_DOUT, "DOUT" }, { PIN_I2S_DIN, "DIN" },
        };
        char t[360] = "";
        for (int i = 0; i < 5; i++) {
            pcnt_unit_handle_t u = NULL;
            pcnt_channel_handle_t ch = NULL;
            const pcnt_unit_config_t uc = { .low_limit = -1, .high_limit = 32767 };
            const pcnt_chan_config_t cc = { .edge_gpio_num = pins[i].pin, .level_gpio_num = -1 };
            int count = -1;
            if (pcnt_new_unit(&uc, &u) == ESP_OK && pcnt_new_channel(u, &cc, &ch) == ESP_OK &&
                pcnt_channel_set_edge_action(ch, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_HOLD) == ESP_OK &&
                (!glitch_ns || pcnt_unit_set_glitch_filter(u, &(pcnt_glitch_filter_config_t){ .max_glitch_ns = glitch_ns }) == ESP_OK) &&
                pcnt_unit_enable(u) == ESP_OK && pcnt_unit_clear_count(u) == ESP_OK && pcnt_unit_start(u) == ESP_OK) {
                esp_rom_delay_us(2000);
                pcnt_unit_stop(u);
                pcnt_unit_get_count(u, &count);
                pcnt_unit_disable(u);
            }
            if (ch) pcnt_del_channel(ch);
            if (u) pcnt_del_unit(u);
            int high = 0;                       // the share of time high (the counter left the pad's input on)
            for (int k = 0; k < 4000; k++) high += gpio_get_level(pins[i].pin);
            // The GPIO matrix: the output signal routed to the pad, whether its output is enabled, the IO_MUX function.
            const int pin = pins[i].pin;
            const uint32_t sel = REG_READ(GPIO_FUNC0_OUT_SEL_CFG_REG + 4 * pin) & 0x1FF;
            const bool oe = (REG_READ(GPIO_ENABLE_REG) >> pin) & 1;
            const uint32_t mux = (REG_READ(IO_MUX_GPIO0_REG + 4 * pin) >> MCU_SEL_S) & MCU_SEL_V;
            char x[72];
            snprintf(x, sizeof(x), " %s(%d) %d kHz%s %d%% sig %u oe %d f%u", pins[i].name, pin, count < 0 ? -1 : count / 2,
                     count >= 32767 ? "+" : "", high / 40, (unsigned)sel, oe, (unsigned)mux);
            strlcat(t, x, sizeof(t));
        }
        ESP_LOGI(TAG, "clocks:%s", t);
        return true;
    }
    int probe;
    if (sscanf(line, "pin %d", &probe) == 1 && GPIO_IS_VALID_GPIO(probe)) {
        // What holds a pad (the sound output off for an I2S pin): its level with the internal pull-up, then the
        // pull-down, as an input. Both 1: driven high from outside; both 0: driven low; 1 then 0: floating.
        gpio_config_t g = { .pin_bit_mask = 1ULL << probe, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
        gpio_config(&g);
        esp_rom_delay_us(2000);
        const int up = gpio_get_level(probe);
        g.pull_up_en = GPIO_PULLUP_DISABLE, g.pull_down_en = GPIO_PULLDOWN_ENABLE;
        gpio_config(&g);
        esp_rom_delay_us(2000);
        const int down = gpio_get_level(probe);
        // Then driven high for 1 ms at full strength, read back on its own input: 0 means a hard short to GND (or a
        // stronger output) on the line.
        gpio_config_t o = { .pin_bit_mask = 1ULL << probe, .mode = GPIO_MODE_INPUT_OUTPUT };
        gpio_config(&o);
        gpio_set_drive_capability(probe, GPIO_DRIVE_CAP_3);
        gpio_set_level(probe, 1);
        esp_rom_delay_us(1000);
        const int forced = gpio_get_level(probe);
        gpio_set_level(probe, 0);
        gpio_reset_pin(probe);
        ESP_LOGI(TAG, "pin %d: pulled up %d, pulled down %d: %s; driven high, reads %d", probe, up, down,
                 up && down ? "driven high" : !up && !down ? "driven low" : up ? "floating" : "odd", forced);
        return true;
    }
    int drive;
    if (sscanf(line, "i2sdrive %d", &drive) == 1) {
        if (drive < 0 || drive > 4) {
            ESP_LOGW(TAG, "i2sdrive: 1 (weakest) to 4, 0 the default");
        } else {
            fh1_settings_set_u8("audio", "drive", drive);
            ESP_LOGI(TAG, "I2S drive %d from the next start; restarting", drive);
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_restart();
        }
        return true;
    }
    if (strcmp(line, "codec") == 0) {
        es8311_setup();
        return true;
    }
    if (strcmp(line, "codecregs") == 0) {
        char t[200] = "";
        if (!s_codec) ESP_LOGW(TAG, "ES8311 missing");
        for (int r = 0; s_codec && r <= 0x45; r++) {
            uint8_t reg = r, v = 0;
            const esp_err_t e = i2c_master_transmit_receive(s_codec, &reg, 1, &v, 1, 50);
            if (e != ESP_OK) {
                ESP_LOGW(TAG, "ES8311 %02X: %s", r, esp_err_to_name(e));
                break;
            }
            char x[6];
            snprintf(x, sizeof(x), " %02X", v);
            strlcat(t, x, sizeof(t));
            if (r % 16 == 15 || r == 0x45) {
                ESP_LOGI(TAG, "ES8311 %02X:%s", r & ~15, t);
                t[0] = 0;
            }
        }
        return true;
    }
    if (strcmp(line, "off") == 0) {                     // !off: switched off as System > Switch off (the shutdown first)
        fh1_system_power_off();
        return true;
    }
    if (strcmp(line, "stick") == 0) {
        // The stick's last reading (0-4095, about 2048 centred), as the device's axes.
        // Then through the filter (fh1_stick.h), in the gamepads' units (-512..511): raw, the centre it follows, the
        // steady values and the keys (keys at 232 from the centre, let go under 136).
        const fh1_stick_info_t i = s_stick_info;
        ESP_LOGI(TAG, "stick: x %d, y %d (0-4095); raw %d,%d, centre %d,%d, out %d,%d, keys %s%s%s%s", s_stick_xy[0],
                 s_stick_xy[1], i.raw_x, i.raw_y, i.centre_x, i.centre_y, i.x, i.y, i.keys & FH1_STICK_LEFT ? "L" : "",
                 i.keys & FH1_STICK_RIGHT ? "R" : "", i.keys & FH1_STICK_UP ? "U" : "", i.keys & FH1_STICK_DOWN ? "D" : "");
        return true;
    }
    if (strcmp(line, "l1r1") == 0) {
        // L1's and R1's buttons, read on MCP #2 (A2, A0).
        uint8_t ab[2];
        if (!s_mcp2 || mcp_read2(s_mcp2, MCP_GPIOA, ab) != ESP_OK) {
            ESP_LOGW(TAG, "l1r1: MCP23017 #2 %s", s_mcp2 ? "not answering" : "missing (try !i2c)");
            return true;
        }
        ESP_LOGI(TAG, "l1r1: L1 %s, R1 %s", ab[0] & MCP2_BTN_L1 ? "up" : "pressed",
                 ab[0] & MCP2_BTN_R1 ? "up" : "pressed");
        return true;
    }
    if (strncmp(line, "lights", 6) == 0 && (line[6] == 0 || line[6] == ' ')) {
        // !lights [auto | off | red yellow blue green l1 r1 ...]: exactly these lit, or back to each lit while its
        // button is held. The names in FH1_LIGHT_* order.
        static const char *const names[6] = { "red", "yellow", "blue", "green", "l1", "r1" };
        int32_t on = 0;
        bool bad = false;
        char w[8];
        int n = 0;
        for (const char *p = line + 6; sscanf(p, " %7s%n", w, &n) == 1; p += n) {
            int k = 0;
            while (k < 6 && strcasecmp(w, names[k]) != 0) k++;
            if (strcmp(w, "auto") == 0) on = -1;
            else if (strcmp(w, "off") == 0) on = 0;
            else if (k < 6 && on >= 0) on |= 1 << k;
            else bad = true;
        }
        if (bad) ESP_LOGW(TAG, "lights [auto | off | red yellow blue green l1 r1 ...]");
        else if (line[6]) fh1_board_lights(on);
        const int32_t now = s_lights_on;
        char t[48] = "";
        for (int i = 0; i < 6; i++)
            if (now >= 0 && (now & (1 << i))) strlcat(t, " ", sizeof(t)), strlcat(t, names[i], sizeof(t));
        ESP_LOGI(TAG, "lights: %s%s", now < 0 ? "each lit while its button is held" : now ? "on:" : "all off", t);
        return true;
    }
    if (strncmp(line, "ledhi", 5) == 0 && (line[5] == 0 || line[5] == ' ')) {
        // !ledhi [none | red yellow blue green ...]: the face LEDs lit by a high pin (resistor to GND), the others by
        // a low one (resistor to VSYS). Until the next boot.
        static const char *const names[4] = { "red", "yellow", "blue", "green" };
        uint32_t hi = 0;
        bool bad = false;
        char w[8];
        int n = 0;
        for (const char *p = line + 5; sscanf(p, " %7s%n", w, &n) == 1; p += n) {
            int k = 0;
            while (k < 4 && strcasecmp(w, names[k]) != 0) k++;
            if (k < 4) hi |= 1u << k;
            else if (strcmp(w, "none") != 0) bad = true;
        }
        if (bad) ESP_LOGW(TAG, "ledhi [none | red yellow blue green ...]");
        else if (line[5]) s_led_hi = hi;
        char t[40] = "";
        for (int i = 0; i < 4; i++) strlcat(t, (s_led_hi >> i) & 1 ? " " : "", sizeof(t)), strlcat(t, (s_led_hi >> i) & 1 ? names[i] : "", sizeof(t));
        ESP_LOGI(TAG, "ledhi: lit by a high pin:%s", s_led_hi ? t : " none");
        return true;
    }
    if (strcmp(line, "imu") == 0) {
        int a[3], g[3], t;
        if (imu_read(a, g, &t) != ESP_OK) ESP_LOGW(TAG, "imu: QMI8658 %s", s_imu ? "not answering" : "missing");
        else ESP_LOGI(TAG, "imu: accel %d %d %d mg, gyro %d.%d %d.%d %d.%d deg/s, %d.%d C", a[0], a[1], a[2], g[0] / 10,
                      abs(g[0] % 10), g[1] / 10, abs(g[1] % 10), g[2] / 10, abs(g[2] % 10), t / 10, abs(t % 10));
        return true;
    }
    if (strcmp(line, "rtc") == 0 || strcmp(line, "rtc set") == 0) {
        // !rtc reads the clock (UTC); !rtc set writes the system time to it (set by itself when the network time comes).
        if (line[3] && time(NULL) < 1700000000) {
            ESP_LOGW(TAG, "rtc set: no system time yet (no network time)");
            return true;
        }
        if (line[3]) ESP_LOGI(TAG, "rtc set: %s", esp_err_to_name(rtc_write(time(NULL))));
        bool lost = false;
        const time_t t = rtc_read(&lost), now = time(NULL);
        char a[24] = "?", b[24];
        struct tm tm;
        if (t >= 0) strftime(a, sizeof(a), "%Y-%m-%d %H:%M:%S", gmtime_r(&t, &tm));
        strftime(b, sizeof(b), "%Y-%m-%d %H:%M:%S", gmtime_r(&now, &tm));
        if (t < 0) ESP_LOGW(TAG, "rtc: PCF8563 %s", s_rtc ? "not answering" : "missing");
        else ESP_LOGI(TAG, "rtc: %s UTC%s; system %s UTC (%+lld s)", a, lost ? " (time lost: not set since power-up)" : "",
                      b, (long long)(t - now));
        return true;
    }
    if (strcmp(line, "mcp") == 0) {     // both expanders' ports; MCP #1 GPB5 is the SD socket's DET (high: a card in)
        uint8_t ab[2];
        if (s_mcp1 && mcp_read2(s_mcp1, MCP_GPIOA, ab) == ESP_OK)
            ESP_LOGI(TAG, "mcp: #1 (0x21) GPIOA 0x%02X GPIOB 0x%02X; SD DET %s", ab[0], ab[1], ab[1] & 0x20 ? "high (card in)" : "low (no card)");
        else ESP_LOGW(TAG, "mcp: #1 (0x21) %s", s_mcp1 ? "not answering" : "missing");
        if (s_mcp2 && mcp_read2(s_mcp2, MCP_GPIOA, ab) == ESP_OK) ESP_LOGI(TAG, "mcp: #2 (0x20) GPIOA 0x%02X GPIOB 0x%02X", ab[0], ab[1]);
        else ESP_LOGW(TAG, "mcp: #2 (0x20) %s", s_mcp2 ? "not answering" : "missing");
        return true;
    }
    if (strcmp(line, "power") == 0) {
        uint8_t ab[2];
        if (!s_mcp2 || charger_read(ab) != ESP_OK) {
            ESP_LOGW(TAG, "power: MCP23017 #2 %s", s_mcp2 ? "not answering" : "missing (try !i2c)");
            return true;
        }
        // A4 CHRG, A5 STDBY: open drain, low = lit (charging / charged).
        const bool chrg = !(ab[0] & 0x10), stdby = !(ab[0] & 0x20);
        ESP_LOGI(TAG, "power: GPIOA 0x%02X GPIOB 0x%02X; CHRG %s, STDBY %s: %s", ab[0], ab[1], chrg ? "low" : "high",
                 stdby ? "low" : "high",
                 chrg && stdby ? "both low (check the wiring)" : chrg ? "charging" : stdby ? "charged" : "not charging (no USB)");
        battery_poll();
        if (s_bat_pct >= 0) ESP_LOGI(TAG, "battery: %d mV, %d %%", s_bat_mv, s_bat_pct);
        else ESP_LOGI(TAG, "battery: no reading on GPIO4 (%s)", s_bat_adc ? "the line not wired?" : "ADC set-up failed");
        if (s_bat_adc) ESP_LOGI(TAG, "battery: last read B+ %d mV (GPIO4 x2), samples %d to %d mV", s_bat_raw, s_bat_lo, s_bat_hi);
        return true;
    }
    return false;
}

// ── Buttons (input.buttons), stick (input.stick) and the button lights (light.buttons) ──
// Polled every 10 ms: the face buttons and Menu on MCP #1 (low = pressed; GPIO0, the S3 mini's BOOT, also Menu), the stick's two axes on
// the ADC as the D-pad. A button's light is on while it is held.

static adc_oneshot_unit_handle_t s_adc;
static adc_channel_t s_ch_x, s_ch_y;
static bool s_stick, s_lights_ready;
static volatile bool s_imu_on;

// The FH1's own controls as a gamepad, "FH1" (manual: a player takes it by name; player 1 has the keys anyway):
// its full state for apps and the input test, the motion sensor's included. Its keys are not posted again.
#define PAD_ID "FH1-built-in"
static int s_pad_h = -1;
static volatile bool s_pad_motion;      // someone wants motion: read every 20 ms, else every 250 ms
static void pad_motion(void *ctx, bool on) { s_pad_motion = on; }
static const fh1_gamepad_ops_t s_pad_ops = { .motion = pad_motion };
static void pad_register(void)
{
    fh1_gamepad_info_t g = { .id = PAD_ID, .name = "FH1", .via = "built in", .kind = FH1_PAD_KEYS, .rgb = 0xd8d8d0,
                             .caps = s_imu_on ? FH1_PAD_CAP_MOTION : 0, .manual = true, .local = true };
    s_pad_h = fh1_gamepad_add(&g);
    if (s_pad_h >= 0) fh1_gamepad_set_ops(s_pad_h, &s_pad_ops, NULL);
}

// The motion sensor's axes in the gamepad frame (as Bluepad32 gives them, apps_io.c: X right, Y up, 9.81 lying
// face up, Z back; the gyro about the same axes): for each, the sensor axis it comes from and its sign. As mounted
// (standing on the second board): its +X out of the screen, +Y to the bottom edge, so +Z to the right.
static const struct { uint8_t from; int8_t sign; } s_imu_axes[3] = { { 2, 1 }, { 0, 1 }, { 1, 1 } };
static esp_err_t imu_raw(int16_t a[3], int16_t g[3]);

static void keys_task(void *arg)
{
    // MCP #1's switches (low = pressed), port 0 = GPA, 1 = GPB; light: its LED (s_face_led), 0 for none.
    static const struct { uint8_t port, bit; fh1_key_t key; uint8_t light; } face[] = {
        { 0, 6, FH1_KEY_RED, FH1_LIGHT_RED }, { 0, 5, FH1_KEY_YELLOW, FH1_LIGHT_YELLOW }, { 1, 6, FH1_KEY_BLUE, FH1_LIGHT_BLUE },
        { 1, 3, FH1_KEY_GREEN, FH1_LIGHT_GREEN }, { 0, 2, FH1_KEY_START, 0 }, { 1, 2, FH1_KEY_SELECT, 0 }, { 0, 3, FH1_KEY_MENU, 0 },
    };
    const int n_face = sizeof(face) / sizeof(face[0]);
    uint32_t held = 0;
    uint8_t leds[2];
    mcp1_levels(0, leds);
    fh1_pad_state_t pad = { 0 };
    fh1_stick_t stick;                            // the stick made steady (fh1_stick.h), from its first reading
    bool stick_on = false;
    pad_register();
    for (unsigned tick = 0;; tick++) {
        if (s_rest) {                             // resting: the expanders are the sleep's (their interrupt wakes it)
            s_keys_still = true;
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        s_keys_still = false;
        if (s_resync) {                           // after a rest: the lights and the stick's power written again
            s_resync = false;
            leds[0] = leds[1] = 0xFF;
        }
        if (tick % 200 == 0) battery_poll();      // every 2 s
        uint32_t now = 0;
        uint8_t ab[2];
        if (s_mcp1 && mcp_read2(s_mcp1, MCP_GPIOA, ab) == ESP_OK)
            for (int i = 0; i < n_face; i++)
                if (!(ab[face[i].port] & (1u << face[i].bit))) now |= 1u << face[i].key;
        if (!gpio_get_level(PIN_MENU)) now |= 1u << FH1_KEY_MENU;     // the S3 mini's own BOOT button
        // L1 and R1, on MCP #2 A2 and A0 (low = pressed).
        if (s_mcp2 && mcp_read2(s_mcp2, MCP_GPIOA, ab) == ESP_OK)
            now |= (!(ab[0] & MCP2_BTN_L1) << FH1_KEY_L1) | (!(ab[0] & MCP2_BTN_R1) << FH1_KEY_R1);
        int x = 2048, y = 2048;
        if (s_stick) {
            // As mounted, the module is turned: its X pin (GPIO2) reads the device's up/down and its Y pin (GPIO5)
            // left/right, both high towards up and left.
            adc_oneshot_read(s_adc, s_ch_x, &y);
            adc_oneshot_read(s_adc, s_ch_y, &x);
            x = 4095 - x, y = 4095 - y;
            s_stick_xy[0] = x, s_stick_xy[1] = y;
            // Its centre found and followed, small moves smoothed, the keys by angle (diagonals give two).
            if (!stick_on) fh1_stick_init(&stick, &fh1_stick_adc, true);
            stick_on = true;
            s_stick_info = *fh1_stick_update(&stick, (x - 2048) / 4, (y - 2048) / 4, (uint32_t)(esp_timer_get_time() / 1000));
            const uint8_t k = s_stick_info.keys;
            now |= (!!(k & FH1_STICK_LEFT) << FH1_KEY_LEFT) | (!!(k & FH1_STICK_RIGHT) << FH1_KEY_RIGHT) |
                   (!!(k & FH1_STICK_UP) << FH1_KEY_UP) | (!!(k & FH1_STICK_DOWN) << FH1_KEY_DOWN);
        } else {
            stick_on = false;                     // switched off: found afresh when back
        }
        const uint32_t changed = now ^ held;
        for (int k = 0; k < FH1_KEY_COUNT; k++)
            if (changed & (1u << k)) fh1_input_post((fh1_key_t)k, (now >> k) & 1);
        held = now;
        const bool l1 = now & (1u << FH1_KEY_L1), r1 = now & (1u << FH1_KEY_R1);
        // The gamepad's state: buttons by position (yellow the bottom face button, red the right, green the left,
        // blue the top), the stick as the left one, the motion sensor.
        if (tick % 2 == 0 && s_pad_h >= 0) {
            static const struct { uint8_t key; uint32_t btn; } bm[] = {
                { FH1_KEY_YELLOW, FH1_PAD_BTN_A }, { FH1_KEY_RED, FH1_PAD_BTN_B }, { FH1_KEY_GREEN, FH1_PAD_BTN_X },
                { FH1_KEY_BLUE, FH1_PAD_BTN_Y }, { FH1_KEY_START, FH1_PAD_BTN_START }, { FH1_KEY_SELECT, FH1_PAD_BTN_SELECT },
                { FH1_KEY_MENU, FH1_PAD_BTN_SYSTEM }, { FH1_KEY_UP, FH1_PAD_BTN_UP }, { FH1_KEY_DOWN, FH1_PAD_BTN_DOWN },
                { FH1_KEY_LEFT, FH1_PAD_BTN_LEFT }, { FH1_KEY_RIGHT, FH1_PAD_BTN_RIGHT } };
            pad.keys = now;
            pad.buttons = (l1 ? FH1_PAD_BTN_L1 : 0) | (r1 ? FH1_PAD_BTN_R1 : 0);
            for (int i = 0; i < (int)(sizeof(bm) / sizeof(bm[0])); i++)
                if (now & (1u << bm[i].key)) pad.buttons |= bm[i].btn;
            pad.lx = s_stick ? s_stick_info.x : 0, pad.ly = s_stick ? s_stick_info.y : 0;
            int16_t a[3], g[3];
            if (s_imu_on && (s_pad_motion || tick % 25 == 0) && imu_raw(a, g) == ESP_OK) {
                // The gyro's offset (a few °/s at rest), followed while the device lies still: each axis within
                // 8 °/s of it and the acceleration steady; taken off every reading.
                static int32_t bias[3];            // raw x 16
                static int16_t last_a[3];
                bool still = true;
                for (int i = 0; i < 3; i++)
                    still = still && abs(g[i] * 16 - bias[i]) < 512 * 16 && abs(a[i] - last_a[i]) < 250;   // 8 °/s, ~30 mg
                for (int i = 0; i < 3; i++) {
                    if (still) bias[i] += (g[i] * 16 - bias[i]) / 32;
                    last_a[i] = a[i];
                    g[i] -= bias[i] / 16;
                }
                for (int i = 0; i < 3; i++) {
                    const int f = s_imu_axes[i].from, sg = s_imu_axes[i].sign;
                    pad.accel[i] = sg * a[f] * 981 / 8192;                 // ±4 g: 8192 per g, to m/s^2 x 100
                    pad.gyro[i] = sg * g[f] * 1745 / 6400;                 // ±512 °/s: 64 per °/s, to rad/s x 1000
                }
            }
            pad.time_ms = esp_timer_get_time() / 1000;
            fh1_gamepad_set_state(s_pad_h, &pad);
            if (s_stick) fh1_gamepad_set_stick(s_pad_h, &s_stick_info);
        }
        // Lights (FH1_LIGHT_*): set (fh1_board_lights), or each on while its button is held.
        const int32_t set = s_lights_on;
        uint32_t lit = 0;
        if (set >= 0) lit = set;
        else {
            for (int i = 0; i < n_face; i++)
                if (now & (1u << face[i].key)) lit |= face[i].light;
            lit |= (l1 ? FH1_LIGHT_L1 : 0) | (r1 ? FH1_LIGHT_R1 : 0);
        }
        // At start, once the lights are up: blue, red, yellow, green one at a time, four rounds, L1 and R1 taking
        // turns with them (L1 first), 200 ms a step; then all of them blink three times (300 ms on, 300 ms off).
        static int intro = -1;                     // ticks since it began; -1 not yet, INTRO_END done
        enum { INTRO_STEP = 20, INTRO_STEPS = 4 * 4, INTRO_BLINK = 30, INTRO_END = INTRO_STEPS * INTRO_STEP + 6 * INTRO_BLINK };
        if (s_lights_ready && intro < INTRO_END) {
            static const uint8_t order[4] = { FH1_LIGHT_BLUE, FH1_LIGHT_RED, FH1_LIGHT_YELLOW, FH1_LIGHT_GREEN };
            const int t = ++intro;
            if (t < INTRO_STEPS * INTRO_STEP) lit = order[t / INTRO_STEP % 4] | (t / INTRO_STEP % 2 ? FH1_LIGHT_R1 : FH1_LIGHT_L1);
            else if (t < INTRO_END) lit = (t - INTRO_STEPS * INTRO_STEP) / INTRO_BLINK % 2 ? 0 : 0x3f;
        }
        if (!s_lights_ready) lit = 0;
        // MCP #1: the face lights, each by its own polarity (s_led_hi); the stick stays powered.
        uint8_t want[2];
        mcp1_levels(lit, want);
        for (int p = 0; p < 2; p++)
            if (s_mcp1 && want[p] != leds[p] && mcp_write(s_mcp1, p ? MCP_OLATB : MCP_OLATA, want[p]) == ESP_OK)
                leds[p] = want[p];
        // MCP #2: L1's and R1's LEDs, A3 and A1, high = on.
        if (s_mcp2) {
            const uint8_t olat = (lit & FH1_LIGHT_L1 ? MCP2_LED_L1 : 0) | (lit & FH1_LIGHT_R1 ? MCP2_LED_R1 : 0);
            if (olat != s_mcp2_olata && mcp_write(s_mcp2, MCP_OLATA, olat) == ESP_OK) s_mcp2_olata = olat;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static esp_err_t buttons_probe(fh1_device_t *d)
{
    strlcpy(d->info, s_mcp1 ? "MCP23017 0x21, Menu on GPA3 and GPIO0" : "MCP23017 0x21 missing", sizeof(d->info));
    return s_mcp1 ? ESP_OK : ESP_ERR_NOT_FOUND;
}
static const fh1_driver_t s_buttons_drv = { .name = "mcp23017", .probe = buttons_probe };

// ADC1, shared by the stick and the battery (set up by their probes, one at a time; each read locks the unit).
static esp_err_t adc1_unit(void)
{
    const adc_oneshot_unit_init_cfg_t uc = { .unit_id = ADC_UNIT_1 };
    return s_adc ? ESP_OK : adc_oneshot_new_unit(&uc, &s_adc);
}

static const adc_oneshot_chan_cfg_t s_adc_cc = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12 };

// Whether a stick holds the pin (its pot's wiper, a few kilohms) or it floats (not wired): the reading with the
// pad's pull-up and then its pull-down (~45 kOhm) barely moves on a wiper and swings rail to rail on a loose pin.
static bool stick_wired(int pin, adc_channel_t ch, int *up, int *down)
{
    gpio_pullup_en(pin);
    vTaskDelay(pdMS_TO_TICKS(2));
    adc_oneshot_read(s_adc, ch, up);
    gpio_pullup_dis(pin);
    gpio_pulldown_en(pin);
    vTaskDelay(pdMS_TO_TICKS(2));
    adc_oneshot_read(s_adc, ch, down);
    gpio_pulldown_dis(pin);
    return *up - *down < 1500;
}

static esp_err_t stick_probe(fh1_device_t *d)
{
    static bool ready;
    if (!ready) {
        adc_unit_t unit;
        if (adc1_unit() != ESP_OK || adc_oneshot_io_to_channel(PIN_STICK_X, &unit, &s_ch_x) != ESP_OK ||
            adc_oneshot_io_to_channel(PIN_STICK_Y, &unit, &s_ch_y) != ESP_OK)
            return ESP_FAIL;
        adc_oneshot_config_channel(s_adc, s_ch_x, &s_adc_cc);
        adc_oneshot_config_channel(s_adc, s_ch_y, &s_adc_cc);
        ready = true;
    }
    // A pin left floating reads as the stick pushed (phantom Up / Left presses): no stick then.
    int xu, xd, yu, yd;
    const bool x = stick_wired(PIN_STICK_X, s_ch_x, &xu, &xd), y = stick_wired(PIN_STICK_Y, s_ch_y, &yu, &yd);
    if (!x || !y) {
        snprintf(d->info, sizeof(d->info), "not wired (X %d-%d, Y %d-%d)", xd, xu, yd, yu);
        return ESP_ERR_NOT_FOUND;
    }
    strlcpy(d->info, "ADC GPIO2 (X), GPIO5 (Y)", sizeof(d->info));
    return ESP_OK;
}
static esp_err_t stick_start(fh1_device_t *d) { s_stick = true; return ESP_OK; }
static void stick_stop(fh1_device_t *d) { s_stick = false; }
static const fh1_driver_t s_stick_drv = { .name = "adc-stick", .probe = stick_probe, .start = stick_start, .stop = stick_stop };

// ── Battery (power.battery): the cell's voltage on GPIO4 (B+ halved by the divider on the second board, through the
// header) and the charger's CHRG and STDBY on MCP #2 A4 and A5 (low = lit). Read every 2 s by the keys task. ──

// A Li-ion cell's resting voltage to its charge, read off typical discharge curves (light load). The FH1 reads
// its cell while running: the load takes BAT_LOAD_MV off (measured: 4.07 V at rest, 3.84 V read while running,
// through the cell, its holder, Q3 and the GND path), given back before the table.
#define BAT_LOAD_MV 230
static int battery_pct(int mv)
{
    mv += BAT_LOAD_MV;
    static const int16_t t[][2] = { { 3300, 0 }, { 3450, 5 }, { 3680, 10 }, { 3740, 20 }, { 3770, 30 }, { 3790, 40 },
                                    { 3820, 50 }, { 3870, 60 }, { 3920, 70 }, { 3980, 80 }, { 4060, 90 }, { 4150, 100 } };
    const int n = sizeof(t) / sizeof(t[0]);
    if (mv <= t[0][0]) return 0;
    for (int i = 1; i < n; i++)
        if (mv < t[i][0]) return t[i - 1][1] + (mv - t[i - 1][0]) * (t[i][1] - t[i - 1][1]) / (t[i][0] - t[i - 1][0]);
    return 100;
}

static void battery_poll(void)
{
    uint8_t ab[2];
    s_bat_chg = s_mcp2 && charger_read(ab) == ESP_OK ? (!(ab[0] & 0x10) ? 1 : 0) | (!(ab[0] & 0x20) ? 2 : 0) : 0;
    if (!s_bat_adc) return;
    // 32 samples, sorted: the middle half's average. The I2S clocks beside the line in the cable add spikes
    // (sound on), which the ends take.
    int v[32], n = 0;
    for (int i = 0; i < 32; i++) {
        int mv;
        if (adc_oneshot_get_calibrated_result(s_adc, s_bat_cali, s_ch_bat, &mv) != ESP_OK) continue;
        int j = n++;
        for (; j > 0 && v[j - 1] > mv; j--) v[j] = v[j - 1];
        v[j] = mv;
    }
    int sum = 0;
    for (int i = n / 4; i < n - n / 4; i++) sum += v[i];
    const int mid = n - 2 * (n / 4);
    const int mv = mid ? 2 * sum / mid : 0, spread = n ? v[n - 1 - n / 4] - v[n / 4] : 0;
    s_bat_raw = mv, s_bat_lo = n ? 2 * v[0] : 0, s_bat_hi = n ? 2 * v[n - 1] : 0;
    // Out of a cell's range, or its middle half spread wide (the 100 nF holds a wired line steady; a loose pin
    // wanders): not wired.
    if (n < 8 || mv < 2800 || mv > 4500 || spread > 75) {
        s_bat_mv = 0, s_bat_pct = -1;
        return;
    }
    s_bat_mv = s_bat_mv ? (3 * s_bat_mv + mv) / 4 : mv;
    s_bat_pct = battery_pct(s_bat_mv);
}

bool fh1_board_battery(fh1_board_battery_t *b)
{
    const uint8_t c = s_bat_chg;
    b->mv = s_bat_mv;
    b->pct = s_bat_pct;
    b->charging = c == 1;
    b->full = c == 2;
    return true;
}

static esp_err_t battery_probe(fh1_device_t *d)
{
    if (!s_bat_adc) {
        adc_unit_t unit;
        if (adc1_unit() == ESP_OK && adc_oneshot_io_to_channel(PIN_BATTERY, &unit, &s_ch_bat) == ESP_OK &&
            adc_oneshot_config_channel(s_adc, s_ch_bat, &s_adc_cc) == ESP_OK) {
            const adc_cali_curve_fitting_config_t cf = { .unit_id = ADC_UNIT_1, .chan = s_ch_bat, .atten = ADC_ATTEN_DB_12,
                                                         .bitwidth = ADC_BITWIDTH_12 };
            s_bat_adc = adc_cali_create_scheme_curve_fitting(&cf, &s_bat_cali) == ESP_OK;
        }
    }
    snprintf(d->info, sizeof(d->info), "ADC GPIO4%s, charger on MCP23017 0x20", s_bat_adc ? "" : " failed");
    return ESP_OK;
}
static const fh1_driver_t s_battery_drv = { .name = "adc-battery", .probe = battery_probe };

uint32_t fh1_board_lights_available(void)
{
    return s_lights_ready ? FH1_LIGHT_RED | FH1_LIGHT_YELLOW | FH1_LIGHT_BLUE | FH1_LIGHT_GREEN | (s_mcp2 ? FH1_LIGHT_L1 | FH1_LIGHT_R1 : 0) : 0;
}
void fh1_board_lights(int32_t on) { s_lights_on = on < 0 ? -1 : on & 0x3F; }

static esp_err_t lights_probe(fh1_device_t *d)
{
    if (!s_mcp1) return ESP_ERR_NOT_FOUND;
    strlcpy(d->info, "MCP23017 #1 GPA7, GPA4, GPB4, GPB7; #2 GPA3 (L1), GPA1 (R1)", sizeof(d->info));
    return ESP_OK;
}
static esp_err_t lights_start(fh1_device_t *d)
{
    s_lights_ready = true;
    return ESP_OK;
}
static void lights_stop(fh1_device_t *d) { s_lights_ready = false; }
static const fh1_driver_t s_lights_drv = { .name = "mcp23017", .probe = lights_probe, .start = lights_start, .stop = lights_stop };

// ── Real-time clock (rtc): PCF8563 at 0x51, on the second board ──

static int bcd(uint8_t v) { return (v >> 4) * 10 + (v & 0x0f); }

static esp_err_t rtc_probe(fh1_device_t *d)
{
    if (!s_i2c) return ESP_ERR_INVALID_STATE;
    if (!s_rtc) s_rtc = i2c_dev(0x51);
    if (!s_rtc) return ESP_ERR_NOT_FOUND;
    strlcpy(d->info, "PCF8563 at I2C 0x51", sizeof(d->info));
    return ESP_OK;
}

// The clock keeps UTC (no backup cell yet: it loses the time with the power, and says so in its VL bit).
static uint8_t tobcd(int v) { return (uint8_t)(v / 10 << 4 | v % 10); }
static time_t utc_seconds(int y, int mon, int d, int h, int mi, int sec)   // days from 1970 (civil calendar)
{
    y -= mon <= 2;
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (mon + (mon > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return ((time_t)(era * 146097 + doe - 719468) * 24 + h) * 3600 + mi * 60 + sec;
}

// The clock's time (UTC), or -1: not answering, or the time lost (VL set).
static time_t rtc_read(bool *lost)
{
    uint8_t reg = 0x02, v[7];
    if (!s_rtc || i2c_master_transmit_receive(s_rtc, &reg, 1, v, 7, 100) != ESP_OK) return -1;
    if (lost) *lost = v[0] & 0x80;
    return utc_seconds(2000 + bcd(v[6]), bcd(v[5] & 0x1f), bcd(v[3] & 0x3f), bcd(v[2] & 0x3f), bcd(v[1] & 0x7f),
                       bcd(v[0] & 0x7f));
}

static esp_err_t rtc_write(time_t t)
{
    struct tm tm;
    gmtime_r(&t, &tm);
    if (!s_rtc || tm.tm_year < 100 || tm.tm_year > 199) return ESP_ERR_INVALID_STATE;
    const uint8_t b[8] = { 0x02, tobcd(tm.tm_sec), tobcd(tm.tm_min), tobcd(tm.tm_hour), tobcd(tm.tm_mday),
                           (uint8_t)tm.tm_wday, tobcd(tm.tm_mon + 1), tobcd(tm.tm_year - 100) };   // VL cleared
    return i2c_master_transmit(s_rtc, b, sizeof(b), 100);
}

void fh1_board_time_synced(void)
{
    const esp_err_t e = rtc_write(time(NULL));
    if (s_rtc) ESP_LOGI(TAG, "clock set from the network time: %s", esp_err_to_name(e));
}

static esp_err_t rtc_start(fh1_device_t *d)
{
    bool lost = false;
    const time_t t = rtc_read(&lost);
    ESP_RETURN_ON_FALSE(t >= 0, ESP_FAIL, TAG, "rtc read");
    if (lost) {
        strlcat(d->info, ", time not set", sizeof(d->info));
        return ESP_OK;
    }
    if (time(NULL) < 1700000000) {
        struct timeval tv = { .tv_sec = t };
        settimeofday(&tv, NULL);
    }
    return ESP_OK;
}
static const fh1_driver_t s_rtc_drv = { .name = "pcf8563", .probe = rtc_probe, .start = rtc_start };

// ── Motion sensor (imu): QMI8658A on the second board, at 0x6A (AD0 to GND) or 0x6B (AD0 high) ──

enum { QMI_WHO_AM_I = 0x00, QMI_CTRL1 = 0x02, QMI_CTRL2 = 0x03, QMI_CTRL3 = 0x04, QMI_CTRL7 = 0x08, QMI_TEMP_L = 0x33,
       QMI_RESET = 0x60 };

static esp_err_t imu_probe(fh1_device_t *d)
{
    if (!s_i2c) return ESP_ERR_INVALID_STATE;
    for (uint8_t a = 0x6A; !s_imu && a <= 0x6B; a++) {
        i2c_master_dev_handle_t h = i2c_dev(a);
        uint8_t reg = QMI_WHO_AM_I, id = 0;
        if (h && i2c_master_transmit_receive(h, &reg, 1, &id, 1, 50) == ESP_OK && id == 0x05) {
            s_imu = h;
            snprintf(d->info, sizeof(d->info), "QMI8658 at I2C 0x%02X", a);
        } else if (h) {
            i2c_master_bus_rm_device(h);
        }
    }
    return s_imu ? ESP_OK : ESP_ERR_NOT_FOUND;
}

static esp_err_t imu_start(fh1_device_t *d)
{
    ESP_RETURN_ON_ERROR(mcp_write(s_imu, QMI_RESET, 0xB0), TAG, "imu reset");
    vTaskDelay(pdMS_TO_TICKS(20));
    // Register auto-increment, little endian; accelerometer ±4 g and gyro ±512 °/s, both at ~112 Hz; both on.
    static const uint8_t init[][2] = { { QMI_CTRL1, 0x40 }, { QMI_CTRL2, 0x16 }, { QMI_CTRL3, 0x56 }, { QMI_CTRL7, 0x03 } };
    for (int i = 0; i < 4; i++) ESP_RETURN_ON_ERROR(mcp_write(s_imu, init[i][0], init[i][1]), TAG, "imu set-up");
    s_imu_on = true;
    if (s_pad_h >= 0) pad_register();          // the gamepad now has motion
    return ESP_OK;
}
static void imu_stop(fh1_device_t *d)
{
    s_imu_on = false;
    if (s_pad_h >= 0) pad_register();
    mcp_write(s_imu, QMI_CTRL7, 0x00);
}
static const fh1_driver_t s_imu_drv = { .name = "qmi8658", .probe = imu_probe, .start = imu_start, .stop = imu_stop };

// The sensor's raw words (its own axes), and its temperature in 1/256 °C.
static esp_err_t imu_words(int16_t a[3], int16_t g[3], int16_t *temp)
{
    uint8_t reg = QMI_TEMP_L, v[14];
    if (!s_imu) return ESP_ERR_INVALID_STATE;
    const esp_err_t e = i2c_master_transmit_receive(s_imu, &reg, 1, v, sizeof(v), 50);
    if (e != ESP_OK) return e;
    for (int i = 0; i < 3; i++) a[i] = (int16_t)(v[2 + 2 * i] | v[3 + 2 * i] << 8), g[i] = (int16_t)(v[8 + 2 * i] | v[9 + 2 * i] << 8);
    *temp = (int16_t)(v[0] | v[1] << 8);
    return ESP_OK;
}
static esp_err_t imu_raw(int16_t a[3], int16_t g[3])
{
    int16_t t;
    return imu_words(a, g, &t);
}

// Acceleration in mg, rotation in 0.1 °/s, temperature in 0.1 °C (the sensor's own axes).
static esp_err_t imu_read(int a[3], int g[3], int *temp)
{
    int16_t ra[3], rg[3], t;
    const esp_err_t e = imu_words(ra, rg, &t);
    if (e != ESP_OK) return e;
    for (int i = 0; i < 3; i++) a[i] = ra[i] * 1000 / 8192, g[i] = rg[i] * 10 / 64;
    *temp = t * 10 / 256;
    return ESP_OK;
}

// ── Devices ──

static fh1_device_t s_display = { .id = "display0", .cls = "display", .caps = FH1_CAP_DISPLAY,
                                  .drv = &s_disp_drv, .default_on = true, .essential = true, .ma = 20 };
static fh1_device_t s_backlight = { .id = "backlight0", .cls = "display.backlight", .caps = FH1_CAP_BACKLIGHT,
                                    .drv = &s_bl_drv, .default_on = true, .ma = 40 };
static fh1_device_t s_buttons = { .id = "buttons0", .cls = "input.buttons", .caps = FH1_CAP_BUTTONS,
                                  .drv = &s_buttons_drv, .default_on = true, .essential = true, .ma = 1 };
static fh1_device_t s_stick_dev = { .id = "stick0", .cls = "input.stick", .caps = FH1_CAP_STICK_ANALOG,
                                    .drv = &s_stick_drv, .default_on = true, .ma = 1 };
static fh1_device_t s_lights = { .id = "lights0", .cls = "light.buttons", .caps = FH1_CAP_BUTTON_LIGHTS,
                                 .drv = &s_lights_drv, .default_on = true, .ma = 8 };
static fh1_device_t s_rtc_dev = { .id = "rtc0", .cls = "rtc", .caps = FH1_CAP_RTC, .drv = &s_rtc_drv,
                                  .default_on = true, .ma = 1 };
static fh1_device_t s_imu_dev = { .id = "imu0", .cls = "imu", .caps = FH1_CAP_IMU, .drv = &s_imu_drv,
                                  .default_on = true, .ma = 1 };
// Weak drive (GPIO_DRIVE_CAP_1) on the hand-wired lanes: at the default (2), and more so at 3, 4-bit writes lost a
// block every 100-250 KB (the card left waiting for data); at 0 or 1, 8 MB written and read back clean at 40 MHz.
static const fh1_sd_mmc_cfg_t s_sd_cfg = { .width = 4, .clk = PIN_SD_CLK, .cmd = PIN_SD_CMD, .d0 = PIN_SD_D0,
                                           .d1 = PIN_SD_D1, .d2 = PIN_SD_D2, .d3 = PIN_SD_D3, .drive = GPIO_DRIVE_CAP_1 + 1 };
static fh1_device_t s_sd = { .id = "sd0", .cls = "storage.sd", .caps = FH1_CAP_SD, .drv = &fh1_sd_mmc_driver,
                             .cfg = &s_sd_cfg, .default_on = true, .ma = 30 };
static fh1_device_t s_battery = { .id = "battery0", .cls = "power.battery", .caps = FH1_CAP_BATTERY,
                                  .drv = &s_battery_drv, .default_on = true, .essential = true };
// The ES8311's DAC through I2S (set up over I2C in es8311_setup), the amplifier on through MCP #2.
static fh1_pcm5102a_cfg_t s_audio_cfg = { .bck = PIN_I2S_BCK, .ws = PIN_I2S_WS, .dout = PIN_I2S_DOUT, .din = PIN_I2S_DIN,
                                          .mono = true, .hw_volume = es8311_volume, .clock_change = es8311_clock_change,
                                                .mck = PIN_I2S_MCK };
// The I2S output's driver under the codec's own name, its probe the ES8311 answering on I2C (fh1_board_init).
static fh1_driver_t s_codec_drv;

static esp_err_t codec_probe(fh1_device_t *d)
{
    if (!s_codec) {
        strlcpy(d->info, "ES8311 (0x18) not answering", sizeof(d->info));
        return ESP_ERR_NOT_FOUND;
    }
    snprintf(d->info, sizeof(d->info), "ES8311 mono, I2S %d/%d/%d/%d, clk %s", PIN_I2S_BCK, PIN_I2S_WS, PIN_I2S_DOUT,
             PIN_I2S_DIN, s_clk_bck ? "BCK" : "MCK");
    return ESP_OK;
}

static fh1_device_t s_audio = { .id = "audio0", .cls = "audio.out", .caps = FH1_CAP_AUDIO_OUT | FH1_CAP_AUDIO_IN,
                                .drv = &s_codec_drv, .cfg = &s_audio_cfg, .default_on = true, .ma = 30 };

esp_err_t fh1_board_init(void)
{
    gpio_config_t menu = { .pin_bit_mask = 1ULL << PIN_MENU, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&menu);
    s_clk_bck = fh1_settings_get_u8("audio", "clk_bck", 1) != 0;
    s_codec_drv = fh1_pcm5102a_driver;
    s_codec_drv.name = "es8311";
    s_codec_drv.probe = codec_probe;
    s_audio_cfg.drive = fh1_settings_get_u8("audio", "drive", 1);     // the weakest: the I2S lines go over a cable
    if (s_clk_bck) {
        // MCK's wire, unused, lies between BCK and SCL in the cable: held low, it shields SCL from BCK.
        s_audio_cfg.mck = -1;
        gpio_config_t g = { .pin_bit_mask = 1ULL << PIN_I2S_MCK, .mode = GPIO_MODE_OUTPUT };
        gpio_config(&g);
        gpio_set_level(PIN_I2S_MCK, 0);
    }
    i2c_init();
    const esp_err_t err = lcd_init();
    if (err != ESP_OK) ESP_LOGE(TAG, "display: %s", esp_err_to_name(err));
    xTaskCreatePinnedToCore(keys_task, "fh1_keys", 3072, NULL, 5, NULL, 0);
    fh1_dev_register(&s_display);
    fh1_dev_register(&s_backlight);
    fh1_dev_register(&s_buttons);
    fh1_dev_register(&s_stick_dev);
    fh1_dev_register(&s_lights);
    fh1_dev_register(&s_rtc_dev);
    fh1_dev_register(&s_imu_dev);
    fh1_dev_register(&s_audio);
    fh1_dev_register(&s_battery);
    fh1_dev_register(&s_sd);
    return err;
}

// ── Resting (light sleep) and off (deep sleep) ──
// What draws power goes quiet (the backlight, the panel asleep, the amp, the stick's power, the button lights); the
// expanders pull GPIO6 low when a button changes (interrupt on change, cleared before), and that, the BOOT button
// (GPIO0) or a timeout wakes the CPU. Wi-Fi is the caller's to stop and start.

static void wait_released(void);

static void rest_hold(bool on)
{
    s_rest = on;
    if (!on) return;
    for (int i = 0; i < 60 && !(s_keys_still && s_push_still); i++) vTaskDelay(pdMS_TO_TICKS(5));
    vTaskDelay(pdMS_TO_TICKS(30));                      // the last bands on their way to the panel
}

static void wake_on_buttons(bool on)
{
    uint8_t ab[2];
    if (s_mcp1) {                                       // red, yellow, Start, Menu (A); blue, green, Select (B)
        mcp_write(s_mcp1, MCP_GPINTENA, on ? 0x6C : 0);
        mcp_write(s_mcp1, MCP_GPINTENB, on ? 0x4C : 0);
        mcp_read2(s_mcp1, MCP_GPIOA, ab);               // (a read clears the interrupt)
    }
    if (s_mcp2) {                                       // L1 (A2), R1 (A0)
        mcp_write(s_mcp2, MCP_GPINTENA, on ? 0x05 : 0);
        mcp_read2(s_mcp2, MCP_GPIOA, ab);
    }
}

static void quiet(bool on)
{
    if (on) {
        bl_apply(0);
        if (s_panel) esp_lcd_panel_disp_sleep(s_panel, true);
        uint8_t lv[2];
        mcp1_levels(0, lv);
        lv[1] &= ~MCP1_GPB_FIXED;                       // the lights off, the stick unpowered
        if (s_mcp1) mcp_write(s_mcp1, MCP_OLATA, lv[0]), mcp_write(s_mcp1, MCP_OLATB, lv[1]);
        if (s_mcp2) mcp_write(s_mcp2, MCP_OLATA, 0), mcp_write(s_mcp2, MCP_OLATB, 0);   // L1, R1 off; the amp off
    } else {
        // The stick powered again before the keys task reads it (unpowered it reads as pushed: ghost keys), and a
        // moment for its pots to settle; the lights follow from the keys task.
        uint8_t lv[2];
        mcp1_levels(0, lv);
        if (s_mcp1) mcp_write(s_mcp1, MCP_OLATA, lv[0]), mcp_write(s_mcp1, MCP_OLATB, lv[1]);
        if (s_mcp2) mcp_write(s_mcp2, MCP_OLATB, MCP2_GPB_IDLE);
        s_mcp2_olata = 0xFF;                            // L1's and R1's written again
        s_resync = true;
        if (s_panel) esp_lcd_panel_disp_sleep(s_panel, false);
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

bool fh1_board_can_rest(void) { return s_mcp1 != NULL; }

bool fh1_board_rest(uint32_t timeout_ms)
{
    if (!fh1_board_can_rest()) return false;
    rest_hold(true);
    quiet(true);
    wait_released();
    wake_on_buttons(true);
    gpio_set_direction(PIN_INT, GPIO_MODE_INPUT);
    gpio_pullup_en(PIN_INT);
    gpio_wakeup_enable(PIN_INT, GPIO_INTR_LOW_LEVEL);
    gpio_wakeup_enable(PIN_MENU, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    if (timeout_ms) esp_sleep_enable_timer_wakeup((uint64_t)timeout_ms * 1000);
    bool by_button = true;
    if (gpio_get_level(PIN_INT) && gpio_get_level(PIN_MENU)) {     // nothing pressed this moment
        ESP_LOGI(TAG, "resting");
        esp_light_sleep_start();
        by_button = esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_TIMER;
    }
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    gpio_wakeup_disable(PIN_INT);
    gpio_wakeup_disable(PIN_MENU);
    wake_on_buttons(false);
    quiet(false);
    rest_hold(false);
    ESP_LOGI(TAG, "rest over (%s)", by_button ? "a button" : "the time");
    return by_button;
}

// Every button let go (the one that asked to switch off too), and kept so for a moment: a release after the wake is
// armed would wake it at once (the interrupt is on change). Up to 3 s.
static void wait_released(void)
{
    int calm = 0;
    for (int i = 0; i < 300 && calm < 15; i++) {
        uint8_t a[2] = { 0xFF, 0xFF }, b[2] = { 0xFF, 0xFF };
        if (s_mcp1) mcp_read2(s_mcp1, MCP_GPIOA, a);
        if (s_mcp2) mcp_read2(s_mcp2, MCP_GPIOA, b);
        const bool up = (a[0] & 0x6C) == 0x6C && (a[1] & 0x4C) == 0x4C && (b[0] & 0x05) == 0x05 && gpio_get_level(PIN_MENU);
        calm = up ? calm + 1 : 0;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

bool fh1_board_power_off(void)
{
    if (!fh1_board_can_rest()) return false;
    rest_hold(true);
    quiet(true);
    wait_released();
    wake_on_buttons(true);
    for (int i = 0; i < 20 && !gpio_get_level(PIN_INT); i++) {        // the line high (nothing pending) before sleeping
        wake_on_buttons(true);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);  // the backlight held low while off
    gpio_hold_en(PIN_LCD_BL);
    gpio_deep_sleep_hold_en();
    rtc_gpio_pullup_en(PIN_INT);                        // both wake pins held high while off (no floating low)
    rtc_gpio_pulldown_dis(PIN_INT);
    rtc_gpio_pullup_en(PIN_MENU);
    rtc_gpio_pulldown_dis(PIN_MENU);
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    esp_sleep_enable_ext1_wakeup_io(BIT64(PIN_INT) | BIT64(PIN_MENU), ESP_EXT1_WAKEUP_ANY_LOW);
    ESP_LOGI(TAG, "off: a button starts it again");
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_deep_sleep_start();
    return true;
}

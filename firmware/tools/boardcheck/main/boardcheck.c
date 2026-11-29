// Board check: a new board's chip, clocks and memories, run at the FH1 firmware's settings (sdkconfig.defaults).
// Everything it finds goes to the USB console, one "check:" line each, and a last line "BOARDCHECK PASS" or
// "BOARDCHECK FAIL (n)". It writes only its own 1 MB "test" partition.
#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_partition.h"
#include "esp_psram.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_efuse.h"
#include "esp_efuse_table.h"
#include "esp_mac.h"
#include "esp_private/esp_clk.h"
#include "esp_cpu.h"
#include "driver/temperature_sensor.h"
#include "sdkconfig.h"

#if CONFIG_ESPTOOLPY_FLASHFREQ_120M
#define FLASH_MHZ "120 MHz"                    // (the image header says 80: the bootloader starts there, the app runs 120)
#elif CONFIG_ESPTOOLPY_FLASHFREQ_80M
#define FLASH_MHZ "80 MHz"
#else
#define FLASH_MHZ CONFIG_ESPTOOLPY_FLASHFREQ
#endif

#if CONFIG_ESPTOOLPY_FLASHMODE_QIO
#define FLASH_MODE "QIO"                       // (the image header says DIO: the bootloader switches to QIO)
#elif CONFIG_ESPTOOLPY_FLASHMODE_QOUT
#define FLASH_MODE "QOUT"
#else
#define FLASH_MODE CONFIG_ESPTOOLPY_FLASHMODE
#endif

#define TEST_BYTES (1024 * 1024)
#define CHUNK (64 * 1024)

static int s_fail;

#define CHECK(ok, ...) do { printf("check: %s ", (ok) ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!(ok)) s_fail++; } while (0)

// The same pattern from a seed, for any offset (a 32-bit xorshift per word, keyed by its address)
static inline uint32_t pattern(uint32_t seed, uint32_t word)
{
    uint32_t x = seed ^ (word * 2654435761u);
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return x;
}

static void fill(uint32_t *p, size_t words, uint32_t seed, uint32_t base)
{
    for (size_t i = 0; i < words; i++) p[i] = pattern(seed, base + i);
}

static size_t mismatches(const uint32_t *p, size_t words, uint32_t seed, uint32_t base)
{
    size_t bad = 0;
    for (size_t i = 0; i < words; i++)
        if (p[i] != pattern(seed, base + i)) bad++;
    return bad;
}

static uint32_t efuse(const esp_efuse_desc_t *field[])
{
    uint32_t v = 0;
    esp_efuse_read_field_blob(field, &v, esp_efuse_get_field_size(field));
    return v;
}

static void chip(void)
{
    esp_chip_info_t ci;
    esp_chip_info(&ci);
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    printf("chip: ESP32-S3 revision v%d.%d, %d cores, package %" PRIu32 ", MAC %02x:%02x:%02x:%02x:%02x:%02x\n",
           ci.revision / 100, ci.revision % 100, ci.cores, efuse(ESP_EFUSE_PKG_VERSION), mac[0], mac[1], mac[2], mac[3],
           mac[4], mac[5]);
    printf("efuse: flash cap %" PRIu32 " temp %" PRIu32 " vendor %" PRIu32 "; psram cap %" PRIu32 " temp %" PRIu32
           " vendor %" PRIu32 "\n", efuse(ESP_EFUSE_FLASH_CAP), efuse(ESP_EFUSE_FLASH_TEMP), efuse(ESP_EFUSE_FLASH_VENDOR),
           efuse(ESP_EFUSE_PSRAM_CAP), efuse(ESP_EFUSE_PSRAM_TEMP), efuse(ESP_EFUSE_PSRAM_VENDOR));
    uint32_t id = 0, size = 0;
    esp_flash_read_id(NULL, &id);
    esp_flash_get_physical_size(NULL, &size);
    printf("flash: JEDEC id %06" PRIx32 ", %" PRIu32 " MB, configured %s at %s\n", id, size >> 20,
           FLASH_MODE, FLASH_MHZ);
    CHECK(size == 16 * 1024 * 1024, "flash is 16 MB (%" PRIu32 " MB)", size >> 20);
    printf("psram: %s, %u KB, configured %s at %d MHz\n", esp_psram_is_initialized() ? "on" : "off",
           (unsigned)(esp_psram_get_size() / 1024), "octal", CONFIG_SPIRAM_SPEED);
    CHECK(esp_psram_get_size() == 8 * 1024 * 1024, "PSRAM is 8 MB (%u KB)", (unsigned)(esp_psram_get_size() / 1024));
}

// The CPU's real clock: its cycle counter against the 1 MHz system timer over 200 ms
static void cpu(void)
{
    const int64_t t0 = esp_timer_get_time();
    const uint32_t c0 = esp_cpu_get_cycle_count();
    while (esp_timer_get_time() - t0 < 200000) {}
    const uint32_t c1 = esp_cpu_get_cycle_count();
    const int64_t t1 = esp_timer_get_time();
    const double mhz = (double)(c1 - c0) / (double)(t1 - t0);
    CHECK(mhz > 238 && mhz < 242, "CPU at %.1f MHz (configured %d)", mhz, esp_clk_cpu_freq() / 1000000);
}

static float temperature(void)
{
    temperature_sensor_handle_t t = NULL;
    temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    float c = -99;
    if (temperature_sensor_install(&cfg, &t) == ESP_OK) {
        temperature_sensor_enable(t);
        temperature_sensor_get_celsius(t, &c);
        temperature_sensor_disable(t);
        temperature_sensor_uninstall(t);
    }
    return c;
}

// Flash: the test partition written with a pattern once, then read back many times, directly and through the cache
static const esp_partition_t *s_part;
static const uint32_t *s_map;
static esp_partition_mmap_handle_t s_maph;

static void flash(void)
{
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "test");
    CHECK(s_part != NULL, "test partition found");
    if (!s_part) return;
    uint32_t *buf = heap_caps_malloc(CHUNK, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    esp_err_t e = esp_partition_erase_range(s_part, 0, TEST_BYTES);
    for (uint32_t off = 0; e == ESP_OK && off < TEST_BYTES; off += CHUNK) {
        fill(buf, CHUNK / 4, 0xF1A5u, off / 4);
        e = esp_partition_write(s_part, off, buf, CHUNK);
    }
    CHECK(e == ESP_OK, "flash: 1 MB written (%s)", esp_err_to_name(e));

    size_t bad = 0;
    int64_t t0 = esp_timer_get_time();
    for (int pass = 0; pass < 8; pass++)
        for (uint32_t off = 0; off < TEST_BYTES; off += CHUNK) {
            esp_partition_read(s_part, off, buf, CHUNK);
            bad += mismatches(buf, CHUNK / 4, 0xF1A5u, off / 4);
        }
    double secs = (esp_timer_get_time() - t0) / 1e6;
    CHECK(bad == 0, "flash: 8 MB read directly, %u words wrong, %.1f MB/s (with the checking)", (unsigned)bad, 8 / secs);

    e = esp_partition_mmap(s_part, 0, TEST_BYTES, ESP_PARTITION_MMAP_DATA, (const void **)&s_map, &s_maph);
    CHECK(e == ESP_OK, "flash: mapped through the cache (%s)", esp_err_to_name(e));
    if (e != ESP_OK) return;
    bad = 0;
    t0 = esp_timer_get_time();
    for (int pass = 0; pass < 16; pass++) bad += mismatches(s_map, TEST_BYTES / 4, 0xF1A5u, 0);
    secs = (esp_timer_get_time() - t0) / 1e6;
    CHECK(bad == 0, "flash: 16 MB read through the cache, %u words wrong, %.1f MB/s (with the checking)", (unsigned)bad,
          16 / secs);
    free(buf);
}

// PSRAM: every block it will give, written and checked with three patterns
typedef struct { uint32_t *p; size_t bytes; } blk_t;

static size_t psram_pass(blk_t *b, int n, uint32_t seed)
{
    size_t bad = 0;
    for (int i = 0; i < n; i++) fill(b[i].p, b[i].bytes / 4, seed, i << 24);
    for (int i = 0; i < n; i++) bad += mismatches(b[i].p, b[i].bytes / 4, seed, i << 24);
    return bad;
}

static blk_t s_blk[64];
static int s_nblk;
static size_t s_psram_bytes;

static void psram(void)
{
    while (s_nblk < 64) {
        size_t big = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
        if (big < 64 * 1024) break;
        big &= ~(size_t)3;
        uint32_t *p = heap_caps_malloc(big, MALLOC_CAP_SPIRAM);
        if (!p) break;
        s_blk[s_nblk++] = (blk_t){ p, big };
        s_psram_bytes += big;
    }
    printf("psram: testing %u KB in %d blocks\n", (unsigned)(s_psram_bytes / 1024), s_nblk);
    static const uint32_t seeds[] = { 0x00000000u, 0xFFFFFFFFu, 0x5A5AA5A5u };
    for (int k = 0; k < 3; k++) {
        const int64_t t0 = esp_timer_get_time();
        const size_t bad = psram_pass(s_blk, s_nblk, seeds[k]);
        const double secs = (esp_timer_get_time() - t0) / 1e6;
        CHECK(bad == 0, "psram: pattern %d, %u words wrong, %.1f MB/s written and checked", k, (unsigned)bad,
              2.0 * s_psram_bytes / 1048576 / secs);
    }
    // Plain bandwidth: memset and memcpy over 1 MB (the cache is 64 KB: these go to the chip)
    uint8_t *a = (uint8_t *)s_blk[0].p, *b = a + 1024 * 1024;
    if (s_blk[0].bytes >= 2 * 1024 * 1024) {
        int64_t t0 = esp_timer_get_time();
        for (int i = 0; i < 8; i++) memset(a, i, 1024 * 1024);
        printf("psram: memset %.1f MB/s\n", 8 / ((esp_timer_get_time() - t0) / 1e6));
        t0 = esp_timer_get_time();
        for (int i = 0; i < 8; i++) memcpy(b, a, 1024 * 1024);
        printf("psram: memcpy %.1f MB/s (copied)\n", 8 / ((esp_timer_get_time() - t0) / 1e6));
    }
}

// Both at once, as the firmware does: core 1 writes and checks PSRAM while core 0 reads flash through the cache
static volatile size_t s_stress_bad_flash, s_stress_bad_psram;
static volatile int s_stress_done;
static volatile unsigned s_rounds_flash, s_rounds_psram;

static void stress_flash(void *arg)
{
    const int64_t end = esp_timer_get_time() + 20000000;
    while (esp_timer_get_time() < end)
    {
        s_stress_bad_flash += mismatches(s_map, TEST_BYTES / 4, 0xF1A5u, 0);
        s_rounds_flash++;
        vTaskDelay(1);                                 // (the main task reports progress meanwhile)
    }
    s_stress_done++;
    vTaskDelete(NULL);
}

static void stress_psram(void *arg)
{
    const int64_t end = esp_timer_get_time() + 20000000;
    uint32_t seed = 1;
    while (esp_timer_get_time() < end)
    {
        s_stress_bad_psram += psram_pass(s_blk, s_nblk, seed++ * 0x9E3779B9u);
        s_rounds_psram++;
    }
    s_stress_done++;
    vTaskDelete(NULL);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));                   // time for the console to attach
    printf("\nBOARDCHECK: CPU %d MHz, flash %s %s, PSRAM octal %d MHz\n", CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
           FLASH_MODE, FLASH_MHZ, CONFIG_SPIRAM_SPEED);
    printf("temperature: %.1f C\n", temperature());
    chip();
    cpu();
    flash();
    psram();
    if (s_map && s_nblk) {
        printf("stress: 20 s of PSRAM on core 1 and flash on core 0 together\n");
        xTaskCreatePinnedToCore(stress_flash, "sf", 4096, NULL, 5, NULL, 0);
        xTaskCreatePinnedToCore(stress_psram, "sp", 4096, NULL, 5, NULL, 1);
        for (int t = 0; s_stress_done < 2; t++) {
            vTaskDelay(pdMS_TO_TICKS(200));
            if (t % 25 == 24)
                printf("stress: %d s, %u flash and %u PSRAM rounds, %u and %u words wrong so far\n", (t + 1) / 5,
                       s_rounds_flash, s_rounds_psram, (unsigned)s_stress_bad_flash, (unsigned)s_stress_bad_psram);
        }
        CHECK(s_stress_bad_flash == 0 && s_stress_bad_psram == 0, "stress: %u flash and %u PSRAM words wrong",
              (unsigned)s_stress_bad_flash, (unsigned)s_stress_bad_psram);
    }
    printf("temperature: %.1f C\n", temperature());
    if (s_fail) printf("BOARDCHECK FAIL (%d)\n", s_fail);
    else printf("BOARDCHECK PASS\n");
    while (1) vTaskDelay(pdMS_TO_TICKS(10000));
}

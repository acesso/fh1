#include <string.h>
#include <stdio.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include "fh1_storage.h"
#include "esp_littlefs.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdspi_host.h"
#include "driver/sdmmc_host.h"
#include "driver/spi_common.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_heap_caps.h"

static const char *TAG = "storage";

// ── Internal partition ──

static void make_int_dirs(void)
{
    fh1_mkdirs(FH1_APPS_DIR);
    fh1_mkdirs(FH1_DATA_DIR);
    fh1_mkdirs(FH1_INT_PACKAGES);
}

esp_err_t fh1_storage_init(void)
{
    esp_vfs_littlefs_conf_t conf = {
        .base_path = FH1_INT_PATH,
        .partition_label = "apps",
        .format_if_mount_failed = true,
    };
    esp_err_t err = esp_vfs_littlefs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "internal storage: %s", esp_err_to_name(err));
        return err;
    }
    make_int_dirs();
    fh1_fs_info_t fi;
    if (fh1_int_info(&fi) == ESP_OK) {
        ESP_LOGI(TAG, "internal: %llu of %llu KB used", fi.used / 1024, fi.total / 1024);
    }
    return ESP_OK;
}

// LittleFS counts its used blocks by walking the file system on flash, so the answer is cached:
// the dev console asks every second. Writes through FH1 code call fh1_int_info_changed().
static fh1_fs_info_t s_int_info;
static int64_t s_int_info_at = -1;

void fh1_int_info_changed(void) { s_int_info_at = -1; }

esp_err_t fh1_int_info(fh1_fs_info_t *info)
{
    int64_t now = esp_timer_get_time();
    if (s_int_info_at < 0 || now - s_int_info_at > 10 * 1000000) {
        size_t total = 0, used = 0;
        esp_err_t err = esp_littlefs_info("apps", &total, &used);
        if (err != ESP_OK) return err;
        s_int_info.total = total;
        s_int_info.used = used;
        s_int_info_at = now;
    }
    *info = s_int_info;
    return ESP_OK;
}

esp_err_t fh1_int_format(void)
{
    ESP_LOGW(TAG, "formatting the internal apps partition");
    esp_err_t err = esp_littlefs_format("apps");
    if (err == ESP_OK) make_int_dirs();
    fh1_int_info_changed();
    return err;
}

// ── Helpers ──

esp_err_t fh1_mkdirs(const char *path)
{
    char tmp[128];
    strlcpy(tmp, path, sizeof(tmp));
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0775);
            *p = '/';
        }
    }
    if (mkdir(tmp, 0775) != 0) {
        struct stat st;
        if (stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode)) return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t fh1_mkdirs_parent(const char *file)
{
    char tmp[128];
    strlcpy(tmp, file, sizeof(tmp));
    char *slash = strrchr(tmp, '/');
    if (!slash || slash == tmp) return ESP_OK;
    *slash = 0;
    return fh1_mkdirs(tmp);
}

static fh1_data_root_fn s_data_root;

void fh1_set_data_root_fn(fh1_data_root_fn fn) { s_data_root = fn; }

void fh1_data_dir(const char *app, char *out, size_t n)
{
    char root[64] = FH1_DATA_DIR;
    if (s_data_root) s_data_root(root, sizeof(root));
    snprintf(out, n, "%s/%s", root, app);
}

esp_err_t fh1_rmtree(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0) return ESP_OK;
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0 ? ESP_OK : ESP_FAIL;
    DIR *dir = opendir(path);
    if (!dir) return ESP_FAIL;
    struct dirent *e;
    char child[384];
    while ((e = readdir(dir)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        if (snprintf(child, sizeof(child), "%s/%.255s", path, e->d_name) >= (int)sizeof(child)) continue;
        fh1_rmtree(child);
    }
    closedir(dir);
    return rmdir(path) == 0 ? ESP_OK : ESP_FAIL;
}

// ── SD card ──
// No card-detect line is read: while no card is mounted, the poll tries to mount one every few seconds; while
// mounted, it checks the card still answers.

static SemaphoreHandle_t s_sd_lock;
static sdmmc_card_t *s_card;
static bool s_bus_ready, s_ejected;
static int s_poll_skip;
static int s_force_khz;     // !sdtest <kb> <khz>: mount at this clock only (0: 40 MHz, falling back to 20)
static int s_force_width, s_force_timeout_ms;   // !sdtest <kb> <khz> <width> <timeout ms>, 0: the defaults
static int s_force_drive = -1;                  // and <drive 0-3> on the six SD pins, -1: the board's own
static int s_drive = -1;                        // the drive the SD pins got at the last mount, -1: the GPIO default
static fh1_device_t *s_sd_dev;

static void sd_quiet(bool quiet)
{
    static const char *const tags[] = { "sdmmc_common", "sdmmc_init", "sdmmc_sd", "sdspi_host", "sdspi_transaction", "vfs_fat_sdmmc", "gpio",
                                        "sdmmc_periph", "SD_TRANS", "SD_HOST" };
    for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); i++) {
        esp_log_level_set(tags[i], quiet ? ESP_LOG_NONE : ESP_LOG_WARN);
    }
}

static esp_err_t sd_mount_spi(const fh1_sd_spi_cfg_t *cfg, const esp_vfs_fat_sdmmc_mount_config_t *mc)
{
    if (!s_bus_ready) {
        spi_bus_config_t bus = {
            .mosi_io_num = cfg->mosi, .miso_io_num = cfg->miso, .sclk_io_num = cfg->sclk,
            .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = 4096,
        };
        esp_err_t err = spi_bus_initialize(cfg->host, &bus, SPI_DMA_CH_AUTO);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
        s_bus_ready = true;
    }
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = cfg->host;
    host.max_freq_khz = 20000;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = cfg->host;
    slot.gpio_cs = cfg->cs;
    return esp_vfs_fat_sdspi_mount(FH1_SD_PATH, &host, &slot, mc, &s_card);
}

// High speed (40 MHz) first; a card that answers but fails there (or hand wiring that cannot carry it) gets the
// default 20 MHz. No answer at all (a timeout) is no card: no second try.
static esp_err_t sd_mount_mmc(const fh1_sd_mmc_cfg_t *cfg, const esp_vfs_fat_sdmmc_mount_config_t *mc)
{
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    const int width = s_force_width ? s_force_width : cfg->width;
    slot.width = width;
    slot.clk = cfg->clk;
    slot.cmd = cfg->cmd;
    slot.d0 = cfg->d0;
    if (width == 4) {
        slot.d1 = cfg->d1;
        slot.d2 = cfg->d2;
        slot.d3 = cfg->d3;
    }
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;    // on top of the breakout's own
    esp_err_t err = ESP_FAIL;
    static const int khz[] = { SDMMC_FREQ_HIGHSPEED, SDMMC_FREQ_DEFAULT };
    for (int i = 0; i < 2; i++) {
        if (s_force_khz && i > 0) break;
        sdmmc_host_t host = SDMMC_HOST_DEFAULT();
        host.max_freq_khz = s_force_khz ? s_force_khz : khz[i];
        if (s_force_width) host.flags = (host.flags & ~(SDMMC_HOST_FLAG_1BIT | SDMMC_HOST_FLAG_4BIT)) | (width == 1 ? SDMMC_HOST_FLAG_1BIT : SDMMC_HOST_FLAG_4BIT);
        if (s_force_timeout_ms) host.command_timeout_ms = s_force_timeout_ms;
        err = esp_vfs_fat_sdmmc_mount(FH1_SD_PATH, &host, &slot, mc, &s_card);
        if (err == ESP_OK || err == ESP_ERR_TIMEOUT) break;
    }
    const int drive = s_force_drive >= 0 ? s_force_drive : cfg->drive - 1;
    s_drive = drive;
    if (err == ESP_OK && drive >= 0) {
        const int pins[] = { cfg->clk, cfg->cmd, cfg->d0, cfg->d1, cfg->d2, cfg->d3 };
        for (int i = 0; i < (width == 4 ? 6 : 3); i++) gpio_set_drive_capability(pins[i], (gpio_drive_cap_t)drive);
    }
    return err;
}

static esp_err_t sd_try_mount(fh1_device_t *d, bool quiet)
{
    const bool mmc = d->drv == &fh1_sd_mmc_driver;
    esp_vfs_fat_sdmmc_mount_config_t mc = {
        .format_if_mount_failed = false,
        .max_files = 8,
        .allocation_unit_size = 16 * 1024,
    };
    if (quiet) sd_quiet(true);
    esp_err_t err = mmc ? sd_mount_mmc(d->cfg, &mc) : sd_mount_spi(d->cfg, &mc);
    if (quiet) sd_quiet(false);
    if (err != ESP_OK) {
        s_card = NULL;
        return ESP_ERR_NOT_FOUND;
    }
    char bus[16];
    if (mmc) snprintf(bus, sizeof(bus), "SDMMC %d-bit", s_card->log_bus_width ? 1 << s_card->log_bus_width : 1);
    else strlcpy(bus, "SPI", sizeof(bus));
    snprintf(d->info, sizeof(d->info), "%s, %llu MB, %s %lu kHz", s_card->cid.name[0] ? s_card->cid.name : "SD card",
             (unsigned long long)s_card->csd.capacity * s_card->csd.sector_size / (1024 * 1024), bus,
             (unsigned long)s_card->real_freq_khz);
    fh1_mkdirs(FH1_SD_PACKAGES);
    ESP_LOGI(TAG, "SD mounted: %s", d->info);
    return ESP_OK;
}

static void sd_unmount(void)
{
    if (s_card) {
        esp_vfs_fat_sdcard_unmount(FH1_SD_PATH, s_card);
        s_card = NULL;
    }
}

static esp_err_t sd_probe(fh1_device_t *d)
{
    if (!s_sd_lock) s_sd_lock = xSemaphoreCreateMutex();
    s_sd_dev = d;
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    esp_err_t err = s_card ? ESP_OK : (s_ejected ? ESP_ERR_NOT_FOUND : sd_try_mount(d, true));
    xSemaphoreGive(s_sd_lock);
    return err;
}

static void sd_stop(fh1_device_t *d)
{
    if (!s_sd_lock) s_sd_lock = xSemaphoreCreateMutex();
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    sd_unmount();
    xSemaphoreGive(s_sd_lock);
}

static void sd_poll(fh1_device_t *d)
{
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    if (s_card) {
        if (sdmmc_get_status(s_card) != ESP_OK) {
            ESP_LOGW(TAG, "SD card removed");
            sd_unmount();
            xSemaphoreGive(s_sd_lock);
            fh1_dev_report(d, FH1_DEV_ABSENT, "card removed");
            return;
        }
    } else if (!s_ejected && ++s_poll_skip >= 3) {
        s_poll_skip = 0;
        if (sd_try_mount(d, true) == ESP_OK) {
            xSemaphoreGive(s_sd_lock);
            fh1_dev_report(d, FH1_DEV_READY, "");
            return;
        }
    }
    xSemaphoreGive(s_sd_lock);
}

const fh1_driver_t fh1_sd_spi_driver = {
    .name = "sdspi",
    .probe = sd_probe,
    .stop = sd_stop,
    .poll = sd_poll,
};

const fh1_driver_t fh1_sd_mmc_driver = {
    .name = "sdmmc",
    .probe = sd_probe,
    .stop = sd_stop,
    .poll = sd_poll,
};

void fh1_sd_info(fh1_sd_info_t *info)
{
    memset(info, 0, sizeof(*info));
    if (!s_sd_lock) return;
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    info->ejected = s_ejected;
    if (s_card) {
        info->mounted = true;
        strlcpy(info->name, s_card->cid.name, sizeof(info->name));
        info->speed_khz = s_card->real_freq_khz;
        info->capacity = (uint64_t)s_card->csd.capacity * s_card->csd.sector_size;
        esp_vfs_fat_info(FH1_SD_PATH, &info->total, &info->free);
    }
    xSemaphoreGive(s_sd_lock);
}

esp_err_t fh1_sd_mount(void)
{
    if (!s_sd_dev) return ESP_ERR_INVALID_STATE;
    if (s_sd_dev->state == FH1_DEV_DISABLED) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    s_ejected = false;
    esp_err_t err = s_card ? ESP_OK : sd_try_mount(s_sd_dev, false);
    xSemaphoreGive(s_sd_lock);
    fh1_dev_report(s_sd_dev, err == ESP_OK ? FH1_DEV_READY : FH1_DEV_ABSENT, err == ESP_OK ? "" : "no card");
    return err;
}

esp_err_t fh1_sd_eject(void)
{
    if (!s_sd_dev) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    sd_unmount();
    s_ejected = true;
    xSemaphoreGive(s_sd_lock);
    fh1_dev_report(s_sd_dev, FH1_DEV_ABSENT, "ejected");
    ESP_LOGI(TAG, "SD ejected");
    return ESP_OK;
}

esp_err_t fh1_sd_format(void)
{
    if (!s_sd_lock) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (s_card) {
        ESP_LOGW(TAG, "formatting the SD card");
        err = esp_vfs_fat_sdcard_format(FH1_SD_PATH, s_card);
        if (err == ESP_OK) fh1_mkdirs(FH1_SD_PACKAGES);
    }
    xSemaphoreGive(s_sd_lock);
    return err;
}

// Write a patterned file to the card, read it back and compare (the console's !sdtest). khz > 0 remounts at that
// clock first (with width 1 or 4, a command timeout and a pin drive 0-3, when given), and stays until the next remount; khz < 0
// goes back to the board's own settings.
void fh1_sd_selftest(int kb, int khz, int width, int timeout_ms, int drive)
{
    if (!s_sd_dev || !s_sd_lock) { ESP_LOGW(TAG, "sdtest: no SD device"); return; }
    if (khz) {
        xSemaphoreTake(s_sd_lock, portMAX_DELAY);
        sd_unmount();
        s_force_khz = khz > 0 ? khz : 0;
        s_force_width = khz > 0 && (width == 1 || width == 4) ? width : 0;
        s_force_timeout_ms = khz > 0 && timeout_ms > 0 ? timeout_ms : 0;
        s_force_drive = khz > 0 && drive >= 0 && drive <= 3 ? drive : -1;
        s_ejected = false;
        const esp_err_t m = sd_try_mount(s_sd_dev, false);
        xSemaphoreGive(s_sd_lock);
        fh1_dev_report(s_sd_dev, m == ESP_OK ? FH1_DEV_READY : FH1_DEV_ABSENT, m == ESP_OK ? "" : "no card");
        if (m != ESP_OK) { ESP_LOGW(TAG, "sdtest: no mount at %d kHz", khz); return; }
    }
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    if (!s_card) { xSemaphoreGive(s_sd_lock); ESP_LOGW(TAG, "sdtest: no card mounted"); return; }
    if (kb < 4) kb = 4;
    const char *path = FH1_SD_PATH "/fh1-sdtest.bin";
    uint32_t *buf = heap_caps_malloc(4096, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!buf) { xSemaphoreGive(s_sd_lock); ESP_LOGW(TAG, "sdtest: no buffer"); return; }
    const int blocks = kb / 4;
    int bad = 0, done = 0;
    int64_t t0 = esp_timer_get_time();
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { ESP_LOGW(TAG, "sdtest: open for write: errno %d (%s)", errno, strerror(errno)); goto out; }
    for (int b = 0; b < blocks; b++) {
        for (int i = 0; i < 1024; i++) buf[i] = (uint32_t)(b * 1024 + i) * 2654435761u;
        if (write(fd, buf, 4096) != 4096) { ESP_LOGW(TAG, "sdtest: write at block %d: errno %d (%s)", b, errno, strerror(errno)); break; }
        done++;
    }
    if (close(fd) != 0) ESP_LOGW(TAG, "sdtest: close after write: errno %d (%s)", errno, strerror(errno));
    int64_t t1 = esp_timer_get_time();
    if (done < blocks) goto out;
    fd = open(path, O_RDONLY);
    if (fd < 0) { ESP_LOGW(TAG, "sdtest: open for read: errno %d (%s)", errno, strerror(errno)); goto out; }
    for (int b = 0; b < blocks; b++) {
        if (read(fd, buf, 4096) != 4096) { ESP_LOGW(TAG, "sdtest: read at block %d: errno %d (%s)", b, errno, strerror(errno)); bad = -1; break; }
        for (int i = 0; i < 1024; i++) if (buf[i] != (uint32_t)(b * 1024 + i) * 2654435761u) bad++;
    }
    close(fd);
    int64_t t2 = esp_timer_get_time();
    if (bad >= 0) {
        ESP_LOGI(TAG, "sdtest: %d KB at %lu kHz %d-bit, drive %d: write %d KB/s, read %d KB/s, %d bad words", kb,
                 (unsigned long)s_card->real_freq_khz, s_card->log_bus_width ? 1 << s_card->log_bus_width : 1,
                 s_sd_dev->drv == &fh1_sd_mmc_driver ? s_drive : -1,
                 (int)(kb * 1000000LL / (t1 - t0 + 1)), (int)(kb * 1000000LL / (t2 - t1 + 1)), bad);
    }
    unlink(path);
out:
    heap_caps_free(buf);
    xSemaphoreGive(s_sd_lock);
}

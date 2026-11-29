// Storage: the internal apps partition (LittleFS at /int) and the micro-SD card (FAT at /sd).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "esp_err.h"
#include "fh1_devices.h"

#define FH1_INT_PATH "/int"
#define FH1_SD_PATH  "/sd"
#define FH1_INT_PACKAGES FH1_INT_PATH "/packages"   // packages staged on the device (uploaded or downloaded)
#define FH1_SD_PACKAGES  FH1_SD_PATH "/packages"
#define FH1_APPS_DIR     FH1_INT_PATH "/apps"       // installed apps, one folder each
#define FH1_SD_APPS_DIR  FH1_SD_PATH "/apps"        // the same on the SD card: apps install there when a card is in
#define FH1_DATA_DIR     FH1_INT_PATH "/data"       // app data, one folder each

esp_err_t fh1_storage_init(void);     // mounts /int, formatting it on first boot

typedef struct {
    uint64_t total, used;
} fh1_fs_info_t;
esp_err_t fh1_int_info(fh1_fs_info_t *info);   // cached for up to 10 s
void fh1_int_info_changed(void);                // after writing: refresh on the next call
esp_err_t fh1_int_format(void);       // erases installed apps, their data and staged packages

// The SD card slot, as a device driver (storage.sd): over SPI (cfg a fh1_sd_spi_cfg_t) or the S3's SDMMC host
// (cfg a fh1_sd_mmc_cfg_t, any GPIOs through its matrix).
typedef struct {
    int host;                         // spi_host_device_t
    int mosi, miso, sclk, cs;
} fh1_sd_spi_cfg_t;
extern const fh1_driver_t fh1_sd_spi_driver;

typedef struct {
    int width;                        // 1 or 4 (d1-d3 unused at 1)
    int clk, cmd, d0, d1, d2, d3;
    int drive;                        // GPIO drive 1-4 (GPIO_DRIVE_CAP_0..3 + 1) on the SD pins; 0 keeps the default
} fh1_sd_mmc_cfg_t;
extern const fh1_driver_t fh1_sd_mmc_driver;

typedef struct {
    bool mounted;
    bool ejected;                     // unmounted by the user; stays out until "mount"
    char name[12];
    uint32_t speed_khz;
    uint64_t capacity, total, free;   // bytes
} fh1_sd_info_t;
void fh1_sd_info(fh1_sd_info_t *info);
esp_err_t fh1_sd_mount(void);
esp_err_t fh1_sd_eject(void);
esp_err_t fh1_sd_format(void);
void fh1_sd_selftest(int kb, int khz, int width, int timeout_ms, int drive);   // !sdtest: write, read back, compare (see storage.c)        // FAT, then recreates /sd/packages

esp_err_t fh1_mkdirs(const char *path);
esp_err_t fh1_mkdirs_parent(const char *file);   // the folders above a file
esp_err_t fh1_rmtree(const char *path);
// A folder as a plain tar stream (files and folders, names up to 99 bytes below it; no folder: an empty archive),
// and a stream written out under dest (relative names only, at most max_bytes of files).
esp_err_t fh1_tar_write(FILE *out, const char *dir);
esp_err_t fh1_tar_extract(FILE *in, const char *dest, uint32_t max_bytes);

// App data: <root>/<app>. The root is FH1_DATA_DIR until users exist; then it is the data folder of the user
// playing as player 1 (fh1_users sets the function), so each user keeps their own saves.
typedef void (*fh1_data_root_fn)(char *out, size_t n);
void fh1_set_data_root_fn(fh1_data_root_fn fn);
void fh1_data_dir(const char *app, char *out, size_t n);

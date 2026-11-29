idf_component_register(
    SRCS "storage.c" "tar.c"
    INCLUDE_DIRS "include"
    REQUIRES fh1_core esp_timer fatfs sdmmc esp_driver_sdspi esp_driver_sdmmc esp_driver_spi esp_driver_gpio vfs
)

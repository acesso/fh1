idf_component_register(SRCS "boardcheck.c"
                       PRIV_REQUIRES esp_psram spi_flash esp_partition esp_timer efuse esp_driver_tsens esp_hw_support)

idf_component_register(
    SRCS "apps.c" "apps_games.c" "apps_music.c" "music_deck.c" "apps_bridges.c" "apps_io.c" "apps_users.c" "apps_net.c" "apps_play.c" "apps_saves.c" "apps_install.c" "netplay.c" "pkg.c" "run.c" "lights.c" "apps_prefs.c" "power.c" "sfx.c" "stress.c"
    INCLUDE_DIRS "include"
    REQUIRES fh1_users fh1_avatar fh1_core fh1_ui fh1_board fh1_storage fh1_devconsole fh1_ota fh1_gb fh1_nes fh1_sms fh1_sdk fh1_player fh1_bridge esp_wifi esp_app_format esp_timer mbedtls spi_flash esp_psram esp_hw_support
)
# fh1_sdk.h: the firmware has its own declarations of keys, capabilities and audio.
target_compile_definitions(${COMPONENT_LIB} PRIVATE FH1_FIRMWARE)
# Labels are fixed-size buffers: cutting long text short is intended.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
# elf_loader's relocations look addresses up through run.c's __wrap_esp_elf_map_sym (an address one past a section's end).
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_elf_map_sym")

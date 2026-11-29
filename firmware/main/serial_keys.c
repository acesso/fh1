// Keys over the serial console, the dev board's fallback input (tools/keys.py sends them).
// Single characters are key taps; a line starting with '!' is a command (see console_cmd()).
// The dev board reads UART0 (its USB-serial chip); the FH1 the S3's own USB port (USB-Serial/JTAG), its console:
// UART0's pins, GPIO43 and 44, are the micro-SD's D1 and D3.
#include <string.h>
#include "serial_keys.h"
#include "fh1_input.h"
#include "sdkconfig.h"
#include "driver/uart.h"
#if CONFIG_FH1_BOARD_FH1
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static console_cmd_fn s_cmd;

static int key_for(char c)
{
    switch (c) {
    case 'w': return FH1_KEY_UP;
    case 's': return FH1_KEY_DOWN;
    case 'a': return FH1_KEY_LEFT;
    case 'd': return FH1_KEY_RIGHT;
    case 'j': case 'z': return FH1_KEY_RED;
    case 'k': case 'x': return FH1_KEY_YELLOW;
    case 'u': return FH1_KEY_BLUE;
    case 'i': return FH1_KEY_GREEN;
    case '\r': case '\n': return FH1_KEY_START;
    case ' ': return FH1_KEY_SELECT;
    case 'm': case '\t': return FH1_KEY_MENU;
    case 'q': return FH1_KEY_L1;
    case 'e': return FH1_KEY_R1;
    }
    return -1;
}

static void tap(int key)
{
    fh1_input_post(key, true);
    vTaskDelay(pdMS_TO_TICKS(20));
    fh1_input_post(key, false);
}

static int read_byte(uint8_t *c)
{
#if CONFIG_FH1_BOARD_FH1
    return usb_serial_jtag_read_bytes(c, 1, portMAX_DELAY);
#else
    return uart_read_bytes(UART_NUM_0, c, 1, portMAX_DELAY);
#endif
}

static void serial_task(void *arg)
{
    char line[160];
    int n = 0, esc = 0;
    bool in_cmd = false;
    for (;;) {
        uint8_t c;
        if (read_byte(&c) != 1) continue;
        if (in_cmd) {
            if (c == '\r' || c == '\n') {
                line[n] = 0;
                in_cmd = false;
                if (s_cmd) s_cmd(line);
            } else if (n < (int)sizeof(line) - 1) {
                line[n++] = c;
            }
            continue;
        }
        if (c == '!') { in_cmd = true; n = 0; continue; }
        // Arrow keys arrive as ESC [ A..D
        if (esc == 0 && c == 0x1b) { esc = 1; continue; }
        if (esc == 1) { esc = (c == '[') ? 2 : 0; continue; }
        if (esc == 2) {
            esc = 0;
            int k = c == 'A' ? FH1_KEY_UP : c == 'B' ? FH1_KEY_DOWN : c == 'C' ? FH1_KEY_RIGHT : c == 'D' ? FH1_KEY_LEFT : -1;
            if (k >= 0) tap(k);
            continue;
        }
        int k = key_for((char)c);
        if (k >= 0) tap(k);
    }
}

void serial_keys_start(console_cmd_fn on_command)
{
    s_cmd = on_command;
#if CONFIG_FH1_BOARD_FH1
    usb_serial_jtag_driver_config_t uc = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    usb_serial_jtag_driver_install(&uc);
    usb_serial_jtag_vfs_use_driver();             // the log through the driver too, not past it to the same FIFO
#else
    uart_driver_install(UART_NUM_0, 512, 0, 0, NULL, 0);
#endif
    xTaskCreatePinnedToCore(serial_task, "serial_keys", 4096, NULL, 2, NULL, 0);
}

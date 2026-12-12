// The ESP8266 module as the program sees it: its uart, its GPIO0 / RST lines, a microsecond clock. On the board
// esp_hal.c drives ef_esp (io.h); the host build (host/rom_model.c) puts a model of the module behind it.
#pragma once
#include <stdint.h>

void esp_baud(uint32_t clocks_per_bit);   // ESP_T115200, ESP_T74880, ESP_T921600 (io.h); the next byte on
void esp_gpio0(int low);                  // 1: GPIO0 low (the ROM loader at the next reset)
void esp_rst(int low);                    // 1: RST low (Go / Mini; the Mini G has no RST line)
int esp_getc(void);                       // a received byte, -1 none
void esp_putc(uint8_t c);                 // waits while the tx fifo is full
void esp_flush_rx(void);
int esp_lost(void);                       // 1: received bytes were lost since the last call
uint32_t esp_us(void);                    // microseconds, wrapping
int esp_board(void);                      // 0 Go, 1 Mini, 2 Mini G (ESP_BOARD of ef_esp)
int esp_reset_req(void);                  // 1 once per trigger of the OSD item Reset ESP
void esp_wait_us(uint32_t us);

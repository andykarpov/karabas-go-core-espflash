// esp_hal.h on the board: ef_esp (rtl/io/ef_esp.v) through the registers of io.h.
#include "esp_hal.h"
#include "io.h"

static uint32_t ctl = ESP_G0_LOW;   // the line bits of ESP_CTL as last written (reset: GPIO0 low, RST released)
static int lost;

void esp_baud(uint32_t clocks_per_bit) { ESP_CTL = ctl | ESP_BIT(clocks_per_bit); }
void esp_gpio0(int low) { ctl = low ? (ctl | ESP_G0_LOW) : (ctl & ~ESP_G0_LOW); ESP_CTL = ctl; }
void esp_rst(int low) { ctl = low ? (ctl | ESP_RST_LOW) : (ctl & ~ESP_RST_LOW); ESP_CTL = ctl; }

int esp_getc(void) {
  uint32_t d = ESP_DATA;
  if (d & ESP_D_LOST) lost = 1;
  return (d & ESP_D_VALID) ? (int) (d & 0xFF) : -1;
}

void esp_putc(uint8_t c) {
  // DATA reads take a received byte: watch the tx side through CTL instead (busy = the fifo is not empty);
  // the fifo holds 64, so wait for it to drain once it may be full
  static int queued;
  if (queued >= 60) { while (ESP_CTL & ESP_TX_BUSY) ; queued = 0; }
  if (!(ESP_CTL & ESP_TX_BUSY)) queued = 0;
  ESP_DATA = c;
  queued++;
}

void esp_flush_rx(void) { ESP_CTL = ctl | ESP_FLUSH; lost = 0; }
int esp_lost(void) { int l = lost; lost = 0; return l; }
uint32_t esp_us(void) { return R_US; }
int esp_board(void) { return (int) ESP_BOARD(ESP_CTL); }

int esp_reset_req(void) {
  if (!(ESP_CTL & ESP_REQ)) return 0;
  ESP_CTL = ctl | ESP_REQ_CLR;
  return 1;
}

void esp_wait_us(uint32_t us) { uint32_t t0 = esp_us(); while (esp_us() - t0 < us) ; }

#include "detect.h"
#include "at.h"
#include "esp_hal.h"
#include "io.h"

static void pulse_rst(void) { esp_rst(1); esp_wait_us(50000); esp_rst(0); }

// the boot log of the ROM at 74880 for ms: N of "boot mode:(N,", -1 if not seen
static int boot_log(uint32_t ms) {
  static const char key[] = "boot mode:(";
  int k = 0, mode = -1;
  uint32_t t0 = esp_us();
  while (esp_us() - t0 < ms * 1000u) {
    int c = esp_getc();
    if (c < 0) continue;
    if (key[k] == 0) { if (mode < 0 && c >= '0' && c <= '7') mode = c - '0'; k = 0; continue; }
    k = c == key[k] ? k + 1 : (c == key[0] ? 1 : 0);
  }
  return mode;
}

static int find_loader(void) {
  for (int a = 0; a < 7; a++)
    if (rom_sync(100) == 0) return 1;
  return 0;
}

void detect_run(det_result_t *r) {
  r->state = DET_NONE;
  r->at_ver[0] = r->sdk_ver[0] = 0;
  r->at_tried = 0;
  r->boot_mode = -1;
  r->map = 0;
  int board = esp_board();
  if (board != 2) {
    // Go / Mini: the firmware first (GPIO0 high), then the loader (GPIO0 low), both by a reset of our own
    esp_baud(ESP_T115200);
    esp_gpio0(0);
    esp_flush_rx();
    pulse_rst();
    r->at_tried = 1;
    at_gmr(r->at_ver, r->sdk_ver, sizeof r->at_ver, 2500, 1500);
    esp_gpio0(1);
    esp_baud(ESP_T74880);
    esp_flush_rx();
    pulse_rst();
    r->boot_mode = boot_log(250);
    esp_baud(ESP_T115200);
    esp_flush_rx();
  }
  // Mini G: GPIO0 is low from configuration and the firmware reset the module at the core load
  if (find_loader() && rom_chip(&r->info) == 0) {
    r->state = DET_LOADER;
    r->map = r->info.flash_mb >= 2 ? 5 : r->info.flash_mb == 1 ? 2 : 0;
  } else if (board == 2) {
    r->at_tried = 1;
    if (at_gmr(r->at_ver, r->sdk_ver, sizeof r->at_ver, 0, 1500) == 0) r->state = DET_NOWIRE;
  } else if (r->at_ver[0]) r->state = DET_NOWIRE;
  if (board != 2) {
    // leave the module running its firmware (the other cores expect it): GPIO0 high, a reset; flashing (Ф2)
    // enters the loader again
    esp_gpio0(0);
    pulse_rst();
  }
}

#include "detect.h"
#include "at.h"
#include "esp_hal.h"
#include "io.h"

static void pulse_rst(void) { esp_rst(1); esp_wait_us(50000); esp_rst(0); }

// the boot log of the ROM at 74880 for ms: N of "boot mode:(N,M)" (-1 if not seen), "N,M" into txt
static int boot_log(uint32_t ms, char *txt) {
  static const char key[] = "boot mode:(";
  int k = 0, n = -1;   // n >= 0: taking the text in the brackets
  txt[0] = 0;
  uint32_t t0 = esp_us();
  while (esp_us() - t0 < ms * 1000u) {
    int c = esp_getc();
    if (c < 0) continue;
    if (n >= 0) {
      if (c == ')' || n == 7 || !((c >= '0' && c <= '9') || c == ',')) { txt[n] = 0; n = -1; if (txt[0]) break; continue; }
      txt[n++] = (char) c;
      continue;
    }
    if (key[k] == 0) k = 0;
    k = c == key[k] ? k + 1 : (c == key[0] ? 1 : 0);
    if (key[k] == 0 && !txt[0]) { n = 0; k = 0; }
  }
  if (n > 0) txt[n] = 0;
  return txt[0] >= '0' && txt[0] <= '9' ? txt[0] - '0' : -1;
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
  r->boot_txt[0] = 0;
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
    r->boot_mode = boot_log(250, r->boot_txt);
    esp_baud(ESP_T115200);
    esp_flush_rx();
  }
  if (board == 2) {
    // Mini G: GPIO0 is low from configuration and the firmware reset the module at the core load (or for Reset
    // ESP of the OSD); ef_esp listens at 74880 until now: that boot log waits in the rx fifo
    r->boot_mode = boot_log(50, r->boot_txt);
    esp_baud(ESP_T115200);
    esp_flush_rx();
  }
  if (find_loader() && rom_chip(&r->info) == 0) {
    r->state = DET_LOADER;
    r->map = r->info.flash_mb >= 2 ? 5 : r->info.flash_mb == 1 ? 2 : 0;
  } else if (board == 2) {
    r->at_tried = 1;
    // the AT firmware has just taken the SYNC frames of the loader probe: a few tries
    for (int a = 0; a < 3 && r->state != DET_NOWIRE; a++)
      if (at_gmr(r->at_ver, r->sdk_ver, sizeof r->at_ver, 0, 1500) == 0) r->state = DET_NOWIRE;
  } else if (r->at_ver[0]) r->state = DET_NOWIRE;
  if (board == 2) {
    // back to 74880 for the boot log of the next reset (Reset ESP of the OSD: the firmware pulses RST)
    esp_baud(ESP_T74880);
    esp_flush_rx();
  } else {
    // leave the module running its firmware (the other cores expect it): GPIO0 high, a reset; flashing (Ф2)
    // enters the loader again
    esp_gpio0(0);
    pulse_rst();
  }
}

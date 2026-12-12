// The program of the ESP Flash CPU (rtl/soc/ef_soc.v): the theme of the boot menu, the board, the keys, the frame of
// the screens (docs/sketches/f0_*.png, approved 2026-12-12). The host build (host/) runs the same code on a fake board.
#include "app.h"
#include "esp_hal.h"
#include "mmio.h"
#include "rpc.h"
#include "scr.h"
#include "util.h"

static uint8_t buf[RPC_MAX];
char board_name[16] = "?", fw_build[9] = "?";

static void dbg(const char *s) { while (*s) R_DBG = (uint8_t) *s++; }
uint32_t now_ms(void) { return R_MS; }

// the [ft812] colours of karabas.ini (the theme of the boot menu); the defaults of scr.c if a value is missing
static void load_look(void) {
  static const char *keys[7] = { "color_bg", "color_gradient", "color_button", "color_active", "color_text",
                                 "color_text_active", "color_copyright" };
  uint32_t *dst = &look.bg;
  char req[200], *p = req;
  p = str_cpy(p, "0") + 1;
  for (int i = 0; i < 7; i++) { p = str_cpy(p, "ft812") + 1; p = str_cpy(p, keys[i]) + 1; }
  uint16_t n;
  if (rpc_call(RPC_CFG, 0, req, (uint16_t) (p - req), buf, sizeof(buf) - 1, &n, 2000) != RPC_OK) return;
  buf[n] = 0;
  const char *q = (const char *) buf, *end = (const char *) buf + n;
  for (int i = 0; i < 7 && q < end; i++) {
    int found = *q++;
    uint32_t v;
    if (found && parse_hex(q, &v)) dst[i] = v & 0xFFFFFF;
    while (q < end && *q) q++;
    q++;
  }
}

void draw_frame(const char *foot1, const char *foot2) {
  scr_clear();
  scr_logo(0, 0, C_LOGO, board_name[0] == 'G');   // "Go"
  scr_text(1, 5, "Karabas ESP Flash", C_TEXT_A, C_NONE);
  char t[48], *p = t;
  p = str_cpy(p, board_name); p = str_cpy(p, "  fw "); p = str_cpy(p, fw_build);
  scr_text(COLS - 1 - (int) (p - t), 5, t, C_DIM, C_NONE);
  scr_uline(1, 6, COLS - 2, C_LINE);
  if (foot1) scr_text(1, ROWS - 2, foot1, C_FOOT, C_NONE);
  if (foot2) scr_text(1, ROWS - 1, foot2, C_FOOT, C_NONE);
}

// ---------------------------------------------------------------- the keys: the presses of the keyboard reports

static uint32_t kbd0, kbd1, kbdn;
static uint8_t keyq[8];
static int keyq_n;

static int in_report(uint32_t k0, uint32_t k1, uint32_t c) {
  return ((k0 >> 8) & 0xFF) == c || ((k0 >> 16) & 0xFF) == c || (k0 >> 24) == c ||
         (k1 & 0xFF) == c || ((k1 >> 8) & 0xFF) == c || ((k1 >> 16) & 0xFF) == c;
}

static void poll_keys(void) {
  if (R_KBDN == kbdn) return;
  kbdn = R_KBDN;
  uint32_t k0 = R_KBD0, k1 = R_KBD1;
  uint32_t codes[6] = { (k0 >> 8) & 0xFF, (k0 >> 16) & 0xFF, k0 >> 24, k1 & 0xFF, (k1 >> 8) & 0xFF, (k1 >> 16) & 0xFF };
  for (int i = 0; i < 6; i++)
    if (codes[i] > 3 && !in_report(kbd0, kbd1, codes[i]) && keyq_n < 8) keyq[keyq_n++] = (uint8_t) codes[i];
  kbd0 = k0; kbd1 = k1;
}

int next_key(void) {
  poll_keys();
  if (!keyq_n) return 0;
  int k = keyq[0];
  for (int i = 1; i < keyq_n; i++) keyq[i - 1] = keyq[i];
  keyq_n--;
  return k;
}

// ---------------------------------------------------------------- the loop

void app_init(void) {
  uint32_t t0 = R_MS;
  while (!rpc_enabled() && R_MS - t0 < 3000) ;
  if (rpc_enabled()) {
    load_look();
    uint16_t n;
    if (rpc_call(RPC_SYS, 0, 0, 0, buf, sizeof(buf), &n, 1000) == RPC_OK && n >= 9) {
      for (int i = 0; i < 8; i++) fw_build[i] = (char) buf[i];
      fw_build[8] = 0;
      str_cpy(board_name, buf[8] == 1 ? "Go" : buf[8] == 2 ? "Mini rev C-F" : buf[8] == 3 ? "Mini G" : "?");
    }
  }
  scr_init();
  ui_searching();
  kbdn = R_KBDN;
  dbg("ef: drawn\n");
  ui_detect();
}

void app_step(void) {
  if (esp_reset_req()) ui_detect();   // the OSD item Reset ESP: the firmware (Mini G) or we reset it, look again
  int k = next_key();
  if (k) ui_key(k);
}

#ifndef HOST
int main(void) {
  app_init();
  for (;;) app_step();
}
#endif

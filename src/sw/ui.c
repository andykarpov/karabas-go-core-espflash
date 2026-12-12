// The screens of ESP Flash (docs/sketches/f0_1_module.png, f0_6_minig_nowire.png, approved 2026-12-12): the module
// found (or why not), the layout to write, the choice of the way to flash (the flashing itself: Ф2 / Ф3).
#include "app.h"
#include "bundle.h"
#include "detect.h"
#include "esp_hal.h"
#include "flash.h"
#include "scr.h"
#include "util.h"

det_result_t det;
static int sel;            // the chosen way: 0 ROM loader, 1 esptool stub
static const char *note;   // a line under the buttons
static flash_result_t fres;
static int flashed;        // 1: the screen shows the result of a flash (fres)

static void kv(int r, const char *k, const char *v, int fg) {
  scr_text(2, r, k, C_DIM, C_NONE);
  scr_text(18, r, v, fg, C_NONE);
}

static const char *vendor(uint32_t m) {
  switch (m) {
  case 0xEF: return "Winbond";
  case 0xC8: return "GigaDevice";
  case 0x20: return "XMC";
  case 0x68: return "Boya";
  case 0x5E: return "Zbit";
  case 0x85: return "Puya";
  case 0xC2: return "Macronix";
  case 0x1C: return "EON";
  case 0x0B: return "XTX";
  case 0xA1: return "Fudan";
  case 0x9D: return "ISSI";
  default: return "";
  }
}

static char *hex2(char *p, uint32_t v) { return fmt_hex(p, v & 0xFF, 2); }

static void flash_text(char *p) {
  const esp_info_t *i = &det.info;
  uint32_t code = (i->jedec >> 16) & 0xFF;
  if (i->flash_mb) { p = fmt_u(p, (uint32_t) i->flash_mb); p = str_cpy(p, " MB  "); }
  else p = str_cpy(p, code && code < 0x14 ? "below 1 MB  " : "size unknown  ");
  const char *v = vendor(i->jedec & 0xFF);
  if (*v) { p = str_cpy(p, v); p = str_cpy(p, " "); }
  p = hex2(p, i->jedec); *p++ = ' '; p = hex2(p, i->jedec >> 8); *p++ = ' '; p = hex2(p, i->jedec >> 16); *p = 0;
}

static void mac_text(char *p) {
  for (int k = 0; k < 6; k++) { if (k) *p++ = ':'; p = hex2(p, det.info.mac[k]); }
  *p = 0;
}

static void fw_text(char *p) {
  if (det.at_ver[0]) {
    p = str_cpy(p, "AT "); p = str_cpy(p, det.at_ver);
    if (det.sdk_ver[0]) { p = str_cpy(p, "  SDK "); p = str_cpy(p, det.sdk_ver); }
  } else str_cpy(p, det.at_tried ? "no answer at 115200" : "not read (module in the loader)");
}

// "AT 1.7.6.0  SDK 3.0.6  (2 MB layout, DIO)"; 0: the bundle is missing
static int new_text(char *p) {
  bun_ent_t e;
  if (bundle_find("version", &e) || e.len > 40) return 0;
  bundle_read(e.off, (uint8_t *) p, e.len);
  p += e.len;
  p = str_cpy(p, det.map == 2 ? "  (1 MB layout, " : "  (2 MB layout, ");
  str_cpy(p, det.info.is_8285 ? "DOUT)" : "DIO)");
  return 1;
}

static const char *FOOT_EXIT = "Ctrl+Alt+Backspace: exit";
static const char *FOOT_AGAIN = "Enter: check again  Ctrl+Alt+Backspace: exit";

void ui_searching(void) {
  draw_frame(0, FOOT_EXIT);
  scr_text(2, 8, "Module", C_TEXT_A, C_NONE);
  scr_pill(10, 8, "RUN ", C_RUN);
  scr_text(17, 8, esp_board() == 2 ? "asking the ROM loader, then the AT firmware"
                                   : "resetting the module: its firmware, then the ROM loader", C_DIM, C_NONE);
}

static void loader_screen(void) {
  int ok = det.map != 0;
  draw_frame(ok ? "Flashing erases the old firmware and its Wi-Fi settings" : 0,
             ok ? "Up/Down: choose  Enter: flash  Ctrl+Alt+Backspace: exit" : FOOT_AGAIN);
  char t[64];
  scr_text(2, 8, "Module", C_TEXT_A, C_NONE);
  if (ok) {
    scr_pill(10, 8, "FOUND", C_PASS);
    scr_text(19, 8, esp_board() == 2 ? "ROM loader answers (TP12 wire ok)" : "ROM loader answers (GPIO0 / RESET lines ok)",
             C_DIM, C_NONE);
  } else {
    scr_pill(10, 8, "FAIL", C_FAIL);
    uint32_t code = (det.info.jedec >> 16) & 0xFF;
    scr_text(17, 8, code && code < 0x14 ? "flash below 1 MB: the module must be replaced"
                                        : "flash size unknown: check again, or replace the module", C_TEXT, C_NONE);
  }
  kv(10, "Module", det.info.is_8285 ? "ESP8285 (flash inside)" : "ESP8266EX", C_TEXT);
  mac_text(t); kv(11, "MAC", t, C_TEXT);
  flash_text(t); kv(12, "Flash", t, ok ? C_TEXT : C_FAIL);
  fw_text(t); kv(13, "Firmware", t, det.at_ver[0] ? C_TEXT : C_DIM);
  if (!ok) kv(14, "New firmware", "-  (AT 1.7.6 needs 1 MB of flash or more)", C_DIM);
  else if (new_text(t)) kv(14, "New firmware", t, C_TEXT);
  else kv(14, "New firmware", "the bundle is not loaded (roms/esp.bin)", C_FAIL);
  int b0 = ok ? (sel == 0 ? C_ACTIVE : C_BUTTON) : C_IDLE, b1 = ok ? (sel == 1 ? C_ACTIVE : C_BUTTON) : C_IDLE;
  int fg = ok ? C_TEXT_A : C_DIM;
  scr_button(2, 17, 40, "Flash: ROM loader, 115200", b0, fg, 1, -2);
  scr_text(44, 17, "about 1 min, our code only", C_DIM, C_NONE);
  scr_button(2, 19, 40, "Flash: esptool stub, 921600", b1, fg, 1, -2);
  scr_text(44, 19, "about 10 s, MD5 check", C_DIM, C_NONE);
  if (note) scr_text(2, 22, note, C_RUN, C_NONE);
}

static void boot_row(int r) {
  char t[64], *p = t;
  p = str_cpy(p, "boot mode:("); p = str_cpy(p, det.boot_txt);
  str_cpy(p, det.boot_mode == 1 ? ")  = UART loader, GPIO0 low" : det.boot_mode == 3 ? ")  = from flash, GPIO0 high" : ")");
  kv(r, "Boot log", t, C_TEXT);
}

static void nowire_screen(void) {
  int ming = esp_board() == 2;
  draw_frame(ming ? "The other cores keep that line high: the module boots as before" : 0, FOOT_AGAIN);
  char t[64];
  scr_text(2, 8, "Module", C_TEXT_A, C_NONE);
  scr_pill(10, 8, "FAIL", C_FAIL);
  scr_text(17, 8, "no ROM loader: the module boots its firmware", C_TEXT, C_NONE);
  int r = 10;
  if (det.boot_mode >= 0) boot_row(r++);
  fw_text(t); kv(r, "Firmware", t, C_TEXT);
  if (ming) {
    scr_text(2, 14, "Mini G has no GPIO0 line to the FPGA. Hotfix: a wire with 330 ohm in it", C_TEXT, C_NONE);
    scr_text(2, 15, "from GPIO0 of the module (U17 pin 18, or R52 pad 1)", C_TEXT, C_NONE);
    scr_text(2, 16, "to TP12 (rev G2, G3) or to pin 7 of U20 (rev G).", C_TEXT, C_NONE);
    scr_text(2, 17, "Pictures: README of the core (github.com/andykarpov).", C_TEXT, C_NONE);
  } else {
    scr_text(2, 14, "GPIO0 was held low at the reset, yet the module booted its", C_TEXT, C_NONE);
    scr_text(2, 15, "firmware: its GPIO0 pin does not follow the line of the board.", C_TEXT, C_NONE);
  }
}

static void none_screen(void) {
  int ming = esp_board() == 2;
  draw_frame(0, FOOT_AGAIN);
  scr_text(2, 8, "Module", C_TEXT_A, C_NONE);
  scr_pill(10, 8, "FAIL", C_FAIL);
  scr_text(17, 8, "no answer: neither the ROM loader nor AT at 115200", C_TEXT, C_NONE);
  int r = 10;
  if (det.boot_mode >= 0) boot_row(r++);
  kv(r, "Firmware", "no answer at 115200", C_DIM);
  if (ming) {
    scr_text(2, 14, "Is the module fitted? Reset ESP of the OSD (Ctrl+Alt+Del)", C_TEXT, C_NONE);
    scr_text(2, 15, "restarts it, then Enter checks again.", C_TEXT, C_NONE);
  } else {
    scr_text(2, 14, "Is the module fitted? It was reset with GPIO0 high and low,", C_TEXT, C_NONE);
    scr_text(2, 15, det.boot_mode >= 0 ? "its ROM printed the boot log, then nothing answered."
                                       : "and not even the boot log of its ROM came at 74880.", C_TEXT, C_NONE);
  }
}

// ---------------------------------------------------------------- flashing: progress and result

static char *kb(char *p, uint32_t bytes) { p = fmt_u(p, (bytes + 512) / 1024); return str_cpy(p, " KB"); }
static char *hex_addr(char *p, uint32_t a) { p = str_cpy(p, "0x"); return fmt_hex(p, a, 5); }

static void flash_progress(const char *part, uint32_t addr, uint32_t done, uint32_t total) {
  char t[64], *p = t;
  p = str_cpy(p, part);
  if (part[0] != 'r') { p = str_cpy(p, " at "); p = hex_addr(p, addr); }
  scr_text_n(18, 10, t, 50, C_TEXT, C_NONE);
  p = kb(t, done); p = str_cpy(p, " of "); p = kb(p, total); p = str_cpy(p, "   ");
  p = fmt_u(p, total ? done * 100 / total : 0); str_cpy(p, " %");
  scr_text_n(18, 11, t, 50, C_TEXT, C_NONE);
  scr_meter(2, 13, 76, total ? (int) ((uint64_t) done * 1000 / total) : 0, C_RUN);
#ifdef HOST
  void host_progress(uint32_t done, uint32_t total);
  host_progress(done, total);
#endif
}

static void flashing_screen(void) {
  draw_frame("Do not switch the board off and do not press keys",
             sel ? "Flashing takes about 10 seconds" : "Flashing takes about a minute");
  scr_text(2, 8, "Module", C_TEXT_A, C_NONE);
  scr_pill(10, 8, "RUN ", C_RUN);
  scr_text(17, 8, sel ? "writing AT 1.7.6 through the esptool stub at 921600" : "writing AT 1.7.6 through the ROM loader at 115200",
           C_DIM, C_NONE);
  kv(10, "Writing", "", C_TEXT);
  kv(11, sel ? "Sent" : "Done", "", C_TEXT);
}

static void result_screen(void) {
  draw_frame(fres.ok ? "The module runs the new firmware; its Wi-Fi settings were cleared" : 0,
             fres.ok && esp_board() == 2 ? "Ctrl+Alt+Backspace: exit (Enter would only find the firmware: no RST line)"
                                         : FOOT_AGAIN);
  char t[64], *p;
  scr_text(2, 8, "Module", C_TEXT_A, C_NONE);
  scr_pill(10, 8, fres.ok ? "DONE" : "FAIL", fres.ok ? C_PASS : C_FAIL);
  scr_text(17, 8, fres.ok ? (fres.md5_checked ? "flashed, MD5 of every part ok, the new firmware answers"
                                               : "flashed, the new firmware answers") : fres.err,
           fres.ok ? C_DIM : C_TEXT, C_NONE);
  int r = 10;
  if (fres.at_ver[0]) {
    p = str_cpy(t, "AT "); p = str_cpy(p, fres.at_ver); p = str_cpy(p, "  SDK "); str_cpy(p, fres.sdk_ver);
    kv(r++, "Firmware", t, fres.ok ? C_PASS : C_TEXT);
  } else if (!fres.part) kv(r++, "Firmware", "no answer at 115200", C_FAIL);
  if (fres.part) {
    p = str_cpy(t, fres.part); p = str_cpy(p, " at "); hex_addr(p, fres.addr);
    kv(r++, "Stopped at", t, C_FAIL);
  }
  if (fres.code) {
    p = str_cpy(t, fres.code == -1 ? "no reply" : fres.code == -2 ? "status " : "short reply");
    if (fres.code == -2) { p = fmt_hex(p, fres.status >> 8, 2); *p++ = ' '; p = fmt_hex(p, fres.status & 0xFF, 2); }
    if (fres.part) { p = str_cpy(p, ", block "); p = fmt_u(p, fres.seq); }
    kv(r++, "ROM answer", t, C_FAIL);
  }
  p = fmt_u(t, (fres.ms + 500) / 1000); str_cpy(p, " s");
  kv(r++, "Writing took", t, C_TEXT);
  mac_text(t); kv(r++, "MAC", t, C_TEXT);
  if (!fres.ok) {
    scr_text(2, 16, fres.part ? "The old firmware is partly overwritten: the module will not start it." 
                              : "Enter checks the module again.", C_TEXT, C_NONE);
    if (fres.part) scr_text(2, 17, "Enter checks the module again, then flash once more.", C_TEXT, C_NONE);
  }
}

#ifdef HOST
int host_flash_ok(void) { return flashed && fres.ok; }
#endif

static void do_flash(void) {
  flashing_screen();
  if (sel) flash_stub(&det, flash_progress, &fres); else flash_rom(&det, flash_progress, &fres);
  esp_reset_req();   // a Reset ESP during the writing is not a new check
  flashed = 1;
  result_screen();
}

void ui_show(void) {
  if (flashed) result_screen();
  else if (det.state == DET_LOADER) loader_screen();
  else if (det.state == DET_NOWIRE) nowire_screen();
  else none_screen();
}

void ui_detect(void) {
  note = 0;
  flashed = 0;
  ui_searching();
  detect_run(&det);
  // the firmware writes the Reset ESP switch 1, then 0 100 ms later: ef_esp flags both edges; the second (or any
  // trigger during the run) would start a run without the boot log of that reset
  esp_reset_req();
  ui_show();
}

void ui_key(int k) {
  int flashable = !flashed && det.state == DET_LOADER && det.map;
  if (flashable && (k == K_UP || k == K_DOWN)) { sel ^= 1; note = 0; ui_show(); }
  else if (k == K_ENTER) {
    if (!flashable) ui_detect();
    else do_flash();
  }
}

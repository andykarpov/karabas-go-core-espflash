// The host build of the ESP Flash program: main.c, scr.c and util.c (later the ESP code) with a fake board: the
// registers of ef_soc as an array, the RPC calls answered here, a clock that steps 1 ms per read of R_MS. A scenario
// runs the program, then writes the state of the screen (cells, palette, gradient, cursor) as tools/frame_model.py
// reads it: host/run.sh makes the frames.
//   host SCENARIO OUT.state
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../app.h"
#include "../mmio.h"
#include "../rpc.h"
#include "../scr.h"
#include "../detect.h"
#include "../esp_hal.h"
#include "../io.h"
#include "rom_model.h"

void app_init(void);
void app_step(void);

static uint32_t regs[0x14000 / 4];
static uint32_t ms, scratch;
int host_board = 2;   // HW_ID: 1 Go, 2 Mini, 3 Mini G

volatile uint32_t *host_reg(uint32_t off) {
  if (off == 0x1c) { ms++; regs[off / 4] = ms; }                    // R_MS: 1 ms per read
  else if (off == 0x40) regs[off / 4] = ms * 1000u;                  // R_US
  if (off >= sizeof(regs)) return &scratch;
  return &regs[off / 4];
}

int rpc_enabled(void) { return 1; }
int rpc_call(uint8_t svc, uint8_t fn, const void *in, uint16_t in_len, void *out, uint16_t out_max,
             uint16_t *out_len, uint32_t timeout_ms) {
  (void) in; (void) in_len; (void) timeout_ms; (void) out_max;
  uint8_t *o = (uint8_t *) out;
  uint16_t n = 0;
  if (svc == RPC_SYS && fn == 0) { memcpy(o, "26121001", 8); o[8] = (uint8_t) host_board; o[9] = 1; o[10] = 15; o[11] = 0; o[12] = 0; n = 13; }
  else if (svc == RPC_CFG && fn == 0) {   // the Ocean theme of the bench
    static const char *v[7] = { "000608", "006a80", "0e2228", "00a0b8", "e0fcff", "ffffff", "5a8088" };
    for (int i = 0; i < 7; i++) { o[n++] = 1; strcpy((char *) o + n, v[i]); n += 7; }
  } else return RPC_UNKNOWN;
  if (out_len) *out_len = n;
  return RPC_OK;
}

static void write_state(const char *path) {
  FILE *f = fopen(path, "w");
  if (!f) { perror(path); exit(1); }
  fprintf(f, "grad %06x %06x\ncursor %08x\n", regs[0x18 / 4], regs[0x20 / 4], regs[0x44 / 4]);
  for (int i = 0; i < 16; i++) fprintf(f, "pal %d %07x\n", i, ((regs[(0x400 + 4 * i) / 4] >> 4) & 0xF000000) | (regs[(0x400 + 4 * i) / 4] & 0xFFFFFF));
  for (int i = 0; i < 80 * 30; i++) fprintf(f, "cell %d %05x\n", i, regs[(0x10000 + 4 * i) / 4] & 0x3FFFF);
  fclose(f);
}

extern det_result_t det;
extern int host_esp_board;
int host_bundle_load(const char *path);

#define GMR_OLD "AT version:1.2.0.0(Jul  1 2016 20:04:45)\r\nSDK version:1.5.4(baaeaebb)\r\ncompile time:Jul  1 2016 20:04:45"
#define GMR_NEW "AT version:1.7.6.0(Jan 24 2022 08:56:02)\r\nSDK version:3.0.6-dev(072755c)\r\ncompile time:Jan 24 2022 08:56:02\r\nBin version(Wroom 02):1.7.6"

static const char *scen, *out_path;
static int snapped;
// the frame of the flashing screen: written once the writing passed 40 %
void host_progress(uint32_t done, uint32_t total) {
  if (!snapped && scen && (!strcmp(scen, "flashing") || !strcmp(scen, "stub_flashing")) && done * 10 >= total * 4) { snapped = 1; write_state(out_path); }
}

static int fails;
#define EXPECT(c) do { if (!(c)) { fprintf(stderr, "host %s: FAIL %s\n", sc, #c); fails++; } } while (0)

int main(int argc, char **argv) {
  if (argc != 3) { fprintf(stderr, "host SCENARIO OUT.state\n"); return 2; }
  const char *sc = argv[1];
  scen = sc; out_path = argv[2];
  if (host_bundle_load("../../roms/esp.bin")) { fprintf(stderr, "host: no roms/esp.bin\n"); return 2; }
  model_cfg_t c = model_cfg_default();
  int board = 1;   // RPC HW_ID: 1 Go, 2 Mini, 3 Mini G
  if (!strcmp(sc, "found_go")) { c.in_loader = 0; c.gmr = GMR_OLD; }
  else if (!strcmp(sc, "found_minig")) { board = 3; c.booted = 1; c.gmr = GMR_NEW; }
  else if (!strcmp(sc, "minig_nowire")) { board = 3; c.booted = 1; c.in_loader = 0; c.no_gpio0 = 1; c.gmr = GMR_NEW; }
  else if (!strcmp(sc, "no_module")) { board = 2; c.dead = 1; }
  else if (!strcmp(sc, "at_silent")) { c.in_loader = 0; c.gmr = 0; }
  else if (!strcmp(sc, "flash_512k")) { board = 2; c.in_loader = 0; c.gmr = GMR_OLD; c.jedec = 0x1340C8; }
  else if (!strcmp(sc, "flash_unknown")) { board = 2; c.in_loader = 0; c.gmr = GMR_OLD; c.jedec = 0xFFFFFF; }
  else if (!strcmp(sc, "searching") || !strcmp(sc, "down_stub")) { c.in_loader = 0; c.gmr = GMR_OLD; }
  else if (!strcmp(sc, "nowire_go")) { c.in_loader = 0; c.no_gpio0 = 1; c.gmr = GMR_OLD; }
  else if (!strcmp(sc, "flashing") || !strcmp(sc, "flash_done")) { board = 2; c.in_loader = 0; c.gmr = GMR_OLD; c.gmr_new = GMR_NEW; c.jedec = 0x1440D8; }
  else if (!strcmp(sc, "stub_flashing") || !strcmp(sc, "stub_done")) { board = 2; c.in_loader = 0; c.gmr = GMR_OLD; c.gmr_new = GMR_NEW; c.jedec = 0x1440D8; }
  else if (!strcmp(sc, "stub_md5")) { board = 2; c.in_loader = 0; c.gmr = GMR_OLD; c.jedec = 0x1440D8; c.md5_wrong = 1; }
  else if (!strcmp(sc, "flash_cut")) { board = 2; c.in_loader = 0; c.gmr = GMR_OLD; c.jedec = 0x1440D8; c.die_after = 120; }
  else if (!strcmp(sc, "flash_oldver")) { board = 2; c.in_loader = 0; c.gmr = GMR_OLD; c.jedec = 0x1440D8; }
  else if (!strcmp(sc, "esp8285")) { board = 2; c.in_loader = 0; c.gmr = GMR_NEW; c.jedec = 0x1440C8; c.efuse[0] |= 1u << 4; }
  else { fprintf(stderr, "unknown scenario %s\n", sc); return 2; }
  host_board = board;
  host_esp_board = board - 1;
  model_init(&c);
  if (board == 3) esp_baud(ESP_T74880);   // the reset value of ef_esp on the Mini G
  app_init();
  for (int i = 0; i < 10; i++) app_step();
  if (!strcmp(sc, "found_go")) {
    EXPECT(det.state == DET_LOADER); EXPECT(!strcmp(det.at_ver, "1.2.0.0")); EXPECT(!strcmp(det.sdk_ver, "1.5.4"));
    EXPECT(det.boot_mode == 1); EXPECT(det.map == 5); EXPECT(det.info.flash_mb == 4);
  } else if (!strcmp(sc, "found_minig")) {
    EXPECT(det.state == DET_LOADER); EXPECT(!det.at_tried && !det.at_ver[0]); EXPECT(det.boot_mode == 1); EXPECT(det.map == 5);
  } else if (!strcmp(sc, "minig_nowire")) {
    EXPECT(det.state == DET_NOWIRE); EXPECT(!strcmp(det.at_ver, "1.7.6.0")); EXPECT(!strcmp(det.sdk_ver, "3.0.6")); EXPECT(det.boot_mode == 3); EXPECT(!strcmp(det.boot_txt, "3,6"));
  } else if (!strcmp(sc, "no_module")) {
    EXPECT(det.state == DET_NONE); EXPECT(det.boot_mode == -1); EXPECT(!det.at_ver[0]);
  } else if (!strcmp(sc, "at_silent")) {
    EXPECT(det.state == DET_LOADER); EXPECT(det.at_tried && !det.at_ver[0]); EXPECT(det.boot_mode == 1); EXPECT(det.map == 5);
  } else if (!strcmp(sc, "flash_512k")) {
    EXPECT(det.state == DET_LOADER); EXPECT(det.info.flash_mb == 0); EXPECT(det.map == 0);
  } else if (!strcmp(sc, "flash_unknown")) {
    EXPECT(det.state == DET_LOADER); EXPECT(det.map == 0);
  } else if (!strcmp(sc, "esp8285")) {
    EXPECT(det.state == DET_LOADER); EXPECT(det.info.is_8285); EXPECT(det.info.flash_mb == 1); EXPECT(det.map == 2);
  }
  if (!strcmp(sc, "searching")) ui_searching();
  
  if (!strcmp(sc, "down_stub")) ui_key(K_DOWN);
  if (!strcmp(sc, "nowire_go")) { EXPECT(det.state == DET_NOWIRE); EXPECT(det.boot_mode == 3); }
  if (!strncmp(sc, "stub_", 5)) ui_key(K_DOWN);
  if ((!strncmp(sc, "flash", 5) && strcmp(sc, "flash_512k") && strcmp(sc, "flash_unknown")) || !strncmp(sc, "stub_", 5)) ui_key(K_ENTER);
  extern int host_flash_ok(void);
  if (!strcmp(sc, "flash_done") || !strcmp(sc, "stub_done")) EXPECT(host_flash_ok() == 1);
  if (!strcmp(sc, "stub_md5")) EXPECT(host_flash_ok() == 0);
  if (!strcmp(sc, "flash_cut") || !strcmp(sc, "flash_oldver")) EXPECT(host_flash_ok() == 0);
  if (!strcmp(sc, "flashing") || !strcmp(sc, "stub_flashing")) { EXPECT(snapped); return fails ? 1 : 0; }
  write_state(argv[2]);
  return fails ? 1 : 0;
}

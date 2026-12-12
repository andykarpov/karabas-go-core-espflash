// test_flash: way A (flash.c) against the ROM model: the flash holds the bundle parts at the addresses of the layout,
// the boot header patched, the new firmware answers. host/test.sh, seconds.
#include <stdio.h>
#include <string.h>
#include "../bundle.h"
#include "../detect.h"
#include "../flash.h"
#include "rom_model.h"

int host_bundle_load(const char *path);
extern int host_esp_board;
static int fails, passed;
#define CHECK(c) do { if (!(c)) { printf("  %s:%d: %s\n", __func__, __LINE__, #c); return 1; } } while (0)

static const char *OLD = "AT version:1.7.4.0(May 11 2020 19:13:04)\r\nSDK version:3.0.5(b29dcd3)";
static const char *NEW = "AT version:1.7.6.0(Jun 17 2024 07:38:00)\r\nSDK version:3.0.6-dev(072755c)\r\n"
                         "compile time:Jun 17 2024 07:38:00";

static int calls;
static void cb(const char *part, uint32_t addr, uint32_t done, uint32_t total) {
  (void) part; (void) addr;
  if (done <= total) calls++;
}

static int part_at(const char *name, uint32_t addr, int patch, uint8_t b2, uint8_t b3) {
  bun_ent_t e;
  static uint8_t want[1 << 20];
  if (bundle_find(name, &e)) return 0;
  bundle_read(e.off, want, (e.len + 3) & ~3u);
  if (patch) { want[2] = b2; want[3] = b3; }
  const uint8_t *f = model_flash() + addr;
  if (memcmp(f, want, e.len)) { printf("    %s @%x differs\n", name, addr); return 0; }
  uint32_t end = (e.len + 0x3FF) & ~0x3FFu;
  for (uint32_t i = e.len; i < end; i++) if (f[i] != 0xFF) { printf("    %s pad\n", name); return 0; }
  return 1;
}

static int way;   // 0: flash_rom, 1: flash_stub
static int run(model_cfg_t c, int board, det_result_t *d, flash_result_t *r) {
  host_esp_board = board;
  model_init(&c);
  detect_run(d);
  if (d->state != DET_LOADER) return -1;
  calls = 0;
  if (way) flash_stub(d, cb, r); else flash_rom(d, cb, r);
  return 0;
}

static int mini_1mb(void);
static int go_4mb_8285(void);
static int minig_wire(void);

static int stub_loaded(void) {   // the stub text / data of the bundle in the RAM of the model
  bun_ent_t t, dd;
  static uint8_t b[16384];
  if (bundle_find("stub_text", &t) || bundle_find("stub_data", &dd)) return 0;
  bundle_read(t.off, b, (t.len + 3) & ~3u);
  if (memcmp(model_iram() + 0xD000, b, t.len)) return 0;
  bundle_read(dd.off, b, (dd.len + 3) & ~3u);
  return !memcmp(model_dram() + (0x3FFFACA8u - 0x3FFE8000u), b, dd.len);
}

static int stub_mini_1mb(void) { way = 1; int r = mini_1mb(); way = 0; if (r) return r;
  CHECK(stub_loaded()); return 0; }
static int stub_go_4mb_8285(void) { way = 1; int r = go_4mb_8285(); way = 0; return r; }
static int stub_minig_wire(void) { way = 1; int r = minig_wire(); way = 0; if (r) return r;
  CHECK(!model_stub() && !model_fast()); return 0; }   // RUN_USER_CODE: the firmware runs at 115200

static int stub_md5_wrong(void) {
  model_cfg_t c = model_cfg_default();
  c.jedec = 0x1440D8; c.in_loader = 0; c.gmr = OLD; c.gmr_new = NEW; c.md5_wrong = 1;
  det_result_t d; flash_result_t r;
  way = 1; int rc = run(c, 1, &d, &r); way = 0;
  CHECK(rc == 0 && !r.ok && r.err && r.part && r.addr == 0 && r.md5_checked == 0);
  return 0;
}

static int stub_minig_cut(void) {   // a failed write on the Mini G: the stub back at 115200, Enter finds it
  model_cfg_t c = model_cfg_default();
  c.booted = 1; c.in_loader = 1; c.gmr = OLD; c.gmr_new = NEW; c.md5_wrong = 1;
  det_result_t d; flash_result_t r;
  way = 1; int rc = run(c, 2, &d, &r); way = 0;
  CHECK(rc == 0 && !r.ok && model_stub() && !model_fast());
  detect_run(&d);
  CHECK(d.state == DET_LOADER && d.map == 5);
  return 0;
}

static int mini_1mb(void) {
  model_cfg_t c = model_cfg_default();
  c.jedec = 0x1440D8; c.in_loader = 0; c.gmr = OLD; c.gmr_new = NEW;
  det_result_t d; flash_result_t r;
  CHECK(run(c, 1, &d, &r) == 0);
  CHECK(d.map == 2 && !strcmp(d.at_ver, "1.7.4.0"));
  if (r.err) printf("    err %s\n", r.err);
  CHECK(r.ok && !r.err && (!way || r.md5_checked == 6) && !strcmp(r.at_ver, "1.7.6.0") && !strcmp(r.sdk_ver, "3.0.6"));
  CHECK(model_flash_errors() == 0 && calls > 10);
  CHECK(part_at("boot", 0, 1, 2, 0x20));
  CHECK(part_at("user1_1024", 0x1000, 0, 0, 0));
  CHECK(part_at("blank", 0x7E000, 0, 0, 0) && part_at("blank", 0xFB000, 0, 0, 0) && part_at("blank", 0xFE000, 0, 0, 0));
  CHECK(part_at("init_data", 0xFC000, 0, 0, 0));
  return 0;
}

static int go_4mb_8285(void) {
  model_cfg_t c = model_cfg_default();
  c.in_loader = 0; c.gmr = OLD; c.gmr_new = NEW; c.efuse[0] |= 1u << 4;   // ESP8285: DOUT
  det_result_t d; flash_result_t r;
  CHECK(run(c, 0, &d, &r) == 0);
  CHECK(d.map == 5 && d.info.is_8285);
  CHECK(r.ok && model_flash_errors() == 0);
  CHECK(part_at("boot", 0, 1, 3, 0x50));
  CHECK(part_at("user1_2048", 0x1000, 0, 0, 0));
  CHECK(part_at("blank", 0xFE000, 0, 0, 0) && part_at("blank", 0x1FB000, 0, 0, 0) && part_at("blank", 0x1FE000, 0, 0, 0));
  CHECK(part_at("init_data", 0x1FC000, 0, 0, 0));
  return 0;
}

static int minig_wire(void) {
  model_cfg_t c = model_cfg_default();
  c.booted = 1; c.in_loader = 1; c.gmr = OLD; c.gmr_new = NEW;   // TP12 wire: the loader at the core load
  det_result_t d; flash_result_t r;
  CHECK(run(c, 2, &d, &r) == 0);
  CHECK(r.ok && model_flash_errors() == 0);   // started by FLASH_END(1), no RST line
  return 0;
}

static int block_retry(void) {
  model_cfg_t c = model_cfg_default();
  c.jedec = 0x1440D8; c.in_loader = 0; c.gmr = OLD; c.gmr_new = NEW; c.bad_block = 5;
  det_result_t d; flash_result_t r;
  CHECK(run(c, 1, &d, &r) == 0);
  CHECK(r.ok && model_flash_errors() == 0);
  return 0;
}

static int silent_after(void) {
  model_cfg_t c = model_cfg_default();
  c.jedec = 0x1440D8; c.in_loader = 0; c.gmr = OLD; c.gmr_new = 0;   // gmr_new 0: as before = old version
  det_result_t d; flash_result_t r;
  CHECK(run(c, 1, &d, &r) == 0);
  CHECK(!r.ok && r.err && r.part == 0 && !strcmp(r.at_ver, "1.7.4.0"));
  return 0;
}

int main(int argc, char **argv) {
  if (argc < 2 || host_bundle_load(argv[1])) { printf("usage: test_flash esp.bin\n"); return 2; }
  struct { const char *n; int (*f)(void); } t[] = {
    { "mini_1mb", mini_1mb }, { "go_4mb_8285", go_4mb_8285 }, { "minig_wire", minig_wire },
    { "block_retry", block_retry }, { "silent_after", silent_after },
    { "stub_mini_1mb", stub_mini_1mb }, { "stub_go_4mb_8285", stub_go_4mb_8285 }, { "stub_minig_wire", stub_minig_wire },
    { "stub_md5_wrong", stub_md5_wrong }, { "stub_minig_cut", stub_minig_cut },
  };
  for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
    int r = t[i].f();
    printf("%s %s\n", r ? "FAIL" : "ok  ", t[i].n);
    if (r) fails++; else passed++;
  }
  printf("test_flash: %d passed, %d failed\n", passed, fails);
  return fails != 0;
}

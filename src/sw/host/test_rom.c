// test_rom: slip.c and esp_rom.c against the model of the ROM loader (rom_model.c). host/test.sh, seconds.
#include <stdio.h>
#include <string.h>
#include "../esp_hal.h"
#include "../esp_rom.h"
#include "../io.h"
#include "../slip.h"
#include "rom_model.h"

static int fails, passed;
#define CHECK(c) do { if (!(c)) { printf("  %s:%d: %s\n", __func__, __LINE__, #c); return 1; } } while (0)

static void start(model_cfg_t c) { model_init(&c); esp_baud(ESP_T115200); }

static int slip_roundtrip(void) {
  uint8_t in[] = { 0x01, 0xC0, 0x02, 0xDB, 0xC0, 0xDB, 0x03 }, out[32];
  int n = slip_encode(in, sizeof in, out);
  static const uint8_t want[] = { 0xC0, 0x01, 0xDB, 0xDC, 0x02, 0xDB, 0xDD, 0xDB, 0xDC, 0xDB, 0xDD, 0x03, 0xC0 };
  CHECK(n == (int) sizeof want && !memcmp(out, want, n));
  slip_rx_t r;
  slip_rx_init(&r);
  int got = 0;
  for (int i = 0; i < n; i++) got += slip_feed(&r, out[i]);
  CHECK(got == 1 && r.n == (int) sizeof in && !memcmp(r.buf, in, sizeof in));
  // noise before, two frames back to back: both caught, the noise frame stays apart
  uint8_t s[] = { 0x41, 0x42, 0xC0, 0x11, 0xC0, 0xC0, 0x22, 0x33, 0xC0 };
  slip_rx_init(&r);
  int k = 0;
  for (unsigned i = 0; i < sizeof s; i++)
    if (slip_feed(&r, s[i])) { k++; CHECK(k == 1 ? (r.n == 1 && r.buf[0] == 0x11) : (r.n == 2 && r.buf[1] == 0x33)); }
  CHECK(k == 2);
  return 0;
}

static int sync_ok(void) {
  start(model_cfg_default());
  CHECK(rom_sync(100) == 0);
  return 0;
}

static int sync_extra_replies(void) {
  start(model_cfg_default());
  CHECK(rom_sync(100) == 0);
  uint32_t v = 0;
  CHECK(rom_read_reg(0x40001000u, &v) == 0 && v == ROM_MAGIC);   // the 7 extra SYNC replies did not confuse it
  CHECK(model_out() == -1);
  return 0;
}

static int garbage_before_frame(void) {
  model_cfg_t c = model_cfg_default();
  c.garbage = 300;
  start(c);
  CHECK(rom_sync(100) == 0);
  // a reset into the loader: the boot log at 74880 read at 115200 is noise too
  c.garbage = 0;
  start(c);
  esp_gpio0(1); esp_rst(1); esp_rst(0);
  CHECK(rom_sync(100) == 0);
  return 0;
}

static int read_magic(void) {
  start(model_cfg_default());
  CHECK(rom_sync(100) == 0);
  uint32_t v;
  CHECK(rom_read_reg(0x40001000u, &v) == 0 && v == 0xFFF0C101u);
  return 0;
}

static int flash_id_4mb(void) {
  start(model_cfg_default());
  CHECK(rom_sync(100) == 0);
  esp_info_t i;
  CHECK(rom_chip(&i) == 0);
  CHECK(i.jedec == 0x1640EF && i.flash_mb == 4 && i.magic == ROM_MAGIC && !i.is_8285);
  return 0;
}

static int flash_512k(void) {
  model_cfg_t c = model_cfg_default();
  c.jedec = 0x1340C8;
  start(c);
  CHECK(rom_sync(100) == 0);
  esp_info_t i;
  CHECK(rom_chip(&i) == 0 && i.jedec == 0x1340C8 && i.flash_mb == 0);
  return 0;
}

static int flash_unknown(void) {
  model_cfg_t c = model_cfg_default();
  c.jedec = 0xFFFFFF;
  start(c);
  CHECK(rom_sync(100) == 0);
  esp_info_t i;
  CHECK(rom_chip(&i) == 0 && i.jedec == 0xFFFFFF && i.flash_mb == 0);
  return 0;
}

static int mac_espressif_oui(void) {
  start(model_cfg_default());
  CHECK(rom_sync(100) == 0);
  esp_info_t i;
  CHECK(rom_chip(&i) == 0);
  static const uint8_t want[6] = { 0x18, 0xFE, 0x34, 0x12, 0x34, 0x56 };
  CHECK(i.mac_ok && !memcmp(i.mac, want, 6));
  return 0;
}

static int esp8285(void) {
  model_cfg_t c = model_cfg_default();
  c.efuse[0] |= 1u << 4;
  start(c);
  CHECK(rom_sync(100) == 0);
  esp_info_t i;
  CHECK(rom_chip(&i) == 0 && i.is_8285);
  c = model_cfg_default();
  c.efuse[2] |= 1u << 16;   // efuse bit 80
  start(c);
  CHECK(rom_sync(100) == 0 && rom_chip(&i) == 0 && i.is_8285);
  return 0;
}

static int no_module(void) {
  model_cfg_t c = model_cfg_default();
  c.dead = 1;
  start(c);
  CHECK(rom_sync(100) == ROM_ETIMEOUT);
  return 0;
}

int main(void) {
  struct { const char *name; int (*f)(void); } t[] = {
    { "slip_roundtrip", slip_roundtrip }, { "sync_ok", sync_ok }, { "sync_extra_replies", sync_extra_replies },
    { "garbage_before_frame", garbage_before_frame }, { "read_magic", read_magic }, { "flash_id_4mb", flash_id_4mb },
    { "flash_512k", flash_512k }, { "flash_unknown", flash_unknown }, { "mac_espressif_oui", mac_espressif_oui },
    { "esp8285", esp8285 }, { "no_module", no_module },
  };
  for (unsigned k = 0; k < sizeof t / sizeof t[0]; k++) {
    if (t[k].f()) { printf("test_rom: FAIL %s\n", t[k].name); fails++; }
    else passed++;
  }
  if (fails) { printf("test_rom: %d failed, %d passed\n", fails, passed); return 1; }
  printf("test_rom: %d passed\n", passed);
  return 0;
}

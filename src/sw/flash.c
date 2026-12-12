#include "flash.h"
#include "at.h"
#include "bundle.h"
#include "esp_hal.h"
#include "esp_rom.h"
#include "io.h"

typedef struct { const char *name; uint32_t addr; } part_t;

// docs/IMAGE.md: the layouts of AT 1.7.6, by address as esptool writes: the ROM may erase more than asked (up to
// the next sectors), which then only hits parts not written yet
static const part_t map2[] = { { "boot", 0x00000 }, { "user1_1024", 0x01000 }, { "blank", 0x7E000 },
                               { "blank", 0xFB000 }, { "init_data", 0xFC000 }, { "blank", 0xFE000 } };
static const part_t map5[] = { { "boot", 0x00000 }, { "user1_2048", 0x01000 }, { "blank", 0xFE000 },
                               { "blank", 0x1FB000 }, { "init_data", 0x1FC000 }, { "blank", 0x1FE000 } };
#define NPARTS 6

static const char *part_title(const char *name) {
  if (name[0] == 'u') return "firmware";
  if (name[0] == 'b' && name[1] == 'l') return "clear settings";
  if (name[0] == 'i') return "RF init data";
  return "boot loader";
}

static int enter_loader(void) {
  esp_baud(ESP_T115200);
  if (esp_board() != 2) {
    // Go / Mini: GPIO0 low, a reset of our own
    esp_gpio0(1);
    esp_flush_rx();
    esp_rst(1); esp_wait_us(50000); esp_rst(0);
    esp_wait_us(100000);
  }
  esp_flush_rx();
  for (int a = 0; a < 7; a++)
    if (rom_sync(100) == 0) return 0;
  return -1;
}

static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

void flash_rom(const det_result_t *d, flash_cb_t cb, flash_result_t *res) {
  res->ok = 0; res->err = 0; res->part = 0; res->addr = 0; res->at_ver[0] = res->sdk_ver[0] = 0; res->ms = 0;
  res->code = 0; res->status = 0; res->seq = 0;
  const part_t *parts = d->map == 2 ? map2 : d->map == 5 ? map5 : 0;
  if (!parts) { res->err = "no layout for this flash"; return; }
  bun_ent_t e[NPARTS];
  uint32_t total = 0;
  for (int k = 0; k < NPARTS; k++) {
    if (bundle_find(parts[k].name, &e[k])) { res->err = "the bundle is not loaded (roms/esp.bin)"; return; }
    total += (e[k].len + ROM_BLOCK - 1) / ROM_BLOCK * ROM_BLOCK;
  }
  uint32_t t0 = esp_us();
  if (enter_loader()) { res->err = "the ROM loader does not answer"; return; }
  uint32_t done = 0;
  static uint8_t blk[ROM_BLOCK];
  for (int k = 0; k < NPARTS; k++) {
    res->part = part_title(parts[k].name); res->addr = parts[k].addr;
    if (cb) cb(res->part, parts[k].addr, done, total);
    int rc;
    if ((rc = rom_flash_begin(parts[k].addr, e[k].len))) {
      res->err = "erase failed (FLASH_BEGIN)"; res->code = rc; res->status = rom_last_status(); goto out;
    }
    uint32_t n = (e[k].len + ROM_BLOCK - 1) / ROM_BLOCK;
    for (uint32_t s = 0; s < n; s++) {
      uint32_t left = e[k].len - s * ROM_BLOCK, take = left < ROM_BLOCK ? left : ROM_BLOCK;
      bundle_read(e[k].off + s * ROM_BLOCK, blk, (take + 3) & ~3u);
      for (uint32_t i = take; i < ROM_BLOCK; i++) blk[i] = 0xFF;
      if (parts[k].addr == 0 && s == 0) {
        // the header of the boot image: the flash mode and size (esptool does the same at address 0)
        blk[2] = d->info.is_8285 ? 3 : 2;          // DOUT / DIO
        blk[3] = (uint8_t) (d->map << 4);          // the size code of the layout, 40 MHz
      }
      if ((rc = rom_flash_block(blk, s))) {
        res->err = "a block was not taken (FLASH_DATA)"; res->code = rc; res->status = rom_last_status(); res->seq = s;
        goto out;
      }
      done += ROM_BLOCK;
      if (cb && (s & 7) == 7) cb(res->part, parts[k].addr, done, total);
    }
  }
  res->part = 0;
  if (cb) cb("restart", 0, total, total);
out:
  res->ms = (esp_us() - t0) / 1000;
  // start the firmware: Go / Mini by a reset with GPIO0 high, Mini G (no RST line) by FLASH_END of the loader;
  // after a failed write the Mini G module stays in the loader (only there Enter can reach it again)
  if (esp_board() == 2) {
    if (res->err) return;
    esp_gpio0(0);
    rom_run_user();
  } else {
    esp_gpio0(0);
    esp_rst(1); esp_wait_us(50000); esp_rst(0);
    if (res->err) return;
  }
  esp_flush_rx();
  // the first start calibrates the RF (blank RF_CAL): "ready" takes longer than usual
  at_gmr(res->at_ver, res->sdk_ver, sizeof res->at_ver, 6000, 2000);
  if (!res->at_ver[0]) { res->err = "the new firmware does not answer AT+GMR"; return; }
  char want[40], got[64], *p = got;
  bun_ent_t v;
  if (bundle_find("version", &v) || v.len > 36) return;
  bundle_read(v.off, (uint8_t *) want, (v.len + 3) & ~3u);
  want[v.len] = 0;
  const char *s;
  *p++ = 'A'; *p++ = 'T'; *p++ = ' ';
  for (s = res->at_ver; *s; ) *p++ = *s++;
  *p++ = ' '; *p++ = ' '; *p++ = 'S'; *p++ = 'D'; *p++ = 'K'; *p++ = ' ';
  for (s = res->sdk_ver; *s; ) *p++ = *s++;
  *p = 0;
  res->ok = same(want, got);
  if (!res->ok) res->err = "the module answers with another version";
}

#include "flash.h"
#include "at.h"
#include "bundle.h"
#include "esp_hal.h"
#include "esp_rom.h"
#include "io.h"
#include "md5.h"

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

static void res_init(flash_result_t *res) {
  res->ok = 0; res->err = 0; res->part = 0; res->addr = 0; res->at_ver[0] = res->sdk_ver[0] = 0; res->ms = 0;
  res->code = 0; res->status = 0; res->seq = 0; res->md5_checked = 0;
}

static void fail(flash_result_t *res, const char *err, int code, uint32_t seq) {
  res->err = err; res->code = code; res->status = rom_last_status(); res->seq = seq;
}

// the parts of the layout and their sizes; 0 ok
static const part_t *layout(const det_result_t *d, bun_ent_t *e, flash_result_t *res) {
  const part_t *parts = d->map == 2 ? map2 : d->map == 5 ? map5 : 0;
  if (!parts) { res->err = "no layout for this flash"; return 0; }
  for (int k = 0; k < NPARTS; k++)
    if (bundle_find(parts[k].name, &e[k])) { res->err = "the bundle is not loaded (roms/esp.bin)"; return 0; }
  return parts;
}

// the boot image block s with its header patched: the flash mode and size (esptool does the same at address 0)
static void boot_block(const det_result_t *d, const bun_ent_t *e, uint32_t s, uint8_t *blk) {
  uint32_t left = e->len - s * ROM_BLOCK, take = left < ROM_BLOCK ? left : ROM_BLOCK;
  bundle_read(e->off + s * ROM_BLOCK, blk, (take + 3) & ~3u);
  for (uint32_t i = take; i < ROM_BLOCK; i++) blk[i] = 0xFF;
  if (s == 0) {
    blk[2] = d->info.is_8285 ? 3 : 2;          // DOUT / DIO
    blk[3] = (uint8_t) (d->map << 4);          // the size code of the layout, 40 MHz
  }
}

// start the new firmware and ask its version: Go / Mini by a reset with GPIO0 high, Mini G (no RST line) by the
// loader (FLASH_END) or the stub (RUN_USER_CODE); after a failed write the Mini G module stays in the loader / stub
// at 115200 (only there Enter can reach it again)
static void finish(int stub, flash_result_t *res) {
  if (esp_board() == 2) {
    if (res->err) {
      if (stub) { stub_baud(115200, 921600); esp_baud(ESP_T115200); }
      return;
    }
    esp_gpio0(0);
    if (stub) stub_run_user(); else rom_run_user();
    esp_baud(ESP_T115200);
  } else {
    esp_gpio0(0);
    esp_rst(1); esp_wait_us(50000); esp_rst(0);
    esp_baud(ESP_T115200);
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

static uint8_t blk[ROM_BLOCK];

void flash_rom(const det_result_t *d, flash_cb_t cb, flash_result_t *res) {
  res_init(res);
  bun_ent_t e[NPARTS];
  const part_t *parts = layout(d, e, res);
  if (!parts) return;
  uint32_t total = 0;
  for (int k = 0; k < NPARTS; k++) total += (e[k].len + ROM_BLOCK - 1) / ROM_BLOCK * ROM_BLOCK;
  uint32_t t0 = esp_us();
  if (enter_loader()) { res->err = "the ROM loader does not answer"; return; }
  uint32_t done = 0;
  int rc;
  for (int k = 0; k < NPARTS; k++) {
    res->part = part_title(parts[k].name); res->addr = parts[k].addr;
    if (cb) cb(res->part, parts[k].addr, done, total);
    if ((rc = rom_flash_begin(parts[k].addr, e[k].len))) { fail(res, "erase failed (FLASH_BEGIN)", rc, 0); goto out; }
    uint32_t n = (e[k].len + ROM_BLOCK - 1) / ROM_BLOCK;
    for (uint32_t s = 0; s < n; s++) {
      if (parts[k].addr == 0) boot_block(d, &e[k], s, blk);
      else {
        uint32_t left = e[k].len - s * ROM_BLOCK, take = left < ROM_BLOCK ? left : ROM_BLOCK;
        bundle_read(e[k].off + s * ROM_BLOCK, blk, (take + 3) & ~3u);
        for (uint32_t i = take; i < ROM_BLOCK; i++) blk[i] = 0xFF;
      }
      if ((rc = rom_flash_block(blk, s))) { fail(res, "a block was not taken (FLASH_DATA)", rc, s); goto out; }
      done += ROM_BLOCK;
      if (cb && (s & 7) == 7) cb(res->part, parts[k].addr, done, total);
    }
  }
  res->part = 0;
  if (cb) cb("restart", 0, total, total);
out:
  res->ms = (esp_us() - t0) / 1000;
  finish(0, res);
}

// the stub of the bundle into the RAM of the module through the ROM; 0 ok
static int load_stub(void) {
  bun_ent_t m, t, dd;
  if (bundle_find("stub_meta", &m) || bundle_find("stub_text", &t) || bundle_find("stub_data", &dd)) return -10;
  uint32_t entry = bundle_word(m.off), addr[2] = { bundle_word(m.off + 4), bundle_word(m.off + 8) };
  const bun_ent_t *seg[2] = { &t, &dd };
  int rc;
  for (int k = 0; k < 2; k++) {
    uint32_t n = (seg[k]->len + ROM_BLOCK - 1) / ROM_BLOCK;
    if ((rc = rom_mem_begin(addr[k], seg[k]->len, n))) return rc;
    for (uint32_t s = 0; s < n; s++) {
      uint32_t left = seg[k]->len - s * ROM_BLOCK, take = left < ROM_BLOCK ? left : ROM_BLOCK;
      bundle_read(seg[k]->off + s * ROM_BLOCK, blk, (take + 3) & ~3u);
      if ((rc = rom_mem_block(blk, take, s))) return rc;
    }
  }
  if ((rc = rom_mem_end(entry))) return rc;
  return rom_wait_ohai(1000);
}

static int same16(const uint8_t *a, const uint8_t *b) { for (int i = 0; i < 16; i++) if (a[i] != b[i]) return 0; return 1; }

void flash_stub(const det_result_t *d, flash_cb_t cb, flash_result_t *res) {
  res_init(res);
  bun_ent_t e[NPARTS];
  const part_t *parts = layout(d, e, res);
  if (!parts) return;
  uint32_t total = 0;   // the bytes over the wire: the boot image as it is, the rest deflated
  for (int k = 0; k < NPARTS; k++) total += parts[k].addr == 0 ? e[k].len : e[k].zlen;
  uint32_t t0 = esp_us();
  int rc, stub = 0;
  if (enter_loader()) { res->err = "the ROM loader does not answer"; return; }
  if ((rc = load_stub())) { fail(res, "the stub did not start", rc, 0); goto out; }
  stub = 1;
  if ((rc = stub_baud(921600, 115200))) { fail(res, "the stub did not take 921600", rc, 0); goto out; }
  esp_baud(ESP_T921600);
  esp_wait_us(50000);
  esp_flush_rx();
  uint32_t magic;
  if ((rc = rom_read_reg(0x40001000u, &magic)) || magic != ROM_MAGIC) {
    fail(res, "no answer at 921600", rc ? rc : ROM_EFRAME, 0); goto out;
  }
  uint32_t done = 0;
  for (int k = 0; k < NPARTS; k++) {
    res->part = part_title(parts[k].name); res->addr = parts[k].addr;
    if (cb) cb(res->part, parts[k].addr, done, total);
    uint8_t want[16], got[16];
    if (parts[k].addr == 0) {
      // the boot image: its header patched, so plain blocks and our own MD5
      md5_t m;
      md5_init(&m);
      if ((rc = stub_flash_begin(0, e[k].len))) { fail(res, "erase failed (FLASH_BEGIN)", rc, 0); goto out; }
      uint32_t n = (e[k].len + ROM_BLOCK - 1) / ROM_BLOCK;
      for (uint32_t s = 0; s < n; s++) {
        boot_block(d, &e[k], s, blk);
        uint32_t left = e[k].len - s * ROM_BLOCK;
        md5_add(&m, blk, left < ROM_BLOCK ? left : ROM_BLOCK);
        if ((rc = rom_flash_block(blk, s))) { fail(res, "a block was not taken (FLASH_DATA)", rc, s); goto out; }
      }
      md5_done(&m, want);
      done += e[k].len;
    } else {
      if ((rc = stub_defl_begin(parts[k].addr, e[k].len, e[k].zlen))) { fail(res, "erase failed (FLASH_DEFL_BEGIN)", rc, 0); goto out; }
      uint32_t n = (e[k].zlen + ROM_BLOCK - 1) / ROM_BLOCK;
      for (uint32_t s = 0; s < n; s++) {
        uint32_t left = e[k].zlen - s * ROM_BLOCK, take = left < ROM_BLOCK ? left : ROM_BLOCK;
        bundle_read(e[k].zoff + s * ROM_BLOCK, blk, (take + 3) & ~3u);
        if ((rc = stub_defl_block(blk, take, s))) { fail(res, "a block was not taken (FLASH_DEFL_DATA)", rc, s); goto out; }
        done += take;
        if (cb && (s & 7) == 7) cb(res->part, parts[k].addr, done, total);
      }
      for (int i = 0; i < 16; i++) want[i] = e[k].md5[i];
    }
    if ((rc = stub_md5(parts[k].addr, e[k].len, got))) { fail(res, "no MD5 from the stub", rc, 0); goto out; }
    if (!same16(want, got)) { fail(res, "MD5 differs: the flash holds other data", 0, 0); goto out; }
    res->md5_checked++;
  }
  res->part = 0;
  if (cb) cb("restart", 0, total, total);
out:
  res->ms = (esp_us() - t0) / 1000;
  finish(stub, res);
}

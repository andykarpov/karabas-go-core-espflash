#include "rom_model.h"
#include "../esp_hal.h"
#include "../io.h"
#include "../slip.h"
#include <string.h>
#include <zlib.h>
#include "../md5.h"

static model_cfg_t cfg;
static slip_rx_t rx;
static uint16_t outq[1 << 16];   // byte | 0x100: sent at 74880 (the boot log), | 0x200: at 921600 (the stub)
static unsigned oh, ot;   // head (next out), tail
static uint32_t spi[0x20];   // the SPI registers 0x60000200 .. 0x6000027C
static int ncmd;
static uint32_t baud = ESP_T115200;
static int g0_low = 1, rst_low;
static int fast;   // the module's uart runs at 921600 (the stub after CHANGE_BAUDRATE)
static uint8_t mflash[4 << 20], erased[(4 << 20) / 4096];
static uint32_t fb_off, fb_blocks, fb_seq;
static int ferr, fwritten, bad_left;
static uint8_t iram[0x10000], dram[0x18000];   // 0x40100000.., 0x3FFE8000..
static uint32_t mem_addr, mem_left, mem_seq, mem_bytes;
static int stub;          // the stub runs (val 0 in replies, its commands)
static int defl;          // FLASH_DEFL_* in progress
static z_stream zs;
static uint32_t wr_next, wr_left;   // stub writes: the next address, bytes still to write
int model_stub(void) { return stub; }
int model_fast(void) { return fast; }
const uint8_t *model_iram(void) { return iram; }
const uint8_t *model_dram(void) { return dram; }
static void ram_put(uint32_t a, uint8_t v) {
  if (a >= 0x40100000u && a < 0x40110000u) iram[a - 0x40100000u] = v;
  else if (a >= 0x3FFE8000u && a < 0x40000000u) dram[a - 0x3FFE8000u] = v;
  else ferr++;
}
static void stub_write(const uint8_t *d, uint32_t n) {   // the stub erases as it goes: no erase bug
  if (n > wr_left) n = wr_left;
  for (uint32_t i = 0; i < n; i++, wr_next++) {
    if (wr_next >= sizeof mflash) { ferr++; return; }
    if (wr_next % 4096 == 0 || !erased[wr_next / 4096]) { erased[wr_next / 4096] = 1; memset(mflash + (wr_next & ~4095u), 0xFF, 4096); }
    mflash[wr_next] &= d[i];
  }
  wr_left -= n;
}
const uint8_t *model_flash(void) { return mflash; }
int model_flash_errors(void) { return ferr; }
int model_written(void) { return fwritten; }
static const char *gmr_now(void) { return fwritten && cfg.gmr_new ? cfg.gmr_new : cfg.gmr; }

model_cfg_t model_cfg_default(void) {
  model_cfg_t c;
  memset(&c, 0, sizeof c);
  c.jedec = 0x1640EF;
  c.efuse[0] = 0x56000000u;             // MAC0[31:24] = the last MAC byte
  c.efuse[1] = 0x00001234u;             // MAC1[23:16] = 0: OUI 18:FE:34; [15:0] the middle bytes
  c.extra_sync = 7;
  c.in_loader = 1;
  c.stub_entry = 0x4010D004u;
  return c;
}

static void q(uint8_t c) { outq[ot++ & 0xFFFF] = (uint16_t) (c | (fast ? 0x200 : 0)); }
static void qs(const char *s) { while (*s) q((uint8_t) *s++); }
static void qs74880(const char *s) { while (*s) outq[ot++ & 0xFFFF] = 0x100 | (uint8_t) *s++; }
static char atl[64];
static int atn;

void model_init(const model_cfg_t *c) {
  cfg = *c;
  slip_rx_init(&rx);
  oh = ot = 0; ncmd = 0;
  memset(mflash, 0, sizeof mflash); memset(erased, 0, sizeof erased);
  ferr = fwritten = 0; fb_blocks = 0; bad_left = cfg.bad_block;
  stub = fast = defl = 0; mem_left = 0;
  memset(spi, 0, sizeof spi);
  spi[0x1C / 4] = 0x80000040u; spi[0x24 / 4] = 0x70000003u;   // some USR / USR2 the ROM leaves
  for (int i = 0; i < cfg.garbage; i++) q((uint8_t) (0x30 + (i * 37) % 0x50));   // no C0, no DB
  if (cfg.booted && !cfg.dead) {
    qs74880(cfg.in_loader ? "\r\n ets Jan  8 2013,rst cause:2, boot mode:(1,7)\r\n\r\nwaiting for host\r\n"
                          : "\r\n ets Jan  8 2013,rst cause:2, boot mode:(3,6)\r\n\r\nload 0x40100000, len 2408\r\n");
    if (!cfg.in_loader && cfg.gmr) qs("\r\nready\r\n");
  }
}

static int model_out_tag(void) { return oh == ot ? -1 : outq[oh++ & 0xFFFF]; }
int model_out(void) { int c = model_out_tag(); return c < 0 ? c : c & 0xFF; }
int model_commands(void) { return ncmd; }

static uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24; }

static void reply(uint8_t op, uint32_t val, const uint8_t *d, int n, uint8_t st, uint8_t why) {
  uint8_t f[8 + 64 + 2], e[2 * sizeof f + 2];
  f[0] = 1; f[1] = op; f[2] = n + 2; f[3] = 0;
  f[4] = val; f[5] = val >> 8; f[6] = val >> 16; f[7] = val >> 24;
  for (int i = 0; i < n; i++) f[8 + i] = d[i];
  f[8 + n] = st; f[9 + n] = why;
  int k = slip_encode(f, 10 + n, e);
  for (int i = 0; i < k; i++) q(e[i]);
}

static uint32_t read_reg(uint32_t a) {
  if (a == 0x40001000u) return 0xFFF0C101u;
  if (a >= 0x3FF00050u && a <= 0x3FF0005Cu) return cfg.efuse[(a - 0x3FF00050u) / 4];
  if (a == 0x60000014u) return 451;   // UART_CLKDIV at 115200 with a 26 MHz crystal (esptool: xtal = baud div / 2)
  if (a >= 0x60000200u && a < 0x60000280u) return spi[(a - 0x60000200u) / 4];
  return 0;
}

static void write_reg(uint32_t a, uint32_t v) {
  if (a < 0x60000200u || a >= 0x60000280u) return;
  spi[(a - 0x60000200u) / 4] = v;
  if (a == 0x60000200u && (v & 1u << 18)) {        // CMD USR: run the command of USR2
    if ((spi[0x24 / 4] & 0xFFFF) == 0x9F && (spi[0x1C / 4] & 1u << 28)) spi[0x40 / 4] = cfg.jedec;
    spi[0] &= ~(1u << 18);
  }
}

static void request(const uint8_t *b, int n) {
  if (n < 8 || b[0] != 0) return;
  int len = b[2] | b[3] << 8;
  if (len != n - 8) return;
  ncmd++;
  uint8_t op = b[1];
  const uint8_t *d = b + 8;
  switch (op) {
  case 0x08: {   // SYNC: 07 07 12 20 + 32 x 55
    static const uint8_t s[4] = { 0x07, 0x07, 0x12, 0x20 };
    int ok = len == 36 && !memcmp(d, s, 4);
    for (int i = 4; ok && i < 36; i++) ok = d[i] == 0x55;
    if (!ok) return;   // the ROM is silent on a bad SYNC
    for (int i = 0; i <= cfg.extra_sync; i++) reply(op, stub ? 0 : 0x20120707u, 0, 0, 0, 0);
    break;
  }
  case 0x0A: if (len != 4) goto bad; reply(op, read_reg(get32(d)), 0, 0, 0, 0); break;
  case 0x09: if (len != 16) goto bad; write_reg(get32(d), get32(d + 4)); reply(op, 0, 0, 0, 0, 0); break;
  case 0x02: {   // FLASH_BEGIN: erase size, blocks, block size, offset; (0, 0) only attaches the flash
    if (len != 16) goto bad;
    uint32_t esz = get32(d), off = get32(d + 12);
    fb_blocks = get32(d + 4); fb_off = off; fb_seq = 0;
    if (stub) {   // erase size = the bytes to write; block size up to 0x4000
      if (get32(d + 8) > 0x4000) goto bad;
      wr_next = off; wr_left = esz; defl = 0; fb_seq = 0;
      reply(op, 0, 0, 0, 0, 0);
      break;
    }
    if (get32(d + 8) != 0x400 || off % 4096) goto bad;
    // the ROM bug (inverse of esptool get_erase_size): p sectors asked, the head up to the next 64 KB block
    uint32_t p = (esz + 4095) / 4096, s0 = off / 4096, h = 16 - s0 % 16, n = p < h ? 2 * p : h + p;
    if (!esz) n = 0;
    for (uint32_t s = s0; s < s0 + n && s < sizeof erased; s++) { erased[s] = 1; memset(mflash + s * 4096, 0xFF, 4096); }
    reply(op, 0, 0, 0, 0, 0);
    break;
  }
  case 0x03: {   // FLASH_DATA: len, seq, 0, 0 + data; the checksum in the header
    if (len < 16) goto bad;
    uint32_t dl = get32(d), seq = get32(d + 4), chk = 0xEF, want = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t) b[7] << 24;
    if (stub) {
      if (dl != (uint32_t) len - 16) goto bad;
      for (uint32_t i = 0; i < dl; i++) chk ^= d[16 + i];
      if (chk != want) { ferr++; reply(op, 0, 0, 0, 1, 7); break; }
      if (seq != fb_seq) ferr++;
      fb_seq++; fwritten++;
      reply(op, 0, 0, 0, 0, 0);
      stub_write(d + 16, dl);
      break;
    }
    if (dl != 0x400 || len != 16 + 0x400) goto bad;
    for (uint32_t i = 0; i < dl; i++) chk ^= d[16 + i];
    if (bad_left && (uint32_t) bad_left - 1 == seq) { bad_left = 0; reply(op, 0, 0, 0, 1, 7); break; }
    if (chk != want) { ferr++; reply(op, 0, 0, 0, 1, 7); break; }   // ROM_BAD_DATA_CHECKSUM
    if (seq != fb_seq || seq >= fb_blocks) { ferr++; reply(op, 0, 0, 0, 1, 5); break; }
    uint32_t a = fb_off + seq * 0x400;
    if (a + 0x400 > sizeof mflash) goto bad;
    for (uint32_t i = 0; i < dl; i++) {
      if (!erased[(a + i) / 4096]) { ferr++; break; }
    }
    for (uint32_t i = 0; i < dl; i++) mflash[a + i] &= d[16 + i];
    fb_seq++; fwritten++;
    if (cfg.die_after && fwritten >= cfg.die_after) cfg.dead = 1;
    reply(op, 0, 0, 0, 0, 0);
    break;
  }
  case 0x05:     // MEM_BEGIN: size, blocks, block size, address
    if (len != 16 || stub) goto bad;
    mem_left = get32(d); mem_addr = get32(d + 12); mem_seq = 0;
    reply(op, 0, 0, 0, 0, 0);
    break;
  case 0x07: {   // MEM_DATA: len, seq, 0, 0 + data
    if (len < 16 || stub) goto bad;
    uint32_t dl = get32(d), seq = get32(d + 4), chk = 0xEF, want = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t) b[7] << 24;
    if (dl != (uint32_t) len - 16 || dl > mem_left || dl > 0x1800) goto bad;
    for (uint32_t i = 0; i < dl; i++) chk ^= d[16 + i];
    if (chk != want) { ferr++; reply(op, 0, 0, 0, 1, 7); break; }
    if (seq != mem_seq) { ferr++; reply(op, 0, 0, 0, 1, 5); break; }
    for (uint32_t i = 0; i < dl; i++) ram_put(mem_addr++, d[16 + i]);
    mem_left -= dl; mem_seq++; mem_bytes += dl;
    reply(op, 0, 0, 0, 0, 0);
    break;
  }
  case 0x06:     // MEM_END: flag, entry; the ROM answers, then the stub (at the entry) says OHAI
    if (len != 8 || stub) goto bad;
    reply(op, 0, 0, 0, 0, 0);
    if (get32(d) == 0 && get32(d + 4) == cfg.stub_entry) {
      static const uint8_t hi[4] = { 'O', 'H', 'A', 'I' };
      uint8_t e[16];
      int k = slip_encode(hi, 4, e);
      for (int i = 0; i < k; i++) q(e[i]);
      stub = 1;
    }
    break;
  case 0x0B:     // SPI_SET_PARAMS (esptool before a write with the stub)
    if (!stub) goto bad;
    reply(op, 0, 0, 0, 0, 0);
    break;
  case 0x0D:     // SPI_ATTACH
    reply(op, 0, 0, 0, 0, 0);
    break;
  case 0x0F:     // CHANGE_BAUDRATE: new, old; the reply at the old speed
    if (!stub || len != 8) goto bad;
    reply(op, 0, 0, 0, 0, 0);
    fast = get32(d) == 921600;
    break;
  case 0x10: {   // FLASH_DEFL_BEGIN: raw size, blocks, block size, offset
    if (!stub || len != 16 || get32(d + 8) > 0x4000) goto bad;
    wr_next = get32(d + 12); wr_left = get32(d); fb_seq = 0; defl = 1;
    if (zs.state) inflateEnd(&zs);
    memset(&zs, 0, sizeof zs);
    inflateInit(&zs);
    reply(op, 0, 0, 0, 0, 0);
    break;
  }
  case 0x11: {   // FLASH_DEFL_DATA
    if (!stub || !defl || len < 16) goto bad;
    uint32_t dl = get32(d), seq = get32(d + 4), chk = 0xEF, want = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t) b[7] << 24;
    if (dl != (uint32_t) len - 16) goto bad;
    for (uint32_t i = 0; i < dl; i++) chk ^= d[16 + i];
    if (chk != want) { ferr++; reply(op, 0, 0, 0, 1, 7); break; }
    if (seq != fb_seq) ferr++;
    fb_seq++; fwritten++;
    reply(op, 0, 0, 0, 0, 0);   // the stub acks first, then writes
    static uint8_t outb[0x10000];
    zs.next_in = (uint8_t *) d + 16; zs.avail_in = dl;
    do {
      zs.next_out = outb; zs.avail_out = sizeof outb;
      int r = inflate(&zs, Z_NO_FLUSH);
      if (r != Z_OK && r != Z_STREAM_END && r != Z_BUF_ERROR) { ferr++; break; }
      stub_write(outb, sizeof outb - zs.avail_out);
    } while (zs.avail_out == 0);
    if (cfg.die_after && fwritten >= cfg.die_after) cfg.dead = 1;
    break;
  }
  case 0x12:     // FLASH_DEFL_END
    if (!stub) goto bad;
    reply(op, 0, 0, 0, 0, 0);
    break;
  case 0x13: {   // SPI_FLASH_MD5: addr, size -> 16 bytes
    if (!stub || len != 16) goto bad;
    uint32_t a = get32(d), n = get32(d + 4);
    if (a + n > sizeof mflash) goto bad;
    md5_t m; uint8_t h[16];
    md5_init(&m); md5_add(&m, mflash + a, n); md5_done(&m, h);
    if (cfg.md5_wrong) h[0] ^= 1;
    reply(op, 0, h, 16, 0, 0);
    break;
  }
  case 0xD3:     // RUN_USER_CODE (stub): no reply, the firmware runs
    if (!stub) goto bad;
    stub = fast = 0; cfg.in_loader = 0; atn = 0;
    if (gmr_now()) qs("\r\nready\r\n");
    break;
  case 0x04:     // FLASH_END: 1 = run the firmware in the flash (no reply then)
    if (len != 4) goto bad;
    if (get32(d) == 1) {
      cfg.in_loader = 0; atn = 0;
      if (gmr_now()) qs("\r\nready\r\n");
    } else reply(op, 0, 0, 0, 0, 0);
    break;
  default:
  bad:
    reply(op, 0, 0, 0, 1, 5);   // ROM_INVALID_RECV_MSG
  }
}

static void at_in(uint8_t c) {
  if (c == '\r') return;
  if (c != '\n') { if (atn < (int) sizeof atl - 1) atl[atn++] = (char) c; return; }
  atl[atn] = 0; atn = 0;
  if (!gmr_now()) return;
  if (!strcmp(atl, "AT+GMR")) { qs("AT+GMR\r\r\n"); qs(gmr_now()); qs("\r\nOK\r\n"); }
  else if (!strcmp(atl, "AT")) qs("AT\r\r\nOK\r\n");
  else qs("\r\nERROR\r\n");
}

void model_in(uint8_t c) {
  if (cfg.dead) return;
  if (!cfg.in_loader) { at_in(c); return; }
  if (slip_feed(&rx, c)) request(rx.buf, rx.n);
}

// ------------------------------------------------------------------ esp_hal.h on the model (the host build)

static uint32_t now_us;
static int lost;

void esp_baud(uint32_t clocks_per_bit) { baud = clocks_per_bit; }
void esp_gpio0(int low) { g0_low = low; }

void esp_rst(int low) {
  if (rst_low && !low && !cfg.dead) {   // released: the ROM boots (its log at 74880)
    stub = fast = defl = 0;
    int loader = g0_low && !cfg.no_gpio0;
    qs74880(loader ? "\r\n ets Jan  8 2013,rst cause:2, boot mode:(1,7)\r\n\r\nwaiting for host\r\n"
                   : "\r\n ets Jan  8 2013,rst cause:2, boot mode:(3,6)\r\n\r\nload 0x40100000, len 2408\r\n");
    if (!loader && gmr_now()) qs("\r\nready\r\n");
    cfg.in_loader = loader;
    slip_rx_init(&rx);
    atn = 0;
  }
  rst_low = low;
}

int esp_getc(void) {
  now_us += 2;
  int c = model_out_tag();
  if (c < 0) return c;
  int tag = c >> 8, want = baud == ESP_T74880 ? 1 : baud == ESP_T921600 ? 2 : 0;
  if (tag != want) return 0x80 | (c & 0x3F);   // read at another speed: noise, never C0 / DB
  return c & 0xFF;
}
void esp_putc(uint8_t c) {
  now_us += baud == ESP_T921600 ? 11 : 87;
  if (baud == (fast ? ESP_T921600 : ESP_T115200)) model_in(c);
}
void esp_flush_rx(void) { oh = ot; }
int esp_lost(void) { int l = lost; lost = 0; return l; }
uint32_t esp_us(void) { return now_us += 1; }
int host_esp_board = 1;
int esp_board(void) { return host_esp_board; }
int host_esp_req;
int esp_reset_req(void) { int r = host_esp_req; host_esp_req = 0; return r; }
void esp_wait_us(uint32_t us) { now_us += us; }

#include "rom_model.h"
#include "../esp_hal.h"
#include "../io.h"
#include "../slip.h"
#include <string.h>

static model_cfg_t cfg;
static slip_rx_t rx;
static uint16_t outq[1 << 16];   // byte | 0x100: sent at 74880 (the boot log)
static unsigned oh, ot;   // head (next out), tail
static uint32_t spi[0x20];   // the SPI registers 0x60000200 .. 0x6000027C
static int ncmd;
static uint32_t baud = ESP_T115200;
static int g0_low = 1, rst_low;
static uint8_t mflash[4 << 20], erased[(4 << 20) / 4096];
static uint32_t fb_off, fb_blocks, fb_seq;
static int ferr, fwritten, bad_left;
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
  return c;
}

static void q(uint8_t c) { outq[ot++ & 0xFFFF] = c; }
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
    for (int i = 0; i <= cfg.extra_sync; i++) reply(op, 0x20120707u, 0, 0, 0, 0);
    break;
  }
  case 0x0A: if (len != 4) goto bad; reply(op, read_reg(get32(d)), 0, 0, 0, 0); break;
  case 0x09: if (len != 16) goto bad; write_reg(get32(d), get32(d + 4)); reply(op, 0, 0, 0, 0, 0); break;
  case 0x02: {   // FLASH_BEGIN: erase size, blocks, block size, offset; (0, 0) only attaches the flash
    if (len != 16) goto bad;
    uint32_t esz = get32(d), off = get32(d + 12);
    fb_blocks = get32(d + 4); fb_off = off; fb_seq = 0;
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
  int at74880 = c >> 8;
  if (at74880 != (baud == ESP_T74880)) return 0x80 | (c & 0x3F);   // read at another speed: noise, never C0 / DB
  return c & 0xFF;
}
void esp_putc(uint8_t c) { now_us += 87; if (baud == ESP_T115200) model_in(c); }
void esp_flush_rx(void) { oh = ot; }
int esp_lost(void) { int l = lost; lost = 0; return l; }
uint32_t esp_us(void) { return now_us += 1; }
int host_esp_board = 1;
int esp_board(void) { return host_esp_board; }
int host_esp_req;
int esp_reset_req(void) { int r = host_esp_req; host_esp_req = 0; return r; }
void esp_wait_us(uint32_t us) { now_us += us; }

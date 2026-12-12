#include "esp_rom.h"
#include "esp_hal.h"
#include "slip.h"

#define OP_FLASH_BEGIN 0x02
#define OP_FLASH_DATA  0x03
#define OP_FLASH_END   0x04
#define OP_SYNC        0x08
#define OP_WRITE_REG   0x09
#define OP_READ_REG    0x0A

#define SPI_BASE  0x60000200u
#define SPI_CMD   (SPI_BASE + 0x00)
#define SPI_USR   (SPI_BASE + 0x1C)
#define SPI_USR1  (SPI_BASE + 0x20)
#define SPI_USR2  (SPI_BASE + 0x24)
#define SPI_W0    (SPI_BASE + 0x40)

static slip_rx_t rx;
static uint8_t tx[2 * (8 + 0x400 + 16) + 2];
static uint16_t last_status;

static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24; }

uint16_t rom_last_status(void) { return last_status; }

int rom_cmd(uint8_t op, const uint8_t *data, int len, uint32_t chk, uint32_t *val, uint8_t *rdata, int max,
            uint32_t timeout_ms) {
  static uint8_t pkt[8 + 0x400 + 16];
  pkt[0] = 0x00; pkt[1] = op; pkt[2] = len; pkt[3] = len >> 8;
  put32(pkt + 4, chk);
  for (int i = 0; i < len; i++) pkt[8 + i] = data[i];
  int n = slip_encode(pkt, 8 + len, tx);
  for (int i = 0; i < n; i++) esp_putc(tx[i]);
  uint32_t t0 = esp_us();
  while (esp_us() - t0 < timeout_ms * 1000u) {
    int c = esp_getc();
    if (c < 0) continue;
    if (!slip_feed(&rx, (uint8_t) c)) continue;
    // a reply: 01, op, len, val, data; others (the extra SYNC replies, noise) are skipped
    if (rx.n < 8 || rx.buf[0] != 0x01 || rx.buf[1] != op) continue;
    int dl = rx.buf[2] | rx.buf[3] << 8;
    if (dl != rx.n - 8) continue;
    if (dl < 2) return ROM_EFRAME;
    if (val) *val = get32(rx.buf + 4);
    const uint8_t *d = rx.buf + 8;
    if (d[dl - 2] != 0) { last_status = d[dl - 2] << 8 | d[dl - 1]; return ROM_ESTATUS; }
    int k = dl < max ? dl : max;
    for (int i = 0; i < k; i++) rdata[i] = d[i];
    return dl;
  }
  return ROM_ETIMEOUT;
}

int rom_sync(uint32_t timeout_ms) {
  uint8_t d[36] = { 0x07, 0x07, 0x12, 0x20 };
  for (int i = 4; i < 36; i++) d[i] = 0x55;
  slip_rx_init(&rx);
  for (int a = 0; a < 5; a++) {
    uint32_t val;
    if (rom_cmd(OP_SYNC, d, 36, 0, &val, 0, 0, timeout_ms) >= 0) {
      // the ROM sends 7 more replies: let them pass (rom_cmd skips a reply of another op, not of SYNC)
      uint32_t t0 = esp_us();
      while (esp_us() - t0 < 100000u) { int c = esp_getc(); if (c >= 0) slip_feed(&rx, (uint8_t) c); }
      slip_rx_init(&rx);
      return 0;
    }
  }
  return ROM_ETIMEOUT;
}

int rom_read_reg(uint32_t addr, uint32_t *val) {
  uint8_t d[4];
  put32(d, addr);
  int r = rom_cmd(OP_READ_REG, d, 4, 0, val, 0, 0, 3000);
  return r < 0 ? r : 0;
}

int rom_write_reg(uint32_t addr, uint32_t val) {
  uint8_t d[16];
  put32(d, addr); put32(d + 4, val); put32(d + 8, 0xFFFFFFFFu); put32(d + 12, 0);
  int r = rom_cmd(OP_WRITE_REG, d, 16, 0, 0, 0, 0, 3000);
  return r < 0 ? r : 0;
}

int rom_flash_id(uint32_t *jedec) {
  uint8_t d[16];
  put32(d, 0); put32(d + 4, 0); put32(d + 8, 0x400); put32(d + 12, 0);
  int r = rom_cmd(OP_FLASH_BEGIN, d, 16, 0, 0, 0, 0, 3000);
  if (r < 0) return r;
  uint32_t usr, usr2, cmd = 0;
  if ((r = rom_read_reg(SPI_USR, &usr)) || (r = rom_read_reg(SPI_USR2, &usr2))) return r;
  if ((r = rom_write_reg(SPI_USR1, (24u - 1) << 8)) || (r = rom_write_reg(SPI_USR, 1u << 31 | 1u << 28)) ||
      (r = rom_write_reg(SPI_USR2, 7u << 28 | 0x9F)) || (r = rom_write_reg(SPI_W0, 0)) ||
      (r = rom_write_reg(SPI_CMD, 1u << 18)))
    return r;
  for (int i = 0; i < 10; i++) {
    if ((r = rom_read_reg(SPI_CMD, &cmd))) return r;
    if (!(cmd & 1u << 18)) break;
  }
  if (cmd & 1u << 18) return ROM_ETIMEOUT;
  if ((r = rom_read_reg(SPI_W0, jedec))) return r;
  *jedec &= 0xFFFFFF;
  if ((r = rom_write_reg(SPI_USR, usr)) || (r = rom_write_reg(SPI_USR2, usr2))) return r;
  return 0;
}

int rom_flash_mb(uint32_t jedec) {
  uint32_t code = (jedec >> 16) & 0xFF;
  return (code >= 0x14 && code <= 0x18) ? 1 << (code - 0x14) : 0;
}

int rom_chip(esp_info_t *i) {
  int r;
  if ((r = rom_read_reg(0x40001000u, &i->magic))) return r;
  for (int k = 0; k < 4; k++)
    if ((r = rom_read_reg(0x3FF00050u + 4 * k, &i->efuse[k]))) return r;
  // esptool ESP8266ROM: ESP8285 = efuse bit 4 or bit 80; the MAC from MAC0 / MAC1 / MAC3
  i->is_8285 = (i->efuse[0] & (1u << 4)) || (i->efuse[2] & (1u << 16));
  uint32_t mac0 = i->efuse[0], mac1 = i->efuse[1], mac3 = i->efuse[3];
  i->mac_ok = 1;
  if (mac3) { i->mac[0] = mac3 >> 16; i->mac[1] = mac3 >> 8; i->mac[2] = mac3; }
  else if (((mac1 >> 16) & 0xFF) == 0) { i->mac[0] = 0x18; i->mac[1] = 0xFE; i->mac[2] = 0x34; }
  else if (((mac1 >> 16) & 0xFF) == 1) { i->mac[0] = 0xAC; i->mac[1] = 0xD0; i->mac[2] = 0x74; }
  else { i->mac_ok = 0; i->mac[0] = i->mac[1] = i->mac[2] = 0; }
  i->mac[3] = mac1 >> 8; i->mac[4] = mac1; i->mac[5] = mac0 >> 24;
  if ((r = rom_flash_id(&i->jedec))) return r;
  i->flash_mb = rom_flash_mb(i->jedec);
  return 0;
}

// esptool ESP8266ROM.get_erase_size: the ROM erases the head sectors (up to the next 64 KB block) twice over
uint32_t rom_erase_size(uint32_t off, uint32_t size) {
  uint32_t num = (size + 4095) / 4096, start = off / 4096, head = 16 - start % 16;
  if (num < head) head = num;
  return num < 2 * head ? (num + 1) / 2 * 4096 : (num - head) * 4096;
}

int rom_flash_begin(uint32_t off, uint32_t size) {
  uint8_t d[16];
  uint32_t blocks = (size + ROM_BLOCK - 1) / ROM_BLOCK;
  put32(d, rom_erase_size(off, size)); put32(d + 4, blocks); put32(d + 8, ROM_BLOCK); put32(d + 12, off);
  // esptool: 30 s per MB of erase in the ROM, at least the normal 3 s
  uint32_t t = (uint32_t) ((uint64_t) 30000 * size >> 20);
  int r = rom_cmd(OP_FLASH_BEGIN, d, 16, 0, 0, 0, 0, t < 3000 ? 3000 : t);
  return r < 0 ? r : 0;
}

int rom_flash_block(const uint8_t *blk, uint32_t seq) {
  static uint8_t d[16 + ROM_BLOCK];
  uint32_t chk = 0xEF;
  put32(d, ROM_BLOCK); put32(d + 4, seq); put32(d + 8, 0); put32(d + 12, 0);
  for (int i = 0; i < ROM_BLOCK; i++) { d[16 + i] = blk[i]; chk ^= blk[i]; }
  int r = 0;
  for (int a = 0; a < 3; a++)
    if ((r = rom_cmd(OP_FLASH_DATA, d, 16 + ROM_BLOCK, chk, 0, 0, 0, 3000)) >= 0) return 0;
  return r;
}

int rom_run_user(void) {
  uint8_t d[16];
  put32(d, 0); put32(d + 4, 0); put32(d + 8, ROM_BLOCK); put32(d + 12, 0);
  int r = rom_cmd(OP_FLASH_BEGIN, d, 16, 0, 0, 0, 0, 3000);
  if (r < 0) return r;
  put32(d, 1);
  rom_cmd(OP_FLASH_END, d, 4, 0, 0, 0, 0, 200);   // the ROM may jump before it answers
  return 0;
}

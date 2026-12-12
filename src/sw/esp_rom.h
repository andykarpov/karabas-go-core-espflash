// The ROM loader of the ESP8266 (docs/PROTOCOL.md): commands over SLIP, the chip, the MAC, the flash id.
#pragma once
#include <stdint.h>

#define ROM_ETIMEOUT (-1)   // no (matching) reply in time
#define ROM_ESTATUS  (-2)   // the reply says the command failed (rom_last_status())
#define ROM_EFRAME   (-3)   // a reply too short for its status

#define ROM_MAGIC 0xFFF0C101u   // READ_REG 0x40001000 of an ESP8266

typedef struct {
  uint32_t magic, efuse[4], jedec;   // efuse[k] = READ_REG 0x3FF00050 + 4 k
  uint8_t mac[6];
  int mac_ok;      // 0: an OUI esptool does not know (mac[] then holds MAC1 / MAC0 bytes only)
  int is_8285;     // the flash is inside the chip: DOUT
  int flash_mb;    // 1, 2, 4, 8, 16; 0 = below 1 MB or unknown (jedec says which)
} esp_info_t;

// one command: data[len] after the header (chk = the checksum field); the reply's val and data (up to max bytes,
// its 2 status bytes included) come back; returns the reply data length or a ROM_E*
int rom_cmd(uint8_t op, const uint8_t *data, int len, uint32_t chk, uint32_t *val, uint8_t *rdata, int max,
            uint32_t timeout_ms);
uint16_t rom_last_status(void);              // the status bytes of the last failed reply (first << 8 | second)

int rom_sync(uint32_t timeout_ms);           // up to 5 SYNCs of timeout_ms (esptool: 100); 0 = in sync
int rom_read_reg(uint32_t addr, uint32_t *val);
int rom_write_reg(uint32_t addr, uint32_t val);
int rom_flash_id(uint32_t *jedec);           // FLASH_BEGIN(0, 0), then RDID through the SPI registers
int rom_chip(esp_info_t *i);                 // magic, efuses, MAC, flash id; 0 ok
int rom_flash_mb(uint32_t jedec);            // the size code of a JEDEC id in MB (0: < 1 MB or unknown)

// writing (way A): FLASH_BEGIN erases at once, then FLASH_DATA blocks of ROM_BLOCK bytes (the last one padded with
// 0xFF by the caller), seq from 0; FLASH_END(1) leaves the loader and runs the firmware in the flash
#define ROM_BLOCK 0x400
uint32_t rom_erase_size(uint32_t off, uint32_t size);   // what to ask FLASH_BEGIN for: the ROM erases more (esptool)
int rom_flash_begin(uint32_t off, uint32_t size);       // size: the bytes to write; 0 ok
int rom_flash_block(const uint8_t *blk, uint32_t seq);  // up to 3 tries; 0 ok
int rom_run_user(void);                                 // FLASH_BEGIN(0, 0) + FLASH_END(1): no reply wanted

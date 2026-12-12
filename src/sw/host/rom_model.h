// A model of the ESP8266 module for the host build: the ROM loader (SLIP, SYNC with its 8 replies, READ_REG /
// WRITE_REG, the SPI registers running RDID, FLASH_BEGIN) and the boot log at a reset. It is the far end of
// esp_hal.h (rom_model.c implements esp_hal.h over it) and of model_pty.c (esptool on a pty).
#pragma once
#include <stdint.h>

typedef struct {
  uint32_t jedec;          // RDID answer (24 bits)
  uint32_t efuse[4];       // 0x3FF00050 .. 5C
  int extra_sync;          // replies after the first to a SYNC (the ROM: 7)
  int garbage;             // bytes of noise (no C0) queued before the first reply
  int in_loader;           // 1: the ROM loader runs now (else silent until a reset with GPIO0 low)
  int dead;                // 1: no module (nothing ever answers)
  int no_gpio0;            // 1: GPIO0 not wired to the FPGA (a Mini G without the TP12 wire): boots its firmware
  int booted;              // 1: the firmware reset the module before the core ran (Mini G): its boot log waits
  const char *gmr;         // the lines of AT+GMR (before OK); 0: the AT firmware is silent at 115200
  const char *gmr_new;     // the lines of AT+GMR once the flash was written (0: as gmr)
  int die_after;           // > 0: the module stops answering after that many FLASH_DATA blocks
  int bad_block;
  uint32_t stub_entry;     // MEM_END to this entry starts the stub (OHAI); default: the esptool stub of the bundle
  int md5_wrong;           // 1: SPI_FLASH_MD5 of the stub answers a wrong digest           // > 0: FLASH_DATA number bad_block - 1 fails its first try (a checksum error)
} model_cfg_t;

void model_init(const model_cfg_t *cfg);   // a defaults copy: model_cfg_default()
model_cfg_t model_cfg_default(void);       // ESP-12 with 4 MB (0x1640EF), Espressif MAC 18:FE:34:12:34:56
void model_in(uint8_t c);                  // a byte from the host
int model_out(void);                       // a byte to the host, -1 none (any speed)
int model_commands(void);                  // the requests taken (with a valid frame)
// the flash (4 MB, 0x00 at the start: what is not erased before a write stays wrong); FLASH_BEGIN erases like the
// ROM (more than asked: esptool get_erase_size); a write into a part not erased since FLASH_BEGIN is counted
const uint8_t *model_flash(void);
int model_flash_errors(void);              // writes outside the erased area, bad sequence numbers, checksum errors
int model_written(void);                   // FLASH_DATA blocks taken
int model_stub(void);                      // 1: the stub runs
int model_fast(void);                      // 1: its uart is at 921600
const uint8_t *model_iram(void);           // 0x40100000 .. +64 KB (MEM_DATA)
const uint8_t *model_dram(void);           // 0x3FFE8000 .. 0x40000000

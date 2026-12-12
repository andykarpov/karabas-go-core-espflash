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
} model_cfg_t;

void model_init(const model_cfg_t *cfg);   // a defaults copy: model_cfg_default()
model_cfg_t model_cfg_default(void);       // ESP-12 with 4 MB (0x1640EF), Espressif MAC 18:FE:34:12:34:56
void model_in(uint8_t c);                  // a byte from the host
int model_out(void);                       // a byte to the host, -1 none
int model_commands(void);                  // the requests taken (with a valid frame)

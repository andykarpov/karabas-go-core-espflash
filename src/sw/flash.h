// Way A: the AT firmware of the bundle written through the ROM loader at 115200 (docs/PROTOCOL.md, docs/IMAGE.md).
#pragma once
#include "detect.h"

// progress: the part being written (its name and address) and the bytes done of all parts
typedef void (*flash_cb_t)(const char *part, uint32_t addr, uint32_t done, uint32_t total);

typedef struct {
  int ok;                         // 1: written and the new firmware answers with the version of the bundle
  const char *err;                // else what went wrong (0 if it was only the version check)
  const char *part;               // the part being written when it failed (0: none)
  uint32_t addr;                  // its address
  char at_ver[24], sdk_ver[24];   // AT+GMR after the restart (empty: no answer)
  uint32_t ms;                    // the time of the writing
  int code;                       // the ROM_E* of the failed command (0: none)
  uint16_t status;                // its ROM status bytes (ROM_ESTATUS)
  uint32_t seq;                   // the block of the part that failed
  int md5_checked;                // way B: the parts whose MD5 matched
} flash_result_t;

void flash_rom(const det_result_t *d, flash_cb_t cb, flash_result_t *res);    // way A: ROM loader, 115200
void flash_stub(const det_result_t *d, flash_cb_t cb, flash_result_t *res);   // way B: esptool stub, 921600, MD5

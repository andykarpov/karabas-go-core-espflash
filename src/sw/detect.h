// Finding the module and what it holds (docs/superpowers/plans/2026-12-12-f1-skeleton.md, Task 7).
#pragma once
#include "esp_rom.h"

typedef enum { DET_LOADER, DET_NOWIRE, DET_NONE } det_t;

typedef struct {
  det_t state;      // LOADER: the ROM loader answered (info valid); NOWIRE: only the AT firmware; NONE: nothing
  esp_info_t info;
  char at_ver[24], sdk_ver[24];   // empty: not read
  int at_tried;     // AT+GMR was sent (Go / Mini always; Mini G only when the loader did not answer)
  int boot_mode;    // N of "boot mode:(N,M)" in the boot log, -1 unknown
  char boot_txt[8]; // "N,M"
  int map;          // the layout to write: 2 (1 MB), 5 (2 MB and more), 0 cannot flash
} det_result_t;

void detect_run(det_result_t *r);

// The firmware bundle (roms/esp.bin, sw/tools/mkbundle.py) in the SRAM through ef_img: "EFB1", count, entries of
// 48 bytes { name[16], off, len, zoff, zlen, md5[16] }.
#pragma once
#include <stdint.h>

typedef struct { uint32_t off, len, zoff, zlen; uint8_t md5[16]; } bun_ent_t;

int bundle_ok(void);                              // 1: the magic is there (the bundle was loaded)
int bundle_find(const char *name, bun_ent_t *e);  // 0 ok, -1 no such entry
uint32_t bundle_word(uint32_t off);               // the 32-bit word at byte offset off (a multiple of 4)
void bundle_read(uint32_t off, uint8_t *dst, uint32_t n);   // n bytes from off (a multiple of 4)

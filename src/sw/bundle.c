#include "bundle.h"
#include "io.h"

#ifdef HOST
// the host build: the bundle file in memory (host_bundle_load)
#include <stdio.h>
static uint8_t hb[0x400000];
static uint32_t hb_n;
int host_bundle_load(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  hb_n = (uint32_t) fread(hb, 1, sizeof hb, f);
  fclose(f);
  return 0;
}
static uint32_t next;
static void img_at(uint32_t off) { next = off; }
static uint32_t img_word(void) {
  uint32_t o = next; next += 4;
  return o + 4 <= hb_n ? (uint32_t) (hb[o] | hb[o + 1] << 8 | hb[o + 2] << 16 | (uint32_t) hb[o + 3] << 24) : 0;
}
#else
static void img_at(uint32_t off) { IMG_ADDR = off; }
static uint32_t img_word(void) {
  while (IMG_ADDR & IMG_BUSY) ;
  return IMG_DATA;
}
#endif

uint32_t bundle_word(uint32_t off) { img_at(off); return img_word(); }

void bundle_read(uint32_t off, uint8_t *dst, uint32_t n) {
  img_at(off);
  for (uint32_t i = 0; i < n; i += 4) {
    uint32_t w = img_word();
    for (uint32_t k = 0; k < 4 && i + k < n; k++) dst[i + k] = (uint8_t) (w >> 8 * k);
  }
}

int bundle_ok(void) { return bundle_word(0) == 0x31424645u; }   // "EFB1"

int bundle_find(const char *name, bun_ent_t *e) {
  if (!bundle_ok()) return -1;
  uint32_t n = bundle_word(4);
  for (uint32_t k = 0; k < n && k < 64; k++) {
    uint8_t ent[48];
    bundle_read(8 + 48 * k, ent, 48);
    int i = 0, same = 1;
    for (; i < 16 && name[i]; i++) same &= ent[i] == (uint8_t) name[i];
    if (i == 16 && name[i]) continue;   // longer than a name can be
    for (; i < 16; i++) same &= ent[i] == 0;
    if (!same) continue;
    const uint8_t *p = ent + 16;
    e->off = p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24;
    e->len = p[4] | p[5] << 8 | p[6] << 16 | (uint32_t) p[7] << 24;
    e->zoff = p[8] | p[9] << 8 | p[10] << 16 | (uint32_t) p[11] << 24;
    e->zlen = p[12] | p[13] << 8 | p[14] << 16 | (uint32_t) p[15] << 24;
    for (int j = 0; j < 16; j++) e->md5[j] = ent[32 + j];
    return 0;
  }
  return -1;
}

// The host build of the ESP Flash program: main.c, scr.c and util.c (later the ESP code) with a fake board: the
// registers of ef_soc as an array, the RPC calls answered here, a clock that steps 1 ms per read of R_MS. A scenario
// runs the program, then writes the state of the screen (cells, palette, gradient, cursor) as tools/frame_model.py
// reads it: host/run.sh makes the frames.
//   host SCENARIO OUT.state
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../app.h"
#include "../mmio.h"
#include "../rpc.h"
#include "../scr.h"

void app_init(void);
void app_step(void);

static uint32_t regs[0x14000 / 4];
static uint32_t ms, scratch;
int host_board = 2;   // HW_ID: 1 Go, 2 Mini, 3 Mini G

volatile uint32_t *host_reg(uint32_t off) {
  if (off == 0x1c) { ms++; regs[off / 4] = ms; }                    // R_MS: 1 ms per read
  else if (off == 0x40) regs[off / 4] = ms * 1000u;                  // R_US
  if (off >= sizeof(regs)) return &scratch;
  return &regs[off / 4];
}

int rpc_enabled(void) { return 1; }
int rpc_call(uint8_t svc, uint8_t fn, const void *in, uint16_t in_len, void *out, uint16_t out_max,
             uint16_t *out_len, uint32_t timeout_ms) {
  (void) in; (void) in_len; (void) timeout_ms; (void) out_max;
  uint8_t *o = (uint8_t *) out;
  uint16_t n = 0;
  if (svc == RPC_SYS && fn == 0) { memcpy(o, "26121001", 8); o[8] = (uint8_t) host_board; o[9] = 1; o[10] = 15; o[11] = 0; o[12] = 0; n = 13; }
  else if (svc == RPC_CFG && fn == 0) {   // the Ocean theme of the bench
    static const char *v[7] = { "000608", "006a80", "0e2228", "00a0b8", "e0fcff", "ffffff", "5a8088" };
    for (int i = 0; i < 7; i++) { o[n++] = 1; strcpy((char *) o + n, v[i]); n += 7; }
  } else return RPC_UNKNOWN;
  if (out_len) *out_len = n;
  return RPC_OK;
}

static void write_state(const char *path) {
  FILE *f = fopen(path, "w");
  if (!f) { perror(path); exit(1); }
  fprintf(f, "grad %06x %06x\ncursor %08x\n", regs[0x18 / 4], regs[0x20 / 4], regs[0x44 / 4]);
  for (int i = 0; i < 16; i++) fprintf(f, "pal %d %07x\n", i, ((regs[(0x400 + 4 * i) / 4] >> 4) & 0xF000000) | (regs[(0x400 + 4 * i) / 4] & 0xFFFFFF));
  for (int i = 0; i < 80 * 30; i++) fprintf(f, "cell %d %05x\n", i, regs[(0x10000 + 4 * i) / 4] & 0x3FFFF);
  fclose(f);
}

int main(int argc, char **argv) {
  if (argc != 3) { fprintf(stderr, "host SCENARIO OUT.state\n"); return 2; }
  const char *sc = argv[1];
  if (strcmp(sc, "empty") == 0) {
    app_init();
    for (int i = 0; i < 10; i++) app_step();
  } else { fprintf(stderr, "unknown scenario %s\n", sc); return 2; }
  write_state(argv[2]);
  return 0;
}

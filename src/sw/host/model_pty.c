// model_pty: the ROM loader model (rom_model.c) on a pty, for esptool (esptool_check.sh): prints the pty path,
// serves until 30 s without traffic.
//   model_pty [jedec_hex [dump]]   dump: after a quiet second following writes, the first MB of the flash goes
//   there, and its write errors (rom_model.h) to dump.err
#define _DEFAULT_SOURCE
#define _XOPEN_SOURCE 600
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>
#include "rom_model.h"

int main(int argc, char **argv) {
  model_cfg_t c = model_cfg_default();
  if (argc > 1) c.jedec = (uint32_t) strtoul(argv[1], 0, 16);
  model_init(&c);
  int m = posix_openpt(O_RDWR | O_NOCTTY);
  if (m < 0 || grantpt(m) || unlockpt(m)) { perror("pty"); return 1; }
  struct termios t;
  int s = open(ptsname(m), O_RDWR | O_NOCTTY);   // held open: the master keeps working between esptool runs
  tcgetattr(s, &t); cfmakeraw(&t); tcsetattr(s, TCSANOW, &t);
  printf("%s\n", ptsname(m));
  fflush(stdout);
  int idle = 0, dumped = 0;
  while (idle < 300) {
    struct pollfd p = { m, POLLIN, 0 };
    if (poll(&p, 1, 100) > 0 && (p.revents & POLLIN)) {
      uint8_t b[256];
      ssize_t n = read(m, b, sizeof b);
      for (ssize_t i = 0; i < n; i++) model_in(b[i]);
      idle = 0;
    } else idle++;
    if (argc > 2 && idle == 10 && model_written() != dumped) {
      dumped = model_written();
      char e[512];
      FILE *f = fopen(argv[2], "wb");
      if (f) { fwrite(model_flash(), 1, 1 << 20, f); fclose(f); }
      snprintf(e, sizeof e, "%s.err", argv[2]);
      if ((f = fopen(e, "w"))) { fprintf(f, "%d %d\n", model_flash_errors(), model_written()); fclose(f); }
    }
    uint8_t o[4096];
    int k = 0, ch;
    while (k < (int) sizeof o && (ch = model_out()) >= 0) o[k++] = (uint8_t) ch;
    if (k && write(m, o, k) != k) return 1;
  }
  close(s);
  return 0;
}

#include "at.h"
#include "esp_hal.h"

static char line[96];
static int ln;

// the next line (CR / LF ended, NUL terminated) or 0 at the deadline
static const char *read_line(uint32_t t0, uint32_t us) {
  while (esp_us() - t0 < us) {
    int c = esp_getc();
    if (c < 0) continue;
    if (c == '\r' || c == '\n') {
      if (!ln) continue;
      line[ln] = 0; ln = 0;
      return line;
    }
    if (ln < (int) sizeof line - 1) line[ln++] = (char) c;
  }
  return 0;
}

static int starts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }

static void take(char *d, int max, const char *s) {
  int i = 0;
  while (s[i] && s[i] != '(' && s[i] != '-' && s[i] != ' ' && i < max - 1) { d[i] = s[i]; i++; }
  d[i] = 0;
}

int at_gmr(char *at, char *sdk, int max, uint32_t ready_ms, uint32_t timeout_ms) {
  at[0] = sdk[0] = 0;
  ln = 0;
  uint32_t t0 = esp_us();
  const char *l;
  if (ready_ms)
    while ((l = read_line(t0, ready_ms * 1000u)) != 0)
      if (starts(l, "ready")) break;
  // an empty line first: ends whatever the AT parser holds (the SYNC frames of a loader probe), its ERROR dropped
  esp_putc('\r'); esp_putc('\n');
  esp_wait_us(100000);
  esp_flush_rx();
  ln = 0;
  for (const char *s = "AT+GMR\r\n"; *s; s++) esp_putc((uint8_t) *s);
  t0 = esp_us();
  while ((l = read_line(t0, timeout_ms * 1000u)) != 0) {
    if (starts(l, "AT version:")) take(at, max, l + 11);
    else if (starts(l, "SDK version:")) take(sdk, max, l + 12);
    else if (starts(l, "OK")) break;
    else if (starts(l, "ERROR")) return -1;
  }
  return at[0] ? 0 : -1;
}

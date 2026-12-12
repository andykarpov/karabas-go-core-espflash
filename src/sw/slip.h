// SLIP framing of the ESP8266 loader (docs/PROTOCOL.md): C0 ... C0, C0 -> DB DC, DB -> DB DD inside.
#pragma once
#include <stdint.h>

#ifndef SLIP_MAX
#define SLIP_MAX 1100   // the longest frame taken (a reply of the ROM / stub is far shorter); model_pty: larger
#endif

int slip_encode(const uint8_t *in, int n, uint8_t *out);   // out needs 2 n + 2; returns its length

typedef struct {
  uint8_t buf[SLIP_MAX];
  int n;          // bytes of the frame so far
  int in_frame;   // a C0 has been seen (every C0 ends a frame and starts the next one)
  int esc;        // the last byte was DB
  int over;       // the frame grew past SLIP_MAX or had a bad escape: dropped at its end
  int ready;      // buf holds a complete frame (the next feed starts over)
} slip_rx_t;

void slip_rx_init(slip_rx_t *r);
int slip_feed(slip_rx_t *r, uint8_t c);   // 1: a frame is complete in buf[0..n) (valid until the next feed)

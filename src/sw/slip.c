#include "slip.h"

int slip_encode(const uint8_t *in, int n, uint8_t *out) {
  int k = 0;
  out[k++] = 0xC0;
  for (int i = 0; i < n; i++) {
    if (in[i] == 0xC0) { out[k++] = 0xDB; out[k++] = 0xDC; }
    else if (in[i] == 0xDB) { out[k++] = 0xDB; out[k++] = 0xDD; }
    else out[k++] = in[i];
  }
  out[k++] = 0xC0;
  return k;
}

void slip_rx_init(slip_rx_t *r) { r->n = 0; r->in_frame = 0; r->esc = 0; r->over = 0; r->ready = 0; }

int slip_feed(slip_rx_t *r, uint8_t c) {
  if (r->ready) { r->ready = 0; r->n = 0; }
  if (c == 0xC0) {
    // the end of a frame and the start of the next: bytes between two frames (the boot log, noise) make a frame
    // of their own that the reply parser rejects, and the real frame after it is still caught whole
    int done = r->in_frame && r->n > 0 && !r->over && !r->esc;
    r->in_frame = 1; r->esc = 0; r->over = 0;
    if (done) r->ready = 1; else r->n = 0;
    return done;
  }
  if (!r->in_frame || r->over) return 0;
  if (r->esc) {
    r->esc = 0;
    if (c == 0xDC) c = 0xC0;
    else if (c == 0xDD) c = 0xDB;
    else { r->over = 1; return 0; }
  } else if (c == 0xDB) { r->esc = 1; return 0; }
  if (r->n >= SLIP_MAX) { r->over = 1; return 0; }
  r->buf[r->n++] = c;
  return 0;
}

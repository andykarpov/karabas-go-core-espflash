// MD5 (RFC 1321) for the check of the patched boot image against SPI_FLASH_MD5 of the stub.
#pragma once
#include <stdint.h>

typedef struct { uint32_t h[4], n; uint8_t buf[64]; } md5_t;
void md5_init(md5_t *m);
void md5_add(md5_t *m, const uint8_t *d, uint32_t len);
void md5_done(md5_t *m, uint8_t out[16]);

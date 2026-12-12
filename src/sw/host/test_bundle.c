// test_bundle: bundle.c reads roms/esp.bin (mkbundle.py) back: every entry found, the version text, a miss.
#include <stdio.h>
#include <string.h>
#include "../bundle.h"

int host_bundle_load(const char *path);

int main(int argc, char **argv) {
  if (argc != 2 || host_bundle_load(argv[1])) { printf("test_bundle: no bundle\n"); return 1; }
  static const char *names[] = { "boot", "user1_1024", "user1_2048", "init_data", "blank", "stub_text", "stub_data",
                                 "stub_meta", "version" };
  bun_ent_t e;
  for (unsigned k = 0; k < sizeof names / sizeof names[0]; k++)
    if (bundle_find(names[k], &e)) { printf("test_bundle: FAIL %s missing\n", names[k]); return 1; }
  if (!bundle_find("boo", &e) || !bundle_find("user1_10245", &e)) { printf("test_bundle: FAIL a wrong name found\n"); return 1; }
  char v[32] = { 0 };
  bundle_find("version", &e);
  bundle_read(e.off, (uint8_t *) v, e.len);
  if (strcmp(v, "AT 1.7.6.0  SDK 3.0.6")) { printf("test_bundle: FAIL version '%s'\n", v); return 1; }
  bundle_find("stub_meta", &e);
  if (bundle_word(e.off) != 0x4010D004u) { printf("test_bundle: FAIL stub entry\n"); return 1; }
  bundle_find("boot", &e);
  if (e.len != 4080 || bundle_word(e.off) != 0x000003E9u) { printf("test_bundle: FAIL boot\n"); return 1; }
  printf("test_bundle: PASS\n");
  return 0;
}

#!/bin/sh
# The host tests of the ESP code (seconds): test_rom (slip.c, esp_rom.c against rom_model.c).
set -e
cd "$(dirname "$0")"
mkdir -p ../build/host
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -DHOST -o ../build/host/test_rom \
  test_rom.c rom_model.c ../slip.c ../esp_rom.c
../build/host/test_rom
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -DHOST -o ../build/host/test_bundle test_bundle.c ../bundle.c
../build/host/test_bundle ../../roms/esp.bin
python3 -I ../tools/test_mkbundle.py

#!/bin/sh
# Pins the writing side of the ROM model (FLASH_BEGIN with the ROM erase bug, FLASH_DATA, FLASH_END) with esptool:
# write_flash --no-stub of the 1 MB layout into the model on a pty; the flash must hold the parts, with no write
# outside an erased area. test_flash then checks flash.c against the same model. Seconds.
set -e
cd "$(dirname "$0")"
B=../build/host
mkdir -p $B/w
gcc -std=gnu11 -O1 -Wall -Wextra -DHOST -o $B/model_pty model_pty.c rom_model.c ../slip.c ../md5.c -lz -DSLIP_MAX=0x4100
ESPTOOL=${ESPTOOL:-/opt/esptool/esptool.py}
PY=${PY:-$(for p in python3 $HOME/.platformio/penv/bin/python3 $HOME/.venvs/litex/bin/python3; do $p -c "import serial" 2>/dev/null && { echo $p; break; }; done)}
python3 -I ../tools/unbundle.py ../../roms/esp.bin $B/w
$B/model_pty 1440D8 $B/w/flash.bin > $B/pty.txt &
PID=$!
trap 'kill $PID 2>/dev/null' EXIT
sleep 0.3
PTY=$(head -1 $B/pty.txt)
$PY "$ESPTOOL" --chip esp8266 --no-stub --before no_reset --after no_reset -p "$PTY" write_flash -fm dio -fs 1MB -ff keep \
  0x0 $B/w/boot 0x1000 $B/w/user1_1024 0xFB000 $B/w/blank 0xFC000 $B/w/init_data 0xFE000 $B/w/blank 2>&1 | grep -E "Wrote|rror|Warn" || true
sleep 1.5
python3 -I - $B/w <<'PY'
import sys
d = sys.argv[1]
f = open(d + '/flash.bin', 'rb').read()
err = open(d + '/flash.bin.err').read().split()
ok = err[0] == '0'
boot = bytearray(open(d + '/boot', 'rb').read()); boot[2] = 2; boot[3] = 0x20
for name, a, data in (('boot', 0, bytes(boot)), ('user1_1024', 0x1000, None), ('blank', 0xFB000, None),
                      ('init_data', 0xFC000, None), ('blank', 0xFE000, None)):
    data = data or open(d + '/' + name, 'rb').read()
    if f[a:a + len(data)] != data: print('esptool_write_check: %s @%x differs' % (name, a)); ok = False
print('model write errors %s, blocks %s' % (err[0], err[1]))
print('esptool_write_check: ' + ('PASS' if ok else 'FAIL')); sys.exit(0 if ok else 1)
PY

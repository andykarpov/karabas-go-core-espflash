#!/bin/sh
# Pins the ROM loader model (rom_model.c) with an independent client: esptool (no stub, no reset) talks to it on a
# pty and must read the model's chip, MAC and flash id. Seconds.
set -e
cd "$(dirname "$0")"
B=../build/host
mkdir -p $B
gcc -std=gnu11 -O1 -Wall -Wextra -DHOST -o $B/model_pty model_pty.c rom_model.c ../slip.c ../md5.c -lz -DSLIP_MAX=0x4100
ESPTOOL=${ESPTOOL:-/opt/esptool/esptool.py}
# a python with pyserial (the system one has none here): PY=... to override
PY=${PY:-$(for p in python3 $HOME/.platformio/penv/bin/python3 $HOME/.venvs/litex/bin/python3; do $p -c "import serial" 2>/dev/null && { echo $p; break; }; done)}
$B/model_pty 1640EF > $B/pty.txt &
PID=$!
trap 'kill $PID 2>/dev/null' EXIT
sleep 0.3
PTY=$(head -1 $B/pty.txt)
run() { $PY "$ESPTOOL" --chip esp8266 --no-stub --before no_reset --after no_reset -p "$PTY" "$@" 2>&1; }
OUT=$(run read_mac; run flash_id)
echo "$OUT" | grep -E "Chip is|MAC:|Manufacturer|Device|Detected flash size|rror" || true
fail=0
echo "$OUT" | grep -q "MAC: 18:fe:34:12:34:56" || { echo "esptool_check: MAC differs"; fail=1; }
echo "$OUT" | grep -q "Manufacturer: ef" || { echo "esptool_check: manufacturer differs"; fail=1; }
echo "$OUT" | grep -q "Device: 4016" || { echo "esptool_check: device differs"; fail=1; }
echo "$OUT" | grep -q "Detected flash size: 4MB" || { echo "esptool_check: size differs"; fail=1; }
[ $fail = 0 ] && echo "esptool_check: PASS" || { echo "$OUT" | tail -20; exit 1; }

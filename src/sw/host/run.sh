#!/bin/sh
# The frames of the screens (host build of the program, a fake board): out/<scenario>.png and out/sheet.png. Seconds.
set -e
cd "$(dirname "$0")"
mkdir -p out
SRCS="../main.c ../scr.c ../util.c ../ui.c ../detect.c ../flash.c ../at.c ../esp_rom.c ../slip.c ../bundle.c host.c rom_model.c ../md5.c"
gcc -DHOST -O1 -Wall -Wno-unused-result -I.. -o out/host $SRCS -lz
S="${S:-found_go found_minig minig_nowire no_module at_silent flash_512k flash_unknown esp8285 searching down_stub nowire_go flashing flash_done flash_cut flash_oldver stub_flashing stub_done stub_md5}"
fail=0
for s in $S; do
  ./out/host $s out/$s.state || fail=1
  python3 ../tools/frame_model.py out/$s.state ../../roms out/$s.ppm
done
python3 - $S <<'PY'
import sys
from PIL import Image, ImageDraw
names = sys.argv[1:]
cols = min(3, len(names))
rows = (len(names) + cols - 1) // cols
sheet = Image.new("RGB", (cols * 800, rows * 620), (40, 40, 40))
d = ImageDraw.Draw(sheet)
for i, n in enumerate(names):
    im = Image.open(f"out/{n}.ppm")
    im.save(f"out/{n}.png")
    x, y = (i % cols) * 800, (i // cols) * 620
    sheet.paste(im, (x, y + 20))
    d.text((x + 6, y + 4), n, fill=(255, 255, 0))
sheet.save("out/sheet.png")
PY
echo "host: out/sheet.png"
[ $fail = 0 ] && echo "host: all scenarios pass" || { echo "host: FAIL"; exit 1; }

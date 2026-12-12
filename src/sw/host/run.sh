#!/bin/sh
# The frames of the screens (host build of the program, a fake board): out/<scenario>.png and out/sheet.png. Seconds.
set -e
cd "$(dirname "$0")"
mkdir -p out
SRCS="../main.c ../scr.c ../util.c host.c"
gcc -DHOST -O1 -Wall -Wno-unused-result -I.. -o out/host $SRCS
S="${S:-empty}"
for s in $S; do
  ./out/host $s out/$s.state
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

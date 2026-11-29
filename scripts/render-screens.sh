#!/bin/sh
# Draws the box's screens to pictures, without the device (see tools/render_screens.cpp).
# Needs g++, and Python with Pillow for the contact sheet. ArduinoJson and the
# other libraries come from PlatformIO's desktop build folder, so run
# `pio run -e desktop` once first, or pass ARDUINOJSON=<path to ArduinoJson/src>.
set -e
cd "$(dirname "$0")/.."
OUT=render-out
mkdir -p "$OUT"
AJ="${ARDUINOJSON:-$(find .pio/libdeps/desktop -type d -path '*ArduinoJson/src' | head -1)}"
g++ -std=gnu++17 -O1 -w -I lib/app/src -I lib/hal/src -I lib/fakes/src -I lib/telegram/src -I lib/platform_desktop/src \
    -I "$AJ" tools/render_screens.cpp lib/platform_desktop/src/platform/desktop/PixelCanvas.cpp \
    lib/platform_desktop/src/platform/desktop/PixelFontData.cpp $(find lib/app/src lib/telegram/src -name '*.cpp') \
    -o "$OUT/render"
rm -f "$OUT"/*.ppm
"$OUT/render" "$OUT"
python3 - "$OUT" <<'PY'
import glob, sys
from PIL import Image
out = sys.argv[1]
files = sorted(glob.glob(out + "/*.ppm"))
ims = [Image.open(f).resize((640, 480), Image.NEAREST) for f in files]
cols = 3
rows = (len(ims) + cols - 1) // cols
sheet = Image.new("RGB", (cols * 660, rows * 500), (255, 255, 255))
for i, im in enumerate(ims):
    sheet.paste(im, ((i % cols) * 660, (i // cols) * 500))
    im.save(files[i][:-4] + ".png")
sheet.save(out + "/sheet.png")
print("Wrote", out + "/sheet.png")
PY

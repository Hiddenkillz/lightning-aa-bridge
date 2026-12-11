#!/bin/bash
# Regenerate docs/screenshots/*.png from the real UI code (tests/screenshots.cpp), in a release configuration (no AA_BRIDGE_DEBUG_SENSORS).
# Needs g++ and python3 with Pillow. Usage: tools/gen-screenshots.sh   (run from anywhere)
set -euo pipefail
cd "$(dirname "$0")/.."
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
g++ -std=c++17 -O1 -pthread -Isrc -Isrc/ui tests/screenshots.cpp src/ui/Menu.cpp src/ui/Gfx.cpp src/ui/FontData.cpp src/ui/IconData.cpp \
    src/ui/Placeholder.cpp src/ui/PlaceholderData.cpp -o "$TMP/screenshots"
"$TMP/screenshots" 1042 1080 "$TMP" >/dev/null       # the vehicle's window (15.5" screen): every page
"$TMP/screenshots" 1280 720 "$TMP" >/dev/null        # 720p: the key ones
mkdir -p docs/screenshots
rm -f docs/screenshots/*.png
python3 - "$TMP" docs/screenshots <<'EOF'
import sys, glob, os
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
for p in sorted(glob.glob(os.path.join(src, "*.ppm"))):
    out = os.path.join(dst, os.path.basename(p)[:-4] + ".png")
    Image.open(p).convert("RGB").save(out, optimize=True)    # no metadata chunks
    print(out)
EOF

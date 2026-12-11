#!/usr/bin/env bash
# Builds the files of a release into dist/:
#   Pult-<version>.bin            the app alone, for launchers (M5Launcher, Bruce...) and OTA
#   Pult-<version>-full.bin       the whole flash from 0x0, for M5Burner / esptool / web flashers
#   pult-db.zip                   the remote database: unzip to the root of the SD card
#
#   tools/release.sh [Flipper-IRDB checkout]
#
# Without a checkout, Flipper-IRDB is cloned into dist/ir. Needs PlatformIO (pio), git, python3, zip.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
PIO=${PIO:-pio}
command -v "$PIO" >/dev/null || PIO=$HOME/.local/bin/pio

VERSION=$(sed -n 's/.*-DPULT_VERSION=\\"\(.*\)\\".*/\1/p' firmware/platformio.ini)
[ -n "$VERSION" ] || { echo "no PULT_VERSION in firmware/platformio.ini" >&2; exit 1; }
mkdir -p dist

# ---- firmware
(cd firmware && "$PIO" run)
B=firmware/.pio/build/cardputer
BOOT_APP0=$(ls "$HOME"/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin)
cp "$B/firmware.bin" "dist/Pult-$VERSION.bin"
"$PIO" pkg exec --package platformio/tool-esptoolpy -- esptool.py --chip esp32s3 merge_bin \
  -o "$ROOT/dist/Pult-$VERSION-full.bin" --flash_mode keep --flash_freq keep --flash_size 8MB \
  0x0 "$ROOT/$B/bootloader.bin" 0x8000 "$ROOT/$B/partitions.bin" 0xe000 "$BOOT_APP0" 0x10000 "$ROOT/$B/firmware.bin"

# ---- database
IR=${1:-}
if [ -z "$IR" ]; then
  IR=dist/ir/Flipper-IRDB
  [ -d "$IR" ] || git clone --depth 1 https://github.com/Lucaslhm/Flipper-IRDB.git "$IR"
fi
IRDB_COMMIT=$(git -C "$IR" rev-parse --short HEAD 2>/dev/null || echo unknown)
# mkdb.py wants the folder that holds Flipper-IRDB/
SRC=$(mktemp -d)
ln -s "$(realpath "$IR")" "$SRC/Flipper-IRDB"
rm -rf dist/sdcard
python3 tools/mkdb.py "$SRC" dist/sdcard/pult | head -14
rm -rf "$SRC"
cat > dist/sdcard/pult/ABOUT.txt <<EOF
Remote database of Pult $VERSION (https://github.com/pitkadev/pult).
Keep this folder as /pult on the SD card. Your saved remotes are in my.tsv here.

Built by tools/mkdb.py from Flipper-IRDB (https://github.com/Lucaslhm/Flipper-IRDB),
commit $IRDB_COMMIT, released under CC0 1.0.
EOF
rm -f dist/pult-db.zip
(cd dist/sdcard && zip -qr9 ../pult-db.zip pult)

(cd dist && sha256sum "Pult-$VERSION.bin" "Pult-$VERSION-full.bin" pult-db.zip > SHA256SUMS.txt)
ls -la dist

#!/usr/bin/env bash
# Generates the binaries of a version in ../flash/
#   tools/release.sh 0.3.1      -> flash/sunny-rosto-0.3.1-app.bin (+ merged)
# The version lives in platformio.ini (SUNNY_FW_VERSION); this script changes it, builds, and packages.
set -euo pipefail
V="${1:?usage: release.sh <version a.b.c>}"
[[ "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "invalid version: $V"; exit 1; }
cd "$(dirname "$0")/.."
export PATH="${PIOENV:-/workspace/tools/pioenv}/bin:$HOME/.platformio/penv/bin:$PATH"
sed -i -E "s/-DSUNNY_FW_VERSION=\\\\\"[^\\\\]*\\\\\"/-DSUNNY_FW_VERSION=\\\\\"$V\\\\\"/" platformio.ini
grep -q "SUNNY_FW_VERSION=\\\\\"$V\\\\\"" platformio.ini || { echo "could not change the version in platformio.ini"; exit 1; }
pio run >/tmp/sunny-build-$V.log 2>&1 || { tail -30 /tmp/sunny-build-$V.log; exit 1; }
B=.pio/build/sunny-face
OUT=../flash
mkdir -p "$OUT"
cp "$B/firmware.bin" "$OUT/sunny-rosto-$V-app.bin"
BA=~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin
cp "$BA" "$OUT/boot_app0.bin"
python3 ~/.platformio/packages/tool-esptoolpy/esptool.py --chip esp32s3 merge_bin -o "$OUT/sunny-rosto-$V-merged.bin" \
  --flash_mode keep --flash_freq keep --flash_size keep \
  0x0 "$B/bootloader.bin" 0x8000 "$B/partitions.bin" 0xe000 "$BA" 0x10000 "$B/firmware.bin" >/dev/null
strings "$OUT/sunny-rosto-$V-app.bin" | grep -x "$V" >/dev/null || { echo "version $V not found in the binary"; exit 1; }
(cd "$OUT" && sha256sum "sunny-rosto-$V-app.bin" "sunny-rosto-$V-merged.bin")

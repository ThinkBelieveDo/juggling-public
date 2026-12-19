#!/usr/bin/env bash
# Builds the display's firmware and an ESP Web Tools manifest for a browser installer.
# Usage: tools/release.sh 1.0.0   (output in dist/, or set OUT=/some/folder)
set -euo pipefail
version="${1:?usage: tools/release.sh VERSION}"
here="$(cd "$(dirname "$0")/.." && pwd)"
out="${OUT:-$here/dist}"
env=nmtv154
pio="${PIO:-pio}"

cd "$here"
$pio run -e "$env"
build=".pio/build/$env"
# A personal key must never ship inside a public download.
if strings "$build/firmware.bin" | grep -qE 'jgl_[A-Za-z0-9_-]{16,}'; then
    echo "ERROR: the firmware contains something that looks like an API key" >&2
    exit 1
fi
boot_app0="$(find "${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/framework-arduinoespressif32" -name boot_app0.bin | head -1)"
mkdir -p "$out"
cp "$build/bootloader.bin" "$build/partitions.bin" "$build/firmware.bin" "$out/"
cp "$boot_app0" "$out/boot_app0.bin"
# Separate parts, not one merged file: an update then leaves the saved Wi-Fi and key alone.
cat > "$out/manifest.json" <<JSON
{
  "name": "Juggling desk display",
  "version": "$version",
  "new_install_prompt_erase": true,
  "new_install_improv_wait_time": 0,
  "builds": [
    {
      "chipFamily": "ESP32",
      "parts": [
        { "path": "bootloader.bin?v=$version", "offset": 4096 },
        { "path": "partitions.bin?v=$version", "offset": 32768 },
        { "path": "boot_app0.bin?v=$version", "offset": 57344 },
        { "path": "firmware.bin?v=$version", "offset": 65536 }
      ]
    }
  ]
}
JSON
echo "Version $version is in $out"

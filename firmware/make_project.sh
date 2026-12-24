#!/usr/bin/env bash
# Builds a ready-to-compile project folder from esp-matter's light example + our main/.
# Usage: source esp-idf/export.sh && source esp-matter/export.sh && ./make_project.sh [dest]
set -euo pipefail
: "${ESP_MATTER_PATH:?Run 'source esp-matter/export.sh' first}"
HERE="$(cd "$(dirname "$0")" && pwd)"
DEST="${1:-$HERE/../rx-matter-build}"
if [ -e "$DEST" ]; then
  echo "$DEST already exists; remove it yourself or pass another folder" >&2
  exit 1
fi
cp -r "$ESP_MATTER_PATH/examples/light" "$DEST"
rm -r "$DEST/main"
cp -r "$HERE/main" "$DEST/main"
# append our settings to every defaults file, so target-specific ones can't override them
for f in "$DEST"/sdkconfig.defaults "$DEST"/sdkconfig.defaults.*; do
  [ -f "$f" ] && cat "$HERE/sdkconfig.rx.defaults" >> "$f"
done
# chip-specific settings (e.g. sdkconfig.rx.defaults.esp32c6) go last, so they win
for f in "$HERE"/sdkconfig.rx.defaults.*; do
  [ -f "$f" ] && cat "$f" >> "$DEST/sdkconfig.defaults.${f##*.}"
done
echo "Project ready in $DEST"
echo "Next: cd $DEST && idf.py set-target esp32c6 && idf.py erase-flash flash monitor   (ESP32-C5: esp32c5)"

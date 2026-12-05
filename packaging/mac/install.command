#!/bin/bash
# Kanna installer for macOS: copies the plug-ins into your user plug-in folders (no admin password needed).
cd "$(dirname "$0")" || exit 1
VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"

if [ ! -d "Kanna.vst3" ] || [ ! -d "Kanna.component" ]; then
    echo "[FAIL] Kanna.vst3 / Kanna.component not found next to this script."
    read -n 1 -s -r -p "Press any key to close"; echo
    exit 1
fi

mkdir -p "$VST3_DIR" "$AU_DIR"
rm -rf "$VST3_DIR/Kanna.vst3" "$AU_DIR/Kanna.component"
cp -R "Kanna.vst3" "$VST3_DIR/" && cp -R "Kanna.component" "$AU_DIR/"

# Files downloaded from the internet are quarantined by macOS (the plug-ins are not notarized).
xattr -dr com.apple.quarantine "$VST3_DIR/Kanna.vst3" "$AU_DIR/Kanna.component" 2>/dev/null
# Let macOS re-read the list of Audio Units.
killall -9 AudioComponentRegistrar 2>/dev/null

if [ -d "$VST3_DIR/Kanna.vst3" ] && [ -d "$AU_DIR/Kanna.component" ]; then
    echo "[OK] Installed:"
    echo "  $VST3_DIR/Kanna.vst3"
    echo "  $AU_DIR/Kanna.component"
    echo "Restart Studio One / Logic. Look for Kanna (vendor: Osamuyuu)."
else
    echo "[FAIL] Copy failed."
fi
read -n 1 -s -r -p "Press any key to close"; echo

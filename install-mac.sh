#!/bin/bash
# Kanna for macOS: download the latest release and install it for the current user (no admin password).
#   curl -fsSL https://raw.githubusercontent.com/Osamuyuu/kanna/main/install-mac.sh | bash
# Files downloaded with curl are not quarantined by macOS, so Gatekeeper does not block the plug-ins.
set -e
URL="https://github.com/Osamuyuu/kanna/releases/latest/download/Kanna-mac.zip"
VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "Downloading Kanna..."
curl -fsSL "$URL" -o "$TMP/Kanna-mac.zip"
ditto -x -k "$TMP/Kanna-mac.zip" "$TMP"

mkdir -p "$VST3_DIR" "$AU_DIR"
rm -rf "$VST3_DIR/Kanna.vst3" "$AU_DIR/Kanna.component"
cp -R "$TMP/Kanna-mac/Kanna.vst3" "$VST3_DIR/"
cp -R "$TMP/Kanna-mac/Kanna.component" "$AU_DIR/"
xattr -dr com.apple.quarantine "$VST3_DIR/Kanna.vst3" "$AU_DIR/Kanna.component" 2>/dev/null || true
killall -9 AudioComponentRegistrar 2>/dev/null || true

echo "[OK] Kanna installed:"
echo "  $VST3_DIR/Kanna.vst3"
echo "  $AU_DIR/Kanna.component"
for f in /Library/Audio/Plug-Ins/VST3/Kanna.vst3 /Library/Audio/Plug-Ins/Components/Kanna.component; do
    if [ -e "$f" ]; then
        echo "Note: an older copy is also in $f - remove it with:  sudo rm -rf \"$f\""
    fi
done
echo "Restart Studio One / Logic."

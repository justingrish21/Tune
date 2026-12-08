#!/bin/bash
# Updates Tune on a Mac to the latest GitHub release in one step:
# downloads the Mac build, quits Tune if it's running, replaces /Applications/Tune.app,
# clears the download quarantine flag and opens the new version.
#
#   curl -fsSL https://raw.githubusercontent.com/justingrish21/Tune/main/scripts/update-mac.sh | bash

set -euo pipefail

REPO="justingrish21/Tune"
ASSET="Tune-macos-intel.zip"
APP="/Applications/Tune.app"
URL="https://github.com/${REPO}/releases/latest/download/${ASSET}"

work="$(mktemp -d -t tune-update)"
trap 'rm -rf "$work"' EXIT

echo "Downloading the latest Tune release..."
curl -fL --progress-bar -o "$work/$ASSET" "$URL"

echo "Unpacking..."
ditto -x -k "$work/$ASSET" "$work/unpacked"
new_app="$(find "$work/unpacked" -maxdepth 3 -name "Tune.app" -type d | head -n 1)"

if [ -z "$new_app" ]; then
    echo "The download doesn't contain Tune.app; nothing was changed." >&2
    exit 1
fi

version="$(defaults read "$new_app/Contents/Info" CFBundleShortVersionString 2>/dev/null || echo "?")"

if pgrep -xq Tune; then
    echo "Quitting Tune (it will ask about unsaved changes)..."
    osascript -e 'tell application "Tune" to quit' >/dev/null 2>&1 || true

    # Wait up to two minutes, so there's time to answer a "Save changes?" prompt.
    for _ in $(seq 1 240); do
        pgrep -xq Tune || break
        sleep 0.5
    done

    if pgrep -xq Tune; then
        echo "Tune is still open (perhaps the quit was cancelled). Quit it, then run this again." >&2
        exit 1
    fi
fi

echo "Installing Tune $version into /Applications..."
if [ -w "/Applications" ] && { [ ! -e "$APP" ] || [ -w "$APP" ]; }; then
    rm -rf "$APP"
    ditto "$new_app" "$APP"
    xattr -dr com.apple.quarantine "$APP" 2>/dev/null || true
else
    echo "(Your password is needed to write to /Applications.)"
    sudo rm -rf "$APP"
    sudo ditto "$new_app" "$APP"
    sudo xattr -dr com.apple.quarantine "$APP" 2>/dev/null || true
fi

echo "Opening Tune $version..."
open "$APP"

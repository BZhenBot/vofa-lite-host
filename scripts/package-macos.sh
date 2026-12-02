#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build="$root/build"
dist="$root/dist"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --config Release --parallel
cmake --install "$build" --config Release --prefix "$stage"

app="$stage/VOFA Lite Host.app"
mkdir -p "$app/Contents/MacOS"
cp "$stage/vofa_lite_host" "$app/Contents/MacOS/vofa_lite_host"
cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleIdentifier</key>
    <string>org.vofalite.host</string>
    <key>CFBundleName</key>
    <string>VOFA Lite Host</string>
    <key>CFBundleExecutable</key>
    <string>launch</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleVersion</key>
    <string>1</string>
</dict>
</plist>
PLIST
cat > "$app/Contents/MacOS/launch" <<'LAUNCH'
#!/bin/bash
set -eu
executable="$(cd "$(dirname "$0")" && pwd)/vofa_lite_host"
data="$HOME/Library/Application Support/VOFA Lite Host"
mkdir -p "$data"
cd "$data"
exec "$executable" "$@"
LAUNCH
chmod +x "$app/Contents/MacOS/launch"
plutil -lint "$app/Contents/Info.plist"

mkdir -p "$dist"
cp "$stage/vofa_lite_host" "$dist/"
ditto "$app" "$dist/VOFA Lite Host.app"
tar -czf "$dist/vofa-lite-host-macos.tar.gz" -C "$stage" vofa_lite_host "VOFA Lite Host.app"

#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
bundle="$PWD/mac-ble-mic/.build/S3 Touch BLE Mic.app"
mkdir -p "$bundle/Contents/MacOS"
cat > "$bundle/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>S3TouchBLEMic</string>
<key>CFBundleIdentifier</key><string>local.s3touch.blemic</string>
<key>CFBundleName</key><string>S3 Touch BLE Mic</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>0.1.0</string>
<key>CFBundleVersion</key><string>1</string>
<key>LSUIElement</key><true/>
<key>NSBluetoothAlwaysUsageDescription</key>
<string>Receives encrypted BLE IMA ADPCM audio and HID shortcuts from VoiceDial ESP32-S3.</string>
</dict></plist>
PLIST
clang -O2 -std=c11 -Iinclude -c mac-ble-mic/AudioRing.c -o mac-ble-mic/.build/AudioRing.o
swiftc -O -Iinclude -Xcc -Iinclude -import-objc-header mac-ble-mic/AudioRing.h \
  mac-ble-mic/main.swift mac-ble-mic/DashboardFeed.swift mac-ble-mic/.build/AudioRing.o \
  -o "$bundle/Contents/MacOS/S3TouchBLEMic"
codesign --force --sign - "$bundle"

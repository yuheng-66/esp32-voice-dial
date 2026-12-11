#!/bin/sh
set -eu
cd "$(dirname "$0")"
label=local.s3touch.blemic
scope="gui/$(id -u)"
source="$PWD/.build/S3 Touch BLE Mic.app"
target="$HOME/Applications/S3 Touch BLE Mic.app"
agent="$HOME/Library/LaunchAgents/$label.plist"
logs="$HOME/Library/Logs/S3TouchBLEMic"

test -x "$source/Contents/MacOS/S3TouchBLEMic"
codesign --verify --strict "$source"
mkdir -p "$HOME/Applications" "$HOME/Library/LaunchAgents" "$logs"
if [ -e "$target" ]; then
  existing="$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$target/Contents/Info.plist")"
  test "$existing" = "$label"
fi
if [ -e "$agent" ]; then
  existing="$(/usr/libexec/PlistBuddy -c 'Print ProgramArguments:0' "$agent")"
  test "$existing" = "$target/Contents/MacOS/S3TouchBLEMic"
fi
if launchctl print "$scope/$label" >/dev/null 2>&1; then
  launchctl bootout "$scope/$label"
fi
ditto "$source" "$target"
plutil -create xml1 "$agent"
plutil -insert Label -string "$label" "$agent"
plutil -insert ProgramArguments -json '[]' "$agent"
plutil -insert ProgramArguments.0 -string "$target/Contents/MacOS/S3TouchBLEMic" "$agent"
plutil -insert RunAtLoad -bool YES "$agent"
plutil -insert ProcessType -string Background "$agent"
plutil -insert StandardOutPath -string "$logs/receiver.log" "$agent"
plutil -insert StandardErrorPath -string "$logs/errors.log" "$agent"
chmod 600 "$agent"
launchctl bootstrap "$scope" "$agent"
launchctl print "$scope/$label" | awk '/state =|pid =/'

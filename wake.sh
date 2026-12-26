#!/usr/bin/env bash
set -euo pipefail

MAC="${1:-}"
CHAR_UUID="6e400002-b5a3-f393-e0a9-e50e24dcca9e"

bluetoothctl power on >/dev/null 2>&1 || true

if [[ -z "$MAC" ]]; then
  bluetoothctl --timeout 5 scan on >/dev/null 2>&1 || true
  MAC="$(bluetoothctl devices | awk '/ESP32S3_WAKE/ {print $2; exit}')"
fi

[[ -n "$MAC" ]] || exit 1

{
  echo "connect $MAC"
  sleep 2
  echo "menu gatt"
  echo "select-attribute $CHAR_UUID"
  echo "write \"0x57 0x41 0x4b 0x45\""
  sleep 1
  echo "disconnect $MAC"
  echo "quit"
} | bluetoothctl >/dev/null 2>&1

#!/usr/bin/env bash
# Copies u1-gui into a checkout of paxx12's extended firmware, as a mod. Run it again after every change of u1-gui.
#
# usage: packaging/paxx12/install.sh FIRMWARE_DIRECTORY [PROGRAM]

set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"

if [[ $# -lt 1 || $# -gt 2 ]]; then
  echo "usage: $0 FIRMWARE_DIRECTORY [PROGRAM]"
  exit 1
fi

FIRMWARE="$1"
PROGRAM="${2:-$HERE/../../dist-arm64/u1-gui}"
MOD="$FIRMWARE/overlays/mods/u1gui"
OVERLAY="$MOD/71-app-u1-gui"

if [[ ! -f "$FIRMWARE/scripts/create_firmware.sh" || ! -d "$FIRMWARE/overlays/mods" ]]; then
  echo "Error: $FIRMWARE is not a checkout of the extended firmware."
  exit 1
fi
if [[ ! -d "$FIRMWARE/overlays/firmware-extended/69-app-helixscreen" ]]; then
  echo "Error: This firmware has no setting for the touchscreen that u1-gui could be added to. Is it up to date?"
  exit 1
fi
if [[ ! -f "$PROGRAM" ]]; then
  echo "Error: $PROGRAM does not exist. Build u1-gui for the printer first."
  exit 1
fi

# Files of an earlier version must not stay behind.
rm -rf "$OVERLAY"
mkdir -p "$MOD"
cp -r "$HERE/overlay/71-app-u1-gui" "$MOD/"
# Files from a Windows drive can have Windows line endings and any permissions.
find "$OVERLAY" -type f -exec sed -i 's/\r$//' {} +
find "$OVERLAY" -type d -exec chmod 755 {} +
find "$OVERLAY" -type f -exec chmod 644 {} +
chmod 755 "$OVERLAY"/scripts/*.sh
install -D -m 755 "$PROGRAM" "$OVERLAY/files/u1-gui"

echo "u1-gui is now the mod \"u1gui\". Build the firmware with:"
echo "  cd $FIRMWARE"
echo "  ./dev.sh make build PROFILE=extended-u1gui OUTPUT_FILE=firmware/U1_extended_u1gui.bin"

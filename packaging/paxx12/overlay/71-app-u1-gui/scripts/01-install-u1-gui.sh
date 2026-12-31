#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Puts the finished program into the firmware.

set -euo pipefail

if [[ -z "${CREATE_FIRMWARE:-}" ]]; then
  echo "Error: This script should be run within the create_firmware.sh environment."
  exit 1
fi

PROGRAM="$(dirname "$0")/../files/u1-gui"

if [[ ! -f "$PROGRAM" ]]; then
  echo "Error: $PROGRAM is missing. Run packaging/paxx12/install.sh from the u1-gui project first."
  exit 1
fi

# The printer has no compiler and may have other library versions, so only a complete program will do.
if ! file -b "$PROGRAM" | grep -q "ARM aarch64.*statically linked"; then
  echo "Error: $PROGRAM is not a static program for the printer:"
  file -b "$PROGRAM"
  exit 1
fi

install -D -m 755 "$PROGRAM" "$1/usr/local/bin/u1-gui"
chmod 755 "$1/usr/local/bin/u1-gui-update"

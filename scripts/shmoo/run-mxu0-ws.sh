#!/bin/bash
# Load and start the mxu0-ws MXU power image (build/mxu0-ws.elf) for an mhs-script shmoo point.
#
# Usage: scripts/shmoo/run-mxu0-ws.sh <clk_hz> <seconds>
#   Put this script's path in the GUI's "DUT run script" field. Build first: cmake --build build --target mxu-power
#   The image runs a fixed 12.0e9 cycles, so <seconds> must be at least 12.0e9 / clk_hz (120 at 100 MHz).
exec "$(dirname "$0")/run-mxu-power.sh" mxu0-ws "$1" "$2"

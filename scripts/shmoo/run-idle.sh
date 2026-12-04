#!/bin/bash
# Load and start idle (build/idle.elf): the power baseline, for an mhs-script shmoo point.
#
# Usage: scripts/shmoo/run-idle.sh <clk_hz> <seconds>
#   Same arguments as run.sh; put this script's path in the GUI's "DUT run script" field.
#   Build first: cmake --build build --target idle
REPO=$(cd "$(dirname "$0")/../.." && pwd)
exec "$REPO/scripts/shmoo/run.sh" "$1" "$2" "$REPO/build/idle.elf"

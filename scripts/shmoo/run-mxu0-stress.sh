#!/bin/bash
# Load and start mxu0-stress (build/mxu0-stress.elf) for an mhs-script shmoo point.
#
# Usage: scripts/shmoo/run-mxu0-stress.sh <clk_hz> <seconds>
#   Same arguments as run.sh; put this script's path in the GUI's "DUT run script" field.
#   Build first: cmake --build build --target mxu0-stress
REPO=$(cd "$(dirname "$0")/../.." && pwd)
exec "$REPO/scripts/shmoo/run.sh" "$1" "$2" "$REPO/build/mxu0-stress.elf"

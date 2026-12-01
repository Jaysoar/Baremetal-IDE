#!/bin/bash
# Load and start mxu-stress (build/mxu-stress.elf) for an mhs-script shmoo point.
#
# Usage: scripts/shmoo/run-mxu-stress.sh <clk_hz> <seconds>
#   Same arguments as run.sh; put this script's path in the GUI's "DUT run script" field.
#   Build first: cmake --build build --target mxu-stress
exec "$(cd "$(dirname "$0")/../.." && pwd)/scripts/shmoo/run.sh" "$1" "$2" \
  "$(cd "$(dirname "$0")/../.." && pwd)/build/mxu-stress.elf"

#!/bin/bash
# Load and start atlas-stress (build/atlas-stress.elf) for an mhs-script shmoo point.
#
# Usage: scripts/shmoo/run-atlas-stress.sh <clk_hz> <seconds>
#   Same arguments as run.sh; put this script's path in the GUI's "DUT run script" field.
#   Build first: cmake --build build --target atlas-stress
exec "$(cd "$(dirname "$0")/../.." && pwd)/scripts/shmoo/run.sh" "$1" "$2" \
  "$(cd "$(dirname "$0")/../.." && pwd)/build/atlas-stress.elf"

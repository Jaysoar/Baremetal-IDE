#!/bin/bash
# Load and start an MXU power image (build/<variant>.elf, made by `cmake --build build --target mxu-power`).
#
# Usage: scripts/shmoo/run-mxu-power.sh <variant> <clk_hz> <seconds>
#   Called by run-mxu0-ws.sh / run-mxu1-ws.sh, which take the GUI's <clk_hz> <seconds>.
#
# These images do a fixed amount of work (MXU_POWER_CYCLES Atlas cycles, 120 s at 100 MHz) rather than
# running for `seconds`. mhs-script stops waiting `seconds` + 5 s after the load, so a shorter test duration
# would always time out: refuse it here, before touching the chip.
set -e
MXU_POWER_CYCLES=12000000000  # kit plan.json model_cycles 11,999,630,113, rounded up
REPO=$(cd "$(dirname "$0")/../.." && pwd)
VARIANT=$1 CLK=$2 SECS=$3

if [ -z "$VARIANT" ] || [ -z "$CLK" ] || [ -z "$SECS" ]; then
  sed -n '4,5p' "$0"; exit 1
fi
NEED=$(( (MXU_POWER_CYCLES + CLK - 1) / CLK ))
if [ "$SECS" -lt "$NEED" ]; then
  echo "$VARIANT runs a fixed $MXU_POWER_CYCLES cycles: ${NEED} s at $CLK Hz. Set the test duration to at least $NEED s (got $SECS)." >&2
  exit 1
fi
exec "$REPO/scripts/shmoo/run.sh" "$CLK" "$SECS" "$REPO/build/$VARIANT.elf"

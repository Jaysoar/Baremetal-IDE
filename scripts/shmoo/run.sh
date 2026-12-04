#!/bin/bash
# Load a timed test onto the Penguin chip over JTAG and start it.
#
# Usage: scripts/shmoo/run.sh <clk_hz> <seconds> [elf]
#   clk_hz   actual SoC clock frequency; sets the UART baud divisor and the cycle count
#   seconds  how long the test loops before printing its result (0 = one pass)
#   elf      default: build/vec-mx-matmul.elf
#
# The ELF must define sys_clk_freq (glossy) and seconds (in .data). The result
# ("All tests passed" or "Test failed") arrives on UART0 at 115200 baud.
set -e
REPO=$(cd "$(dirname "$0")/../.." && pwd)
CLK=$1
SECS=$2
ELF=${3:-$REPO/build/vec-mx-matmul.elf}

if [ -z "$CLK" ] || [ -z "$SECS" ]; then
  sed -n '4,7p' "$0"; exit 1
fi

# The system nm reads RISC-V ELFs too (riscv64-unknown-elf-nm isn't on PATH on bwrc-lab02).
NM=$(command -v riscv64-unknown-elf-nm || command -v nm)
addr() { "$NM" "$ELF" | awk -v s="$1" '$3==s {print "0x"$1}'; }

FA=$(addr sys_clk_freq)
SA=$(addr seconds)

if [ -z "$FA" ] || [ -z "$SA" ]; then
  echo "$ELF has no sys_clk_freq or seconds symbol" >&2; exit 1
fi

# OpenOCD writes 32 bits at a time: low word, then high word.
w64() {
  printf 'mww %s 0x%08x; mww 0x%x 0x%08x; ' "$1" $(( $2 & 0xffffffff )) $(( $1 + 4 )) $(( $2 >> 32 ))
}

openocd -f "$REPO/platform/penguin/penguin.cfg" \
  -c "reset halt" -c "load_image $ELF" \
  -c "$(w64 $FA $CLK) $(w64 $SA $SECS)" \
  -c 'echo "sys_clk_freq=[read_memory '"$FA"' 64 1] seconds=[read_memory '"$SA"' 64 1]"' \
  -c "resume 0x08000000" -c shutdown

#!/usr/bin/env bash
# Load a scratchpad-only ELF into the penguin26 scratchpad over JTAG and start it, for a given PBUS clock.
#
#   ./load.sh <file.elf> <PBUS MHz> [iters] [cycles]
#       e.g.  penguin-workloads/load.sh penguin-workloads/bin/saturn/vec-strlen.elf 50
#             penguin-workloads/load.sh penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf 100 1000 0     # exactly 1000 loops
#             penguin-workloads/load.sh penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf 100 0 0        # forever
#             penguin-workloads/load.sh penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf 100 0 500000000 # 500M core cycles
#   [iters] [cycles] are for shmoo ELFs only (0 = no limit); left out = the built-in default
#   (iters 0, cycles 200,000,000). Addresses in bin/shmoo/SHMOO-CONTROL.txt.
#
# Steps (OpenOCD): reset halt (reset the chip and stop the core, as the test team does), load the ELF to 0x08000000,
# write the PBUS clock into the program's clock variable (so its UART divisor gives 115200 baud
# at that clock), then resume at 0x08000000. BootAddrReg is not used.
# The clock variable's address per ELF is in clk-addr.txt (name, address, width in bits):
#   Baremetal-IDE: glossy's uint64_t sys_clk_freq; Zephyr: uart_sifive_dev_cfg_0.sys_clk_freq (uint32).
# Read the chip UART (the board FTDI's second port) at 115200 8N1.
# Set OPENOCD to your OpenOCD binary if it is not on PATH (it needs the ftdi driver).
# Set OPENOCD_CFG to use another config, default: platform/penguin/penguin.cfg of this repo
# (it ends with "init", so the commands below need no -c init).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
elf="$1"; mhz="$2"
name="$(basename "$elf")"
read -r _ addr width < <(awk -v n="$name" '$1==n' "$here/bin/clk-addr.txt")
[ -n "${addr:-}" ] || { echo "no clock address for $name in clk-addr.txt" >&2; exit 1; }
hz=$((mhz * 1000000))
patch="mww $addr $hz"
[ "$width" = 64 ] && patch="$patch; mww $(printf '0x%x' $((addr + 4))) 0"
if [ $# -ge 3 ]; then
  read -r _ a_it a_cy _ < <(awk -v n="$name" '$1==n' "$here/bin/shmoo/SHMOO-CONTROL.txt")
  [ -n "${a_it:-}" ] || { echo "$name is not a shmoo ELF: no iters/cycles control" >&2; exit 1; }
  patch="$patch; mww $a_it $3; mww $(printf '0x%x' $((a_it + 4))) 0"
  if [ $# -ge 4 ]; then
    lo=$(( $4 & 0xffffffff )); hi=$(( $4 >> 32 ))
    patch="$patch; mww $a_cy $lo; mww $(printf '0x%x' $((a_cy + 4))) $hi"
  fi
fi
echo "loading $name, PBUS ${mhz} MHz -> clock variable @ $addr = $hz${3:+, iters=$3}${4:+, cycles=$4}"
"${OPENOCD:-openocd}" -f "${OPENOCD_CFG:-$here/../platform/penguin/penguin.cfg}" \
  -c "reset halt" \
  -c "load_image $elf" -c "verify_image $elf" \
  -c "$patch" \
  -c "resume 0x08000000" -c shutdown

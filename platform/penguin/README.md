# Penguin bringup notes

Penguin is the EE290 test chip, built from chipyard's `EE290TapeoutConfig`:
one Shuttle core (RV64, with Saturn vectors, VLEN 256) plus the Atlas
accelerator. These notes cover connecting to it over JTAG and running
programs from this repo on it.

## Quick start

```sh
# build (from the repo root)
cmake -S . -B build -D CMAKE_BUILD_TYPE=Debug -D CMAKE_TOOLCHAIN_FILE=./riscv-gcc.cmake -D CHIP=penguin
cmake --build build --target vec-mx-matmul

# reset the chip, load and run
openocd -f platform/penguin/penguin.cfg -c "reset halt" \
        -c "load_image build/vec-mx-matmul.elf" -c "verify_image build/vec-mx-matmul.elf" \
        -c "resume 0x08000000" -c shutdown

# watch the UART (linux)
screen /dev/ttyUSB1 115200

# watch the UART (mac)
screen /dev/cu.usbserial-101 115200
```

For GDB, run `openocd -f platform/penguin/penguin.cfg` and leave it running,
then `target extended-remote localhost:3333`. The telnet console is on
port 4444.

## Varying the Clock Frequency
One needs to first edit the `SYS_CLK_FREQ` and `MTIME_FREQ` in `platform/penguin/chip_config.h`. Then rerun `cmake --build build --target vec-mx-matmul`. This recompiles such that the new frequency is reflected in the program. 

The shmoo test in `apps/vec-mx-matmul/` doesn't need a rebuild: `scripts/shmoo/run.sh <clk_hz> <seconds>` loads `build/vec-mx-matmul.elf`, sets glossy's `sys_clk_freq` (which sets the UART baud divisor) and the run time over JTAG, and starts it. It prints `All tests passed` or `Test failed` on UART0 at 115200 baud.

## Hardware setup

USB-C → FT2232H on the carrier board → SODIMM → Penguin. There is no
FT-LINK: the FTDI is on the board. It has no EEPROM, so it enumerates as
`0403:6010`, "Dual RS232-HS", the same as an FT-LINK.

| FTDI pin | Use |
|---|---|
| Channel A, ADBUS0–3 | JTAG: TCK, TDI, TDO, TMS (standard MPSSE) |
| ACBUS0 | Penguin `jtag_reset`, active high. **Must be driven low.** |
| ACBUS1 | Chip reset, same as the board's reset button. Low = reset. |
| ACBUS2–7 | Unknown; left as inputs. They read high, probably the FT2232H's internal pull-ups. |
| Channel B | UART0, 115200 8N1 → `/dev/cu.usbserial-101` on macOS |

The board needs its clock input plugged in. On the bench it runs at
**30 MHz**, not the 500 MHz the chipyard config assumes.

## Memory map

These addresses come from the device tree embedded in the bootrom (dump
`0x10000`–`0x1FFFF` and look for the `d00dfeed` magic).

| Address | Device |
|---|---|
| `0x0000_0000` | Debug module |
| `0x0000_1000` | Boot address register |
| `0x0000_3000` | Error device |
| `0x0001_0000` | Bootrom (64 KiB); the hart idles in a WFI loop at `0x10038` |
| `0x0010_0000` | Clock gater |
| `0x0011_0000` | Tile reset setter (does not work, see below) |
| `0x0200_0000` | CLINT |
| `0x0300_0000` | Trace encoder; trace sink DMA at `0x0301_0000` |
| `0x0800_0000` | Scratchpad, 64 KiB, on MBUS: **the only RAM** |
| `0x0C00_0000` | PLIC (UART0 is interrupt 1) |
| `0x1002_0000` | UART0 (SiFive UART) |
| `0x4000_0000`, `0x8000_0000`, `0x8_8000_0000` | Behind serial-TL (bringup FPGA). Nothing answers without the FPGA. |

The timebase in the device tree is 500 kHz at the nominal 500 MHz, so
mtime ticks at pbus ÷ 1000 (30 kHz on the bench).

## Platform files

- `penguin.cfg`: OpenOCD config. Uses pre-0.11 command names so
  riscv-openocd 0.10.0+dev also reads it.
- `penguin.ld`: everything links into the first 60 KiB of the scratchpad.
  The top 4 KiB is left free for an OpenOCD work area, which is
  currently disabled. Stack 8 KiB, heap 8 KiB.
- `chip_config.h`: `SYS_CLK_FREQ` 30 MHz (the UART runs on pbus),
  `MTIME_FREQ` 30 kHz, addresses from the device tree.

## JTAG details

- IDCODE `0x00000001`, IR length 5. That's rocket-chip's default; the
  config doesn't set its own.
- DTM `dtmcs` = `0x00005071`: debug spec 0.13, abits = 7, idle = 5.
- One hart (hart 0, the Shuttle core), `misa = 0x800000000034112d`. The
  Atlas accelerator is added by a `SubsystemInjector`, not as a RISC-V
  tile, so it is not a hart.
- The debug module sits on CBUS, with system bus access, 8 data words and
  a 16-word program buffer.

## Resetting the chip

- **ACBUS1 / reset button**: the only thing that works. `penguin.cfg` sets
  it up as an open-drain `srst`, so OpenOCD's `reset`, `reset halt` and
  `reset run` pulse it. `reset halt` stops in the bootrom loop at
  `0x10038`, not at the reset vector.
- **`ndmreset` does nothing.** Chipyard never connects the debug module's
  `ndreset` output.
- **The tile reset setter (`0x110000`) ignores writes.** Its register is
  held in reset permanently (`TileResetSetter.scala:31` in chipyard), so
  it always reads 0.
- **Turning off the clock is not a reset.** All state freezes and carries
  on when the clock comes back. Reset also needs the clock running to
  take effect.
- **Reload the program after every reset.** The scratchpad keeps its
  contents across a reset, so `.data` still holds what the last run left
  there. Restarting hello without `load_image` trapped and set a garbage
  UART divisor.

## Pitfalls

1. **`sophialake.cfg` / `ft-link.cfg` don't work on Penguin.** They drive
   ACBUS0 high, which holds the JTAG controller in reset:
   `JTAG scan chain interrogation failed: all zeroes`. They also drive
   ACBUS1 and ACBUS3; on Penguin, ACBUS1 is the chip reset.
2. **`Debug Module did not become active. dmcontrol=0x0`.** The JTAG
   controller answers but the debug module doesn't. The clock isn't
   running or the chip is held in reset. Raw DMI accesses leave `dtmcs`
   busy (`0x5c71`).
3. **Never let OpenOCD run algorithms on the hart.** With a work area at
   `0x0800F000`, `verify_image` ran its checksum routine on the hart, and
   the hart stopped acknowledging halt requests (`dmcontrol=0x80000001`,
   `dmstatus=0x00030ca2`). Only a chip reset recovers it. Normal code runs
   from the scratchpad fine: a `j .` at `0x08000000` runs and halts
   cleanly. With no work area, `verify_image` prints "No working memory
   available" and verifies by reading memory back over JTAG instead.
4. **Don't open `/dev/cu.usbserial-100` (channel A).** It takes the
   interface OpenOCD needs:
   `libusb_claim_interface() failed with LIBUSB_ERROR_ACCESS`.
5. **A detached `screen` still holds the UART.** If `screen` gets "resource
   busy", run `lsof /dev/cu.usbserial-101` and `screen -ls`.
6. **The FTDI buffers UART output while the port is closed.** You get a
   burst of old lines when you open it, and a run of NULs from while the
   chip was off or in reset.
7. **"Failed to read priv register"** while the hart is running is
   harmless. OpenOCD reads memory through system bus access and complains
   about a CSR it can't read.

## Debugging recipes

**Measure the clock.** mtime counts pbus ÷ 1000, and you can read it over
system bus access while the hart runs. `mcycle` is no good: it counted
far less than the clock while the hart sat in the bootrom WFI loop.

```tcl
set t0 [clock microseconds]; set m0 [read_memory 0x0200bff8 32 1]
sleep 10000
set t1 [clock microseconds]; set m1 [read_memory 0x0200bff8 32 1]
echo "pbus ~ [expr {($m1 - $m0) / (($t1 - $t0) / 1e6) * 1000 / 1e6}] MHz"
```

**Probe the scan chain without a target** (to check wiring):

```sh
openocd -c "interface ftdi" -c "ftdi_vid_pid 0x0403 0x6010" -c "ftdi_channel 0" \
        -c "ftdi_layout_init 0x0000 0x010B" -c "adapter_khz 100" -c "transport select jtag" \
        -c init -c scan_chain -c shutdown
```

All zeros means TDO isn't driven (check the reset pins, power and
wiring). All ones usually means a floating or pulled-up line, e.g. the
wrong channel.

**Raw DMI**, when OpenOCD can't examine the target. IR `0x10` is `dtmcs`
and IR `0x11` is `dmi`; with abits = 7, the DMI fields from the LSB are
op (2), data (32), addr (7):

```tcl
proc dmi {op data addr} { irscan riscv.cpu 0x11; set r [drscan riscv.cpu 2 $op 32 $data 7 $addr]; runtest 50; return $r }
dmi 1 0 0x11            ;# read dmstatus
echo [dmi 0 0 0]        ;# nop: returns the result
```

To read memory through system bus access: write `0x00140000` to `sbcs`
(`0x38`), which selects 32-bit accesses and read on address write; write
the address to `sbaddress0` (`0x39`); then read `sbdata0` (`0x3c`).

**Read FTDI pin levels** without driving them: define each one as an
input (`ftdi_layout_signal AC0 -input 0x0100`), then
`ftdi get_signal AC0`.

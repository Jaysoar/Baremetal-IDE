# Penguin workloads (prebuilt, scratchpad only)

Prebuilt programs for the Penguin test chip (penguin26, `EE290TapeoutConfig`) on its board without the
bring-up FPGA: JTAG + UART0 only, no DRAM. Every ELF is linked to run from the 64 KiB scratchpad at
`0x0800_0000`, is built for a **100 MHz** PBUS, prints on UART0 at 115200, and loads with
`platform/penguin/penguin.cfg` the same way as its own `app/` (see `platform/penguin/README.md`).

**Status:** the Zephyr shell has printed on the chip at 100 MHz (typed input is laggy, not yet understood). Everything else is checked on Spike only (scratchpad-only memory map).

## Run one

```sh
# from the repository root; console in another terminal: screen /dev/ttyUSB1 115200
openocd -f platform/penguin/penguin.cfg -c "reset halt" \
        -c "load_image penguin-workloads/bin/zephyr-hello-uart0.elf" \
        -c "verify_image penguin-workloads/bin/zephyr-hello-uart0.elf" \
        -c "resume 0x08000000" -c shutdown
```

Every command, the clock patch for other frequencies and the shmoo loop settings:
[RUN-COMMANDS.md](RUN-COMMANDS.md). Or use `penguin-workloads/load.sh <elf> <MHz> [iters] [cycles]`.

**Other clock frequencies, no rebuild:** each program computes its UART divisor at boot from a clock
value in its own RAM. Writing the real clock there with `mww` after `load_image` and before `resume`
keeps the console at 115200 at any frequency (10 MHz: divisor 86, -0.2 %; 100 MHz: 867, +0.01 %).
If the console is garbled, the value written does not match the chip's actual PBUS clock.

## What is here

| Path | What | Size of 64 KiB |
|---|---|---|
| `bin/zephyr-hello-uart0.elf` | Zephyr hello_world | 35,728 B |
| `bin/zephyr-shell-uart0.elf` | Zephyr shell (`uart:~$`; `help`, `kernel uptime`, `kernel threads`, `device list`; Tab completion, history). UART polled every 10 ms, no interrupts | 58,608 B |
| `bin/zephyr-shell-irq-uart0.elf` | the same shell with **interrupt-driven** UART input (UART0 = PLIC source 1; devicetree `riscv,ndev = <2>` so Zephyr's PLIC driver accepts it): echo per key instead of every 10 ms. First use of the UART interrupt on this chip | 59,184 B |
| `bin/baremetal-hello-uart0.elf` | Baremetal-IDE hello_world | 30 KiB |
| `bin/saturn/*.elf` | 32 Saturn vector correctness tests, unchanged (the ones that fit 64 KiB; 20 others do not). Results on Spike in `bin/SPIKE-RESULTS.txt` | 32-57 KiB |
| `bin/shmoo/*.elf` | shmoo workloads: one unchanged Saturn test (sgemm-v2, softmax, log, mx-fma) looped, every result checked, ends with `SHMOO PASS` / `SHMOO FAIL` | 35-59 KiB |
| `bin/clk-addr.txt`, `bin/shmoo/SHMOO-CONTROL.txt`, `bin/shmoo/SYMBOLS.txt` | addresses of the clock variable and the shmoo controls/counters | |
| `bin/MD5SUMS` | checksums | |
| `src/` | source of every ELF and how it was built (`src/SOURCES.txt`) | |
| `load.sh`, `RUN-COMMANDS.md` | loading | |

The ELFs have their debug info stripped (it held build-machine paths); the loaded bytes are identical
to the builds that ran on Spike, and the symbol tables are kept.

## Saturn tests on Spike

21 pass. 10 trap only because Spike does not model them: 9 use 8-bit vector floating point (MX/fp8),
`vec-mx-axpy` writes the trace encoder at `0x0300_0000`. `vec-optest` fails with code 56 (not
investigated). All may behave differently on the chip.

## Shmoo output

```
SHMOO START <test> iters=.. cycles=.. (0 = no limit)
<the test's own output, first iteration only>
SHMOO PROGRESS iter=.. fails=.. cycles=..        (every 100M cycles = 1 s at 100 MHz)
SHMOO PASS <test> iters=.. cycles=..
SHMOO FAIL <test> iters=.. fails=.. first_fail_iter=.. code=.. cycles=..
```

A wrong result, `exit()` or a trap fails only that iteration (code 1337 = trap) and the loop continues.
No final line means the chip hung. The default run is 200M core cycles, the same work at every
frequency (2 s at 100 MHz, 20 s at 10 MHz); exactly N loops or forever are set at load time
(RUN-COMMANDS.md).

## Sources

The Saturn tests are from ucb-ee194-tapeout/saturn-vectors@de04946 (`benchmarks/`), built with
ucb-ee194-tapeout/Baremetal-IDE@dd12cdf (`penguin26` platform) plus a scratchpad linker script; the
Zephyr programs use the pandabon/zephyr-penguin board. Details and build commands: `src/SOURCES.txt`.
Written by Jonathan Lin (Penguin bring-up).

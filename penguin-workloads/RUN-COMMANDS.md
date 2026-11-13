# Run commands

Run from the repository root. Console in a second terminal: `screen /dev/ttyUSB1 115200` (macOS: `/dev/cu.usbserial-101`).

All ELFs are built for a **100 MHz** PBUS. At 100 MHz use the plain command. At any other clock add the `mww` patch for that ELF (HZ = clock in Hz, e.g. 30 MHz = `30000000`) before `resume`; it overrides the built-in clock at load time.

## At 100 MHz

```sh
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/zephyr-hello-uart0.elf" -c "verify_image penguin-workloads/bin/zephyr-hello-uart0.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/baremetal-hello-uart0.elf" -c "verify_image penguin-workloads/bin/baremetal-hello-uart0.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-conditional.elf" -c "verify_image penguin-workloads/bin/saturn/vec-conditional.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-div-approx.elf" -c "verify_image penguin-workloads/bin/saturn/vec-div-approx.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-dotprod.elf" -c "verify_image penguin-workloads/bin/saturn/vec-dotprod.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-dropout.elf" -c "verify_image penguin-workloads/bin/saturn/vec-dropout.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-fdotprod.elf" -c "verify_image penguin-workloads/bin/saturn/vec-fdotprod.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-fft.elf" -c "verify_image penguin-workloads/bin/saturn/vec-fft.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-log.elf" -c "verify_image penguin-workloads/bin/saturn/vec-log.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mixed_width_mask.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mixed_width_mask.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-axpy.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-axpy.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-bias-add.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-bias-add.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-binary.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-binary.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-binary-large.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-binary-large.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-conv1d.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-conv1d.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-dotprod.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-dotprod.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-fmacc.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-fmacc.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-fma.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-fma.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-gemv.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-gemv.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-l2norm.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-l2norm.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-masked-binary.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-masked-binary.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-matmul.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-matmul.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-max-reduction.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-max-reduction.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-reduction-sum.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-reduction-sum.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-rmsnorm.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-rmsnorm.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-scale.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-scale.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-mx-unary.elf" -c "verify_image penguin-workloads/bin/saturn/vec-mx-unary.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-optest.elf" -c "verify_image penguin-workloads/bin/saturn/vec-optest.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-sgemm-v2.elf" -c "verify_image penguin-workloads/bin/saturn/vec-sgemm-v2.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-softmax.elf" -c "verify_image penguin-workloads/bin/saturn/vec-softmax.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-square-root-approx.elf" -c "verify_image penguin-workloads/bin/saturn/vec-square-root-approx.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-strlen.elf" -c "verify_image penguin-workloads/bin/saturn/vec-strlen.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-transpose-load.elf" -c "verify_image penguin-workloads/bin/saturn/vec-transpose-load.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/saturn/vec-transpose-store.elf" -c "verify_image penguin-workloads/bin/saturn/vec-transpose-store.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/shmoo/shmoo-vec-log.elf" -c "verify_image penguin-workloads/bin/shmoo/shmoo-vec-log.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/shmoo/shmoo-vec-mx-fma.elf" -c "verify_image penguin-workloads/bin/shmoo/shmoo-vec-mx-fma.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf" -c "verify_image penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/shmoo/shmoo-vec-softmax.elf" -c "verify_image penguin-workloads/bin/shmoo/shmoo-vec-softmax.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/zephyr-shell-uart0.elf" -c "verify_image penguin-workloads/bin/zephyr-shell-uart0.elf" -c "resume 0x08000000" -c shutdown
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/zephyr-shell-irq-uart0.elf" -c "verify_image penguin-workloads/bin/zephyr-shell-irq-uart0.elf" -c "resume 0x08000000" -c shutdown
```

## Clock patch per ELF (other frequencies)

| ELF | patch |
|---|---|
| `penguin-workloads/bin/zephyr-hello-uart0.elf` | `mww 0x8004b90 HZ` |
| `penguin-workloads/bin/baremetal-hello-uart0.elf` | `mww 0x8004ae0 HZ; mww 0x8004ae4 0` |
| `penguin-workloads/bin/saturn/vec-conditional.elf` | `mww 0x8006ef0 HZ; mww 0x8006ef4 0` |
| `penguin-workloads/bin/saturn/vec-div-approx.elf` | `mww 0x800b140 HZ; mww 0x800b144 0` |
| `penguin-workloads/bin/saturn/vec-dotprod.elf` | `mww 0x80098a0 HZ; mww 0x80098a4 0` |
| `penguin-workloads/bin/saturn/vec-dropout.elf` | `mww 0x8008950 HZ; mww 0x8008954 0` |
| `penguin-workloads/bin/saturn/vec-fdotprod.elf` | `mww 0x8008db8 HZ; mww 0x8008dbc 0` |
| `penguin-workloads/bin/saturn/vec-fft.elf` | `mww 0x800b570 HZ; mww 0x800b574 0` |
| `penguin-workloads/bin/saturn/vec-log.elf` | `mww 0x800b940 HZ; mww 0x800b944 0` |
| `penguin-workloads/bin/saturn/vec-mixed_width_mask.elf` | `mww 0x80076c0 HZ; mww 0x80076c4 0` |
| `penguin-workloads/bin/saturn/vec-mx-axpy.elf` | `mww 0x80061a0 HZ; mww 0x80061a4 0` |
| `penguin-workloads/bin/saturn/vec-mx-bias-add.elf` | `mww 0x8005da0 HZ; mww 0x8005da4 0` |
| `penguin-workloads/bin/saturn/vec-mx-binary.elf` | `mww 0x800b1e0 HZ; mww 0x800b1e4 0` |
| `penguin-workloads/bin/saturn/vec-mx-binary-large.elf` | `mww 0x800b1e0 HZ; mww 0x800b1e4 0` |
| `penguin-workloads/bin/saturn/vec-mx-conv1d.elf` | `mww 0x80058c8 HZ; mww 0x80058cc 0` |
| `penguin-workloads/bin/saturn/vec-mx-dotprod.elf` | `mww 0x8005728 HZ; mww 0x800572c 0` |
| `penguin-workloads/bin/saturn/vec-mx-fmacc.elf` | `mww 0x8005aa0 HZ; mww 0x8005aa4 0` |
| `penguin-workloads/bin/saturn/vec-mx-fma.elf` | `mww 0x8005a60 HZ; mww 0x8005a64 0` |
| `penguin-workloads/bin/saturn/vec-mx-gemv.elf` | `mww 0x80071a0 HZ; mww 0x80071a4 0` |
| `penguin-workloads/bin/saturn/vec-mx-l2norm.elf` | `mww 0x8005628 HZ; mww 0x800562c 0` |
| `penguin-workloads/bin/saturn/vec-mx-masked-binary.elf` | `mww 0x8006460 HZ; mww 0x8006464 0` |
| `penguin-workloads/bin/saturn/vec-mx-matmul.elf` | `mww 0x80098e0 HZ; mww 0x80098e4 0` |
| `penguin-workloads/bin/saturn/vec-mx-max-reduction.elf` | `mww 0x8005628 HZ; mww 0x800562c 0` |
| `penguin-workloads/bin/saturn/vec-mx-reduction-sum.elf` | `mww 0x80055e8 HZ; mww 0x80055ec 0` |
| `penguin-workloads/bin/saturn/vec-mx-rmsnorm.elf` | `mww 0x8005820 HZ; mww 0x8005824 0` |
| `penguin-workloads/bin/saturn/vec-mx-scale.elf` | `mww 0x8005de0 HZ; mww 0x8005de4 0` |
| `penguin-workloads/bin/saturn/vec-mx-unary.elf` | `mww 0x80073e0 HZ; mww 0x80073e4 0` |
| `penguin-workloads/bin/saturn/vec-optest.elf` | `mww 0x8005688 HZ; mww 0x800568c 0` |
| `penguin-workloads/bin/saturn/vec-sgemm-v2.elf` | `mww 0x8005858 HZ; mww 0x800585c 0` |
| `penguin-workloads/bin/saturn/vec-softmax.elf` | `mww 0x8008d20 HZ; mww 0x8008d24 0` |
| `penguin-workloads/bin/saturn/vec-square-root-approx.elf` | `mww 0x8005808 HZ; mww 0x800580c 0` |
| `penguin-workloads/bin/saturn/vec-strlen.elf` | `mww 0x8005568 HZ; mww 0x800556c 0` |
| `penguin-workloads/bin/saturn/vec-transpose-load.elf` | `mww 0x80073c8 HZ; mww 0x80073cc 0` |
| `penguin-workloads/bin/saturn/vec-transpose-store.elf` | `mww 0x80073c8 HZ; mww 0x80073cc 0` |
| `penguin-workloads/bin/shmoo/shmoo-vec-log.elf` | `mww 0x800bdf8 HZ; mww 0x800bdfc 0` |
| `penguin-workloads/bin/shmoo/shmoo-vec-mx-fma.elf` | `mww 0x8005f28 HZ; mww 0x8005f2c 0` |
| `penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf` | `mww 0x8005d10 HZ; mww 0x8005d14 0` |
| `penguin-workloads/bin/shmoo/shmoo-vec-softmax.elf` | `mww 0x80091e8 HZ; mww 0x80091ec 0` |
| `penguin-workloads/bin/zephyr-shell-uart0.elf` | `mww 0x8009a70 HZ` |
| `penguin-workloads/bin/zephyr-shell-irq-uart0.elf` | `mww 0x8009bf8 HZ` |

Example, 30 MHz:

```sh
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf" -c "verify_image penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf" -c "mww 0x8005d10 30000000; mww 0x8005d14 0" -c "resume 0x08000000" -c shutdown
```

## Shmoo loop control

Two 64-bit limits per shmoo ELF, set before `resume` (write the value, then 0 to address+4):

- `shmoo_iters`: stop after N loops (0 = no limit). Built-in: 0.
- `shmoo_cycles`: stop after N core cycles (0 = no limit). Built-in: 200000000 (2 s at 100 MHz).
- Both 0: run forever. The chip keeps running after OpenOCD exits; stop it with the board reset button or `openocd -f platform/penguin/penguin.cfg -c "reset halt" -c shutdown`.

| ELF | shmoo_iters | shmoo_cycles |
|---|---|---|
| `penguin-workloads/bin/shmoo/shmoo-vec-log.elf` | `0x8005b50` | `0x8005b58` |
| `penguin-workloads/bin/shmoo/shmoo-vec-mx-fma.elf` | `0x8005640` | `0x8005648` |
| `penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf` | `0x80058e0` | `0x80058e8` |
| `penguin-workloads/bin/shmoo/shmoo-vec-softmax.elf` | `0x8005f40` | `0x8005f48` |

Examples (100 MHz):

```sh
# exactly 1000 loops
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf" -c "verify_image penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf" -c "mww 0x80058e0 1000; mww 0x80058e4 0; mww 0x80058e8 0; mww 0x80058ec 0" -c "resume 0x08000000" -c shutdown
# forever
openocd -f platform/penguin/penguin.cfg -c "reset halt" -c "load_image penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf" -c "verify_image penguin-workloads/bin/shmoo/shmoo-vec-sgemm-v2.elf" -c "mww 0x80058e0 0; mww 0x80058e4 0; mww 0x80058e8 0; mww 0x80058ec 0" -c "resume 0x08000000" -c shutdown
```

`penguin-workloads/load.sh <elf> <MHz> [iters] [cycles]` does the same (bash).

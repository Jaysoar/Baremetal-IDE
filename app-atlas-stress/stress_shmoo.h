/* Baremetal-IDE shmoo glue shared by atlas-stress and mxu-stress (scripts/shmoo/run.sh, mhs-script).
 * Include once per program, after stress_common.h. */
#ifndef STRESS_SHMOO_H
#define STRESS_SHMOO_H
#include <stdint.h>

/* run.sh writes both of these as 64-bit values over JTAG. sys_clk_freq is glossy's SoC clock in Hz (it also sets
 * the UART0 divisor, see wrap_main.c). seconds is the run time (0 = one iteration/round); it is in .data so crt0
 * doesn't zero it. */
#ifdef STRESS_NATIVE
uint64_t sys_clk_freq = 100000000u;
#else
extern uint64_t sys_clk_freq;
#endif
uint64_t seconds __attribute__((section(".data"))) = STRESS_SECONDS;

/* mhs-script's verdict markers (mhs_scripts/dut.py), printed last on every exit path. */
static int verdict(int failed) { text(failed ? "Test failed\n" : "All tests passed\n"); return failed; }

#endif

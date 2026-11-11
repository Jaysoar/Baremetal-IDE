/*
 * shmoo.c - repeat one unchanged upstream Saturn benchmark for a fixed number of core cycles and
 * report PASS/FAIL, for voltage/frequency shmoo runs on the penguin26 chip (program in the 64 KiB scratchpad, no DRAM).
 *
 * The benchmark (ucb-ee194-tapeout saturn-vectors benchmarks, as built by Baremetal-IDE
 * penguin26-bmarks) is linked from its own unchanged object files; objcopy renames in them:
 *   main -> bench_main, printf/puts/putchar -> shmoo_*, exit -> shmoo_exit
 * and in penguin26-saturn-compat (whose trap handler calls _exit(1337)): _exit -> shmoo_exit,
 * so a failed check, an exit() or a trap ends only the current iteration and is counted.
 * Only iteration 0 prints the benchmark's own output; later iterations are silent so the UART
 * does not dominate the run.
 *
 * Patchable over JTAG before resume (all uint64_t; addresses in SHMOO-CONTROL.txt / nm):
 *   shmoo_iters    stop after this many iterations (0 = no iteration limit).
 *   shmoo_cycles   stop after this many core cycles (mcycle) (0 = no cycle limit); the cycle limit
 *                  gives the same work at every frequency.
 *   Both 0 = run forever (stop it with OpenOCD "reset halt"); both set = stop at whichever comes first.
 *   shmoo_report   print a progress line every this many cycles (0 = never).
 * Readable over JTAG after or during the run: shmoo_iter, shmoo_fails, shmoo_first_fail_iter,
 * shmoo_first_fail_code, shmoo_done (1 when finished).
 * Last UART line: "SHMOO PASS ..." or "SHMOO FAIL ...".
 */
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

#ifndef SHMOO_NAME
#define SHMOO_NAME "unknown"
#endif
#ifndef SHMOO_CYCLES_DEFAULT
#define SHMOO_CYCLES_DEFAULT 200000000UL /* 2 s at 100 MHz, 20 s at 10 MHz */
#endif
#ifndef SHMOO_ITERS_DEFAULT
#define SHMOO_ITERS_DEFAULT 0UL
#endif
#ifndef SHMOO_REPORT_DEFAULT
#define SHMOO_REPORT_DEFAULT 100000000UL /* 1 s at 100 MHz */
#endif

/* The controls live in .data, never .bss: crt0 zeroes .bss at startup, which would erase a value
 * written over JTAG before resume (a 0 default would otherwise land in .bss). */
#define SHMOO_CONTROL __attribute__((section(".data")))
SHMOO_CONTROL volatile uint64_t shmoo_iters = SHMOO_ITERS_DEFAULT;
SHMOO_CONTROL volatile uint64_t shmoo_cycles = SHMOO_CYCLES_DEFAULT;
SHMOO_CONTROL volatile uint64_t shmoo_report = SHMOO_REPORT_DEFAULT;
volatile uint64_t shmoo_iter, shmoo_fails, shmoo_done;
volatile uint64_t shmoo_first_fail_iter = (uint64_t)-1;
volatile int64_t shmoo_first_fail_code;

int bench_main(int argc, char **argv);

static jmp_buf shmoo_jb;
static volatile int shmoo_exit_code;
static volatile int shmoo_quiet;

static inline uint64_t rdcycle64(void) {
  uint64_t c;
  asm volatile("csrr %0, mcycle" : "=r"(c));
  return c;
}

void shmoo_exit(int code) {
  shmoo_exit_code = code;
  longjmp(shmoo_jb, 1);
}

int shmoo_printf(const char *fmt, ...) {
  if (shmoo_quiet) return 0;
  va_list ap;
  va_start(ap, fmt);
  int n = vprintf(fmt, ap);
  va_end(ap);
  return n;
}
int shmoo_puts(const char *s) { return shmoo_quiet ? 0 : puts(s); }
int shmoo_putchar(int c) { return shmoo_quiet ? c : putchar(c); }

int main(void) {
  printf("SHMOO START %s iters=%lu cycles=%lu (0 = no limit)\n", SHMOO_NAME,
         (unsigned long)shmoo_iters, (unsigned long)shmoo_cycles);
  uint64_t t0 = rdcycle64(), next_report = shmoo_report;
  uint64_t elapsed = 0;
  do {
    int rc;
    shmoo_quiet = (shmoo_iter != 0);
    if (setjmp(shmoo_jb) == 0) {
      rc = bench_main(0, 0);
    } else {
      rc = shmoo_exit_code; /* exit(0) mid-test counts as a pass */
    }
    if (rc != 0) {
      if (shmoo_fails == 0) {
        shmoo_first_fail_iter = shmoo_iter;
        shmoo_first_fail_code = rc;
      }
      shmoo_fails++;
    }
    shmoo_iter++;
    elapsed = rdcycle64() - t0;
    if (shmoo_report && elapsed >= next_report) {
      printf("SHMOO PROGRESS iter=%lu fails=%lu cycles=%lu\n", (unsigned long)shmoo_iter,
             (unsigned long)shmoo_fails, (unsigned long)elapsed);
      next_report += shmoo_report;
    }
    if (shmoo_iters && shmoo_iter >= shmoo_iters) break;
    if (shmoo_cycles && elapsed >= shmoo_cycles) break;
  } while (1);
  shmoo_done = 1;
  if (shmoo_fails == 0) {
    printf("SHMOO PASS %s iters=%lu cycles=%lu\n", SHMOO_NAME, (unsigned long)shmoo_iter,
           (unsigned long)elapsed);
  } else {
    printf("SHMOO FAIL %s iters=%lu fails=%lu first_fail_iter=%lu code=%ld cycles=%lu\n",
           SHMOO_NAME, (unsigned long)shmoo_iter, (unsigned long)shmoo_fails,
           (unsigned long)shmoo_first_fail_iter, (long)shmoo_first_fail_code,
           (unsigned long)elapsed);
  }
  return shmoo_fails ? 1 : 0;
}

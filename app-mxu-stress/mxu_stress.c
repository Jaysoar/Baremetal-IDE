/* mxu-stress: keep Atlas's MXUs as busy as possible for a voltage/frequency shmoo, checking every result.
 *
 * Workload: only the six generated MXU programs of atlas-stress (app-atlas-stress/stress_programs.h) with their
 * functional-model hashes (sa_expected); no new program words or golden data. A round uses one seed (round % 8) and runs
 * eight batches, alternating MXU0 and MXU1 programs (mx_order). A batch fills the program's window once (inputs, 0x5A
 * filler, 0xA5 over the outputs), loads its IMEM once, then launches it `mxu_repeats` times back to back (default 64).
 * After every launch the output hash is checked; the whole-window hash is also checked after the first and the last
 * launch of the batch, so a stray write anywhere in the window is still caught once per batch.
 *
 * Why the window is not refilled between launches: decoding the program words (straight-line streams, no branches)
 * shows every DMA read (opcode 0x7b, funct3 0) only touches declared input spans and every DMA write (funct3 1) only the
 * declared output span, so a launch never changes its own inputs and the post-launch window equals the expected one.
 * mxu0-k96-accumulate and mxu1-cap448-seed-k32 accumulate inside the MXU: their first matmul is the overwrite form
 * (as in mxu0-k32) and only the later K chunks accumulate, and the seed program's initial accumulator comes from an
 * input span. mx_refill marks a program for refill + re-poison before every launch should that ever change.
 *
 * Recovery rules are atlas-stress's (stress_common.h): nothing is filled or loaded unless Atlas is quiescent; a timed-out
 * launch stays outstanding, ends its batch, and the next batch waits for it once more and is skipped (busy) if it still
 * runs; a fault halt (bad-halt) stops the run. Every exit path ends with "All tests passed" or "Test failed". */
#include "stress_programs.h"
#include "stress_common.h"
#include "stress_expected.h"
#include "stress_shmoo.h" /* sys_clk_freq, seconds, verdict() */

#ifndef MXU_REPEATS
#define MXU_REPEATS 64u
#endif
/* Launches per batch (0 is treated as 1). In .data so it can be changed with OpenOCD mww after load_image. */
uint32_t mxu_repeats __attribute__((section(".data"))) = MXU_REPEATS;

enum { MX_NPROG = 6, MX_NBATCH = 8 };
/* sa_programs indices: mxu0-k32, mxu0-k96-accumulate, mxu1-finite-k32, mxu1-bounded-k32, mxu1-cap448-k64,
 * mxu1-cap448-seed-k32. The windows are disjoint (VMEM 0x200C0000-0x200C9000 and 0x200ED000-0x200F3000). */
static const uint8_t mx_prog[MX_NPROG] = {0, 1, 2, 3, 4, 23};
static const uint8_t mx_refill[MX_NPROG] = {0, 0, 0, 0, 0, 0};
/* Batch order (indices into mx_prog): MXU0 and MXU1 alternate; MXU0 has two programs and MXU1 four, so each MXU0
 * program runs twice per round and both MXUs get four batches. */
static const uint8_t mx_order[MX_NBATCH] = {0, 2, 1, 3, 0, 4, 1, 5};

static void report_fail(uint64_t round, unsigned s, const stress_program *P, uint32_t launch, int r, unsigned p,
                        int whole, uint64_t ho, uint64_t hw) {
  text("mxu-stress: FAIL round="); decimal(round + 1); text(" seed="); decimal(s); text(" program="); text(P->name);
  text(" unit="); text(P->unit); text(" launch="); decimal(launch + 1); text(" reason="); text(reason_name[r]);
  if (r == R_HASH) {
    text(" out="); hex64(ho); text(" want="); hex64(sa_expected[p][s][0]);
    if (whole) { text(" window="); hex64(hw); text(" want="); hex64(sa_expected[p][s][1]); }
  }
  text("\n");
}

static void report_stop(uint64_t round) {
  text("mxu-stress: STOP round="); decimal(round + 1);
  text(" a launch ended in a fault halt, so Atlas may not be drained: no further fills or loads (reset the chip before the next run)\n");
}

int mxu_stress_main(void) {
  stack_paint();
  uint64_t duration = seconds, hz = sys_clk_freq, per_s = hz;
  uint32_t reps = mxu_repeats ? mxu_repeats : 1u, max_round = stress_cfg.max_iter, inject = stress_cfg.inject_iter;
  static uint64_t ppass[MX_NPROG], pfail[MX_NPROG];
  uint64_t pass = 0, fail = 0, launches = 0, details = 0, round = 0, reasons[R_NREASONS] = {0};
  uint64_t max_batch = 0, check_cycles = 0;
  int stopped = 0, timeup = 0;
  text("mxu-stress: start programs="); decimal(MX_NPROG); text(" seeds="); decimal(STRESS_NSEEDS); text(" repeats="); decimal(reps);
  text(" duration="); decimal(duration); text("s clock="); decimal(hz); text("Hz max_iter="); decimal(max_round);
  text(" inject_iter="); decimal(inject); text(" batches_per_round="); decimal(MX_NBATCH); text("\n");
  for (unsigned i = 0; i < MX_NPROG; i++)
    if (mx_prog[i] >= SA_COUNT || strncmp(sa_programs[mx_prog[i]].unit, "MXU", 3)) {
      text("mxu-stress: FAIL program table does not match stress_programs.h\n"); return verdict(1);
    }
  atlas_host host;
  atlas_host_mmio mmio = STRESS_MMIO;
  if (atlas_host_init(&host, (atlas_host_map){0x20000, ATLAS_CSR_BASE, 0x20000}, mmio, (atlas_host_memory){1, 0, 0}) != ATLAS_HOST_OK) {
    text("mxu-stress: FAIL host init\n"); return verdict(1);
  }
  uint32_t status0 = 0;
  if (!atlas_quiescent_at_start(&mmio, &status0)) {
    text("mxu-stress: FAIL Atlas not quiescent at start status=0x"); hex64(status0); text(" (reset the chip, then rerun)\n");
    stopped = 1;
  }
  uint64_t t0 = cycles(), next_hb = t0 + 5 * per_s, end = t0 + duration * per_s;
  for (; !stopped && !timeup; round++) {
    if (max_round && round >= max_round) break;
    if (!max_round && round && cycles() + max_batch > end) break; /* no time left for even one batch of a new round */
    unsigned s = (unsigned)(round % STRESS_NSEEDS);
    for (unsigned b = 0; b < MX_NBATCH && !stopped; b++) {
      /* Duration mode: seconds == 0 runs exactly one full round (cut short only after a failure). Otherwise a batch starts
       * only if it would finish by `end`, judged by the longest batch so far (the first batch always runs). */
      if (!max_round && (duration || round || fail) && cycles() + max_batch > end) { timeup = 1; break; }
      unsigned i = mx_order[b], p = mx_prog[i];
      const stress_program *P = &sa_programs[p];
      uint8_t *w = VM(P->base);
      uint64_t b0 = cycles();
      int q = atlas_quiet(&host), r = R_OK;
      if (q == Q_FAULT) { stopped = 1; report_stop(round); break; }
      if (q == Q_BUSY) r = R_BUSY; /* an earlier timed-out launch still runs: skip this batch, never touch VMEM */
      else {
        fill_window(P, p, s, w);
        if (atlas_host_load(&host, P->program, P->words) != ATLAS_HOST_OK) r = R_LOAD;
      }
      if (r != R_OK) { /* the whole batch is skipped: one failure */
        launches++; fail++; pfail[i]++; reasons[r]++;
        if (details++ < 10) report_fail(round, s, P, 0, r, p, 0, 0, 0);
      }
      for (uint32_t k = 0; k < reps && r == R_OK; k++) {
        if (k && mx_refill[i]) fill_window(P, p, s, w);
        r = atlas_launch(&host, P); /* IMEM already holds P (loaded once per batch) */
        if (r == R_OK) r = atlas_end(&host);
        uint64_t ho = 0, hw = 0, c0 = cycles();
        int whole = k == 0 || k + 1 == reps || mx_refill[i];
        if (r == R_OK) {
          if (inject && round + 1 == inject && b == 0 && k == 0) w[P->out[0][0]] ^= 1; /* requested error injection */
          ho = hash_outputs(P, w);
          if (whole) hw = hash_window(P, w);
          if (ho != sa_expected[p][s][0] || (whole && hw != sa_expected[p][s][1])) r = R_HASH;
        }
        uint64_t now = cycles();
        check_cycles += now - c0;
        launches++; reasons[r]++;
        if (r == R_OK) { pass++; ppass[i]++; }
        else { fail++; pfail[i]++; if (details++ < 10) report_fail(round, s, P, k, r, p, whole, ho, hw); }
        if (now >= next_hb) {
          text("mxu-stress: t="); seconds1(now - t0, hz); text(" round="); decimal(round + 1); text(" launches="); decimal(launches);
          text(" pass="); decimal(pass); text(" fail="); decimal(fail); text("\n");
          while (next_hb <= now) next_hb += 5 * per_s;
        }
        if (r == R_HALT) { stopped = 1; break; }
        if (r == R_HASH) r = R_OK; /* keep launching: the inputs are intact */
        /* a timeout or start failure ends this batch (a timeout stays outstanding) */
      }
      uint64_t dt = cycles() - b0;
      if (dt > max_batch) max_batch = dt;
      if (stopped) report_stop(round);
    }
  }
  uint64_t t = cycles() - t0;
  for (unsigned i = 0; i < MX_NPROG; i++) {
    const stress_program *P = &sa_programs[mx_prog[i]];
    text("mxu-stress: program "); text(P->name); text(" unit="); text(P->unit);
    text(" pass="); decimal(ppass[i]); text(" fail="); decimal(pfail[i]); text("\n");
  }
  text("mxu-stress: reasons hash="); decimal(reasons[R_HASH]); text(" timeout="); decimal(reasons[R_TIMEOUT]); text(" busy="); decimal(reasons[R_BUSY]);
  text(" load="); decimal(reasons[R_LOAD]); text(" start="); decimal(reasons[R_START]); text(" bad_halt="); decimal(reasons[R_HALT]); text("\n");
  /* duty = Atlas start-to-done cycles over wall cycles (per mille, printed as a percentage with one decimal) */
  uint64_t duty = t ? stress_launch_cycles * 1000u / t : 0;
  text("mxu-stress: cycles total="); decimal(t); text(" launch_to_done="); decimal(stress_launch_cycles);
  text(" duty="); decimal(duty / 10); putchar('.'); decimal(duty % 10); text("% check="); decimal(check_cycles);
  text(" max_batch="); decimal(max_batch); text(" max_polls="); decimal(stress_max_polls); text(" stack_bytes="); decimal(stack_used()); text("\n");
  int failed = fail || !launches;
  text("mxu-stress: DONE t="); seconds1(t, hz); text(" rounds="); decimal(round); text(" launches="); decimal(launches);
  text(" pass="); decimal(pass); text(" fail="); decimal(fail); text(failed ? " FAIL\n" : " PASS\n");
  return verdict(failed);
}
#ifndef STRESS_NATIVE
int main(void) { return mxu_stress_main(); }
#endif

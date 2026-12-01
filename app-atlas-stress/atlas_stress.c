/* atlas-stress (generated program set): compiler-built Atlas programs back to back, with inputs generated on the Shuttle from a
 * rotating set of 8 seeds into each program's own VMEM window (banks 3-5). Every launch: fill, poison outputs (0xA5), launch with a
 * bounded wait, then compare the output hash and the whole-window hash with the functional-model (qualified_native) values
 * precomputed for that seed. The schedule (stress_programs.h) runs every program once per iteration, then each sequence: a
 * sequence fills all of its members' windows first and then launches the members back to back with no Shuttle work in between;
 * its members are checked after the last one finishes.
 * Recovery rules: nothing is filled before Atlas is known to be quiescent (chip reset or a clean ECALL). A timed-out launch stays
 * outstanding; later launches wait for it once more and are skipped (atlas-busy-after-timeout) while it runs. In a sequence with a
 * timed-out member, the other members are hashed only once Atlas is quiescent again, else they count as unchecked. A fault halt
 * (bad-halt) stops the run: no further fill, IMEM load, or start until a chip reset. */
#include "stress_programs.h"
#include "stress_common.h"
#include "stress_expected.h"

#define SA_MAX_MEMBERS 8

/* Baremetal-IDE shmoo build (scripts/shmoo/run.sh, mhs-script): run.sh writes both of these as 64-bit values over JTAG.
 * sys_clk_freq is glossy's SoC clock in Hz (it also sets the UART0 divisor, see wrap_main.c). seconds is the run time
 * (0 = one iteration); it is in .data so crt0 doesn't zero it. */
#ifdef STRESS_NATIVE
uint64_t sys_clk_freq = 100000000u;
#else
extern uint64_t sys_clk_freq;
#endif
uint64_t seconds __attribute__((section(".data"))) = STRESS_SECONDS;

/* mhs-script's verdict markers (mhs_scripts/dut.py), printed last on every exit path. */
static int verdict(int failed) { text(failed ? "Test failed\n" : "All tests passed\n"); return failed; }

static void report_fail(uint64_t iter, unsigned s, const stress_program *P, const stress_slot *slot, unsigned n, int r, unsigned p,
                        uint64_t ho, uint64_t hw) {
  text("atlas-stress: FAIL iter="); decimal(iter + 1); text(" seed="); decimal(s); text(" program="); text(P->name); text(" unit="); text(P->unit);
  if (n > 1) { text(" sequence="); text(slot->name); }
  text(" reason="); text(reason_name[r]);
  if (r == R_HASH) { text(" out="); hex64(ho); text(" want="); hex64(sa_expected[p][s][0]); text(" window="); hex64(hw); text(" want="); hex64(sa_expected[p][s][1]); }
  text("\n");
}

int atlas_stress_main(void) {
  stack_paint();
  uint64_t duration = seconds, hz = sys_clk_freq;
  uint32_t max_iter = stress_cfg.max_iter, inject = stress_cfg.inject_iter;
  uint64_t per_s = hz;
  static uint32_t spass[SA_NSLOTS], sfail[SA_NSLOTS];
  uint64_t pass = 0, fail = 0, launches = 0, details = 0, iter = 0, reasons[R_NREASONS] = {0}, max_iter_cycles = 0;
  int stopped = 0;
  text("atlas-stress: start programs="); decimal(SA_COUNT); text(" seeds="); decimal(STRESS_NSEEDS); text(" duration="); decimal(duration);
  text("s clock="); decimal(hz); text("Hz max_iter="); decimal(max_iter); text(" inject_iter="); decimal(inject);
  text(" sequences="); decimal(SA_NSLOTS - SA_COUNT); text(" launches_per_iter="); decimal(SA_LAUNCHES_PER_ITER); text("\n");
  atlas_host host;
  atlas_host_mmio mmio = STRESS_MMIO;
  if (atlas_host_init(&host, (atlas_host_map){0x20000, ATLAS_CSR_BASE, 0x20000}, mmio, (atlas_host_memory){1, 0, 0}) != ATLAS_HOST_OK) { text("atlas-stress: FAIL host init\n"); return verdict(1); }
  uint32_t status0 = 0;
  if (!atlas_quiescent_at_start(&mmio, &status0)) {
    text("atlas-stress: FAIL Atlas not quiescent at start status=0x"); hex64(status0); text(" (reset the chip, then rerun)\n");
    stopped = 1;
  }
  uint64_t t0 = cycles(), next_hb = t0 + 5 * per_s, end = t0 + duration * per_s;
  for (; !stopped; iter++) {
    /* Duration mode: always run one iteration, then start another only if it would finish by `end`, judged by the
     * longest iteration so far (the host gives up a few seconds after `seconds`; an iteration is ~5 s at 10 MHz). */
    if ((max_iter && iter >= max_iter) || (!max_iter && iter && cycles() + max_iter_cycles > end)) break;
    uint64_t it0 = cycles();
    unsigned s = (unsigned)(iter % STRESS_NSEEDS), nth = 0;
    for (unsigned k = 0; k < SA_NSLOTS && !stopped; k++) {
      unsigned n = sa_slots[k].count, idx[SA_MAX_MEMBERS]; int r[SA_MAX_MEMBERS], done[SA_MAX_MEMBERS], timed = 0, q;
      for (unsigned j = 0; j < n; j++) { idx[j] = sa_members[sa_slots[k].first + j]; r[j] = R_OK; done[j] = 0; }
      for (unsigned j = 0; j < n && !stopped; j++) { /* fill every member window; never touch VMEM unless Atlas is quiescent */
        q = atlas_quiet(&host);
        if (q == Q_FAULT) stopped = 1;
        else if (q == Q_BUSY) r[j] = R_BUSY;
        else fill_window(&sa_programs[idx[j]], idx[j], s, VM(sa_programs[idx[j]].base));
      }
      for (unsigned j = 0; j < n && !stopped; j++) { /* launches, back to back within a sequence */
        if (r[j] != R_OK) continue;
        q = atlas_quiet(&host);
        if (q == Q_FAULT) { stopped = 1; break; }
        if (q == Q_BUSY) { r[j] = R_BUSY; continue; }
        r[j] = atlas_begin(&host, &sa_programs[idx[j]]);
        if (r[j] == R_OK) r[j] = atlas_end(&host);
        if (r[j] == R_OK) done[j] = 1;
        if (r[j] == R_TIMEOUT) timed = 1;
        if (r[j] == R_HALT) stopped = 1;
      }
      /* Hash only completed launches, and in a sequence with a timed-out member only once Atlas is quiescent again. */
      int quiet_now = !stopped;
      if (quiet_now && timed && n > 1) { q = atlas_quiet(&host); quiet_now = q == Q_OK; if (q == Q_FAULT) stopped = 1; }
      for (unsigned j = 0; j < n; j++, nth++) {
        unsigned p = idx[j]; const stress_program *P = &sa_programs[p]; uint8_t *w = VM(P->base);
        launches++;
        uint64_t ho = 0, hw = 0;
        if (r[j] == R_OK && (!done[j] || !quiet_now)) r[j] = R_UNCHECKED;
        if (r[j] == R_OK) {
          if (inject && iter + 1 == inject && nth == 0) w[P->out[0][0]] ^= 1; /* requested error injection: first launch of the iteration */
          ho = hash_outputs(P, w); hw = hash_window(P, w);
          if (ho != sa_expected[p][s][0] || hw != sa_expected[p][s][1]) r[j] = R_HASH;
        }
        reasons[r[j]]++;
        if (r[j] == R_OK) { pass++; spass[k]++; }
        else { fail++; sfail[k]++; if (details++ < 10) report_fail(iter, s, P, &sa_slots[k], n, r[j], p, ho, hw); }
        uint64_t now = cycles();
        if (now >= next_hb) {
          text("atlas-stress: t="); seconds1(now - t0, hz); text(" iter="); decimal(iter + 1); text(" launches="); decimal(launches);
          text(" pass="); decimal(pass); text(" fail="); decimal(fail); text("\n");
          while (next_hb <= now) next_hb += 5 * per_s;
        }
      }
      if (stopped) { text("atlas-stress: STOP iter="); decimal(iter + 1); text(" a launch ended in a fault halt, so Atlas may not be drained: no further fills or loads (reset the chip before the next run)\n"); }
    }
    uint64_t dt = cycles() - it0;
    if (dt > max_iter_cycles) max_iter_cycles = dt;
    if (stopped) { iter++; break; }
  }
  uint64_t t = cycles() - t0;
  for (unsigned k = 0; k < SA_NSLOTS; k++) {
    if (sa_slots[k].count == 1) {
      const stress_program *P = &sa_programs[sa_members[sa_slots[k].first]];
      text("atlas-stress: program "); text(P->name); text(" unit="); text(P->unit);
    } else { text("atlas-stress: sequence "); text(sa_slots[k].name); text(" launches="); decimal(sa_slots[k].count); }
    text(" pass="); decimal(spass[k]); text(" fail="); decimal(sfail[k]); text("\n");
  }
  text("atlas-stress: reasons hash="); decimal(reasons[R_HASH]); text(" timeout="); decimal(reasons[R_TIMEOUT]); text(" busy="); decimal(reasons[R_BUSY]);
  text(" load="); decimal(reasons[R_LOAD]); text(" start="); decimal(reasons[R_START]); text(" bad_halt="); decimal(reasons[R_HALT]);
  text(" unchecked="); decimal(reasons[R_UNCHECKED]); text("\n");
  text("atlas-stress: cycles total="); decimal(t); text(" launch_to_done="); decimal(stress_launch_cycles); text(" max_iter="); decimal(max_iter_cycles);
  text(" max_polls="); decimal(stress_max_polls); text(" stack_bytes="); decimal(stack_used()); text("\n");
  int failed = fail || !launches;
  text("atlas-stress: DONE t="); seconds1(t, hz); text(" iter="); decimal(iter); text(" launches="); decimal(launches); text(" pass="); decimal(pass);
  text(" fail="); decimal(fail); text(failed ? " FAIL\n" : " PASS\n");
  return verdict(failed);
}
#ifndef STRESS_NATIVE
int main(void) { return atlas_stress_main(); }
#endif
#ifdef STRESS_NATIVE
const stress_program *stress_table(void) { return sa_programs; }
#endif

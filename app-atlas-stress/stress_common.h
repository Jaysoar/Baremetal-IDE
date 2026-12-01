/* Stress: shared runtime for the generated atlas-stress harness (penguin26 scratchpad ELF; x86 build with -DSTRESS_NATIVE).
 * The generated program header (stressgen.py) defines the span and program types, the code table, and the program list. */
#ifndef STRESS_COMMON_H
#define STRESS_COMMON_H
#include "atlas_host.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef STRESS_SECONDS
#define STRESS_SECONDS 60u
#endif
#define STRESS_NSEEDS 8u
#define STRESS_SEED(k) (0xC19A0000u + 0x1001u * (k))
#ifndef STRESS_POLLS
#define STRESS_POLLS 4000000u /* bounded wait per Atlas launch; a timeout is counted, never waited out */
#endif

/* Run configuration, at a fixed scratchpad address (stress.ld): set with OpenOCD mww after load_image, before resume.
 *   0x0800EFE0 seconds (default STRESS_SECONDS), 0x0800EFE4 clock MHz used to convert cycles to seconds (default 100),
 *   0x0800EFE8 iteration limit (0 = none), 0x0800EFEC inject: corrupt one Atlas output byte at this iteration (0 = never).
 * Baremetal-IDE shmoo build: the seconds and MHz words are kept for the layout but unused. The run time is the 64-bit
 * `seconds` in atlas_stress.c and the clock is glossy's sys_clk_freq (Hz), both written by scripts/shmoo/run.sh. */
typedef struct { uint32_t seconds, mhz, max_iter, inject_iter; } stress_config;
__attribute__((section(".stress_cfg"), used)) volatile stress_config stress_cfg = {STRESS_SECONDS, 100u, 0u, 0u};

#ifdef STRESS_NATIVE
static _Alignas(64) uint8_t stress_vmem[0xC0000];
#define VM(address) (stress_vmem + ((uintptr_t)(address) - 0x200C0000u))
static atlas_host_mmio stress_native_mmio;
void stress_native_bind(atlas_host_read32 r, atlas_host_write32 w) { stress_native_mmio = (atlas_host_mmio){r, w, 0}; }
uint8_t *stress_native_vmem(void) { return stress_vmem; }
static uint64_t stress_fake_clock;
static inline uint64_t cycles(void) { return stress_fake_clock += 1000000u; } /* native: 10 ms per call at 100 MHz */
#define STRESS_MMIO stress_native_mmio
#else
#define VM(address) ((uint8_t *)(uintptr_t)(address))
static inline uint64_t cycles(void) { uint64_t c; __asm__ volatile("fence iorw,iorw; rdcycle %0" : "=r"(c) :: "memory"); return c; }
#define STRESS_MMIO ((atlas_host_mmio){atlas_host_direct_read32, atlas_host_direct_write32, 0})
#endif

static void text(const char *s) { while (*s) putchar(*s++); }
static void decimal(uint64_t n) { char b[21]; unsigned j = 0; do b[j++] = '0' + n % 10; while (n /= 10); while (j) putchar(b[--j]); }
static void hex64(uint64_t v) { for (int j = 60; j >= 0; j -= 4) putchar("0123456789abcdef"[(v >> j) & 15]); }
static void seconds1(uint64_t c, uint64_t hz) { uint64_t t = c / (hz / 10u); decimal(t / 10); putchar('.'); decimal(t % 10); }

/* splitmix64 */
static inline uint64_t rng(uint64_t *s) { uint64_t z = (*s += 0x9E3779B97F4A7C15ull); z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; return z ^ (z >> 31); }

/* Fill one input span inside the program's declared domain (kinds as in stressgen.py's DOMAINS table). */
static void fill_span(uint8_t *p, const stress_span *s, uint64_t *st) {
  uint32_t n = s->len, span = (uint32_t)s->hi - s->lo + 1u;
  switch (s->kind) {
  case 0: for (uint32_t i = 0; i < n; i += 8) { uint64_t r = rng(st); for (uint32_t j = 0; j < 8 && i + j < n; j++) p[i + j] = (uint8_t)(r >> (8 * j)); } break;
  case 1: for (uint32_t i = 0; i < n; i++) { uint64_t r = rng(st); uint32_t e = 1 + (uint32_t)(r % 15), m = (uint32_t)(r >> 8) & 7; if (e == 15 && m == 7) m = 6; p[i] = (uint8_t)(((r >> 16) & 1) << 7 | e << 3 | m); } break;
  case 2: { static const uint8_t v[5] = {0x00, 0x38, 0xb8, 0x40, 0xc0}; for (uint32_t i = 0; i < n; i++) p[i] = v[rng(st) % 5]; } break;
  case 3: for (uint32_t i = 0; i + 1 < n; i += 2) { uint64_t r = rng(st); uint32_t e = s->lo + (uint32_t)(r % span), m = (uint32_t)(r >> 16) & 0x7f, g = s->sign ? (uint32_t)(r >> 24) & 1 : 0;
      uint16_t c = (uint16_t)(g << 15 | e << 7 | m); p[i] = (uint8_t)c; p[i + 1] = (uint8_t)(c >> 8); } break;
  case 4: for (uint32_t i = 0; i + 3 < n; i += 4) { uint64_t r = rng(st); uint32_t e = s->lo + (uint32_t)(r % span), m = (uint32_t)(r >> 16) & 0x7fffff, g = s->sign ? (uint32_t)(r >> 40) & 1 : 0;
      uint32_t c = g << 31 | e << 23 | m; memcpy(p + i, &c, 4); } break;
  case 6: for (uint32_t i = 0; i + 1 < n; i += 2) { uint64_t r = rng(st); uint16_t c = stress_codes[s->lo + (uint32_t)(r % s->hi)];
      p[i] = (uint8_t)c; p[i + 1] = (uint8_t)(c >> 8); } break;
  case 7: for (uint32_t i = 0; i + 1 < n; i += 2) { uint64_t r = rng(st); uint32_t e = s->lo + (uint32_t)(r % span), m = (uint32_t)(r >> 16) & 7, g = s->sign ? (uint32_t)(r >> 24) & 1 : 0;
      uint16_t c = (uint16_t)(g << 15 | e << 7 | m << 4); p[i] = (uint8_t)c; p[i + 1] = (uint8_t)(c >> 8); } break;
  case 8: for (uint32_t i = 0; i + 1 < n; i += 2) { uint64_t r = rng(st); uint32_t e = s->lo + (uint32_t)(r % span), m = (uint32_t)(r >> 16) & 0x7f, g = s->sign ? (uint32_t)(r >> 24) & 1 : 0;
      const uint8_t *k = p + i + s->ref; uint16_t c = (k[0] | k[1]) ? (uint16_t)(g << 15 | e << 7 | m) : s->pad; p[i] = (uint8_t)c; p[i + 1] = (uint8_t)(c >> 8); } break;
  default: memset(p, 0, n);
  }
}
/* Whole window: the coverage builds' 0x5A filler, seeded inputs, 0xA5 over every output span. */
static void fill_window(const stress_program *P, unsigned prog_index, unsigned seed_index, uint8_t *w) {
  memset(w, 0x5a, P->window);
  for (unsigned k = 0; k < P->nin; k++) {
    uint64_t st = (uint64_t)STRESS_SEED(seed_index) << 32 ^ (uint64_t)(prog_index + 1) << 16 ^ k;
    for (uint32_t r = 0; r < (P->in[k].rep ? P->in[k].rep : 1u); r++) fill_span(w + P->in[k].off + r * P->in[k].stride, &P->in[k], &st);
  }
  for (unsigned k = 0; k < P->nout; k++) memset(w + P->out[k][0], 0xa5, P->out[k][1]);
}
static inline uint64_t hash_update(uint64_t h, const uint8_t *p, uint32_t n) {
  uint32_t i = 0;
  for (; i + 8 <= n; i += 8) { uint64_t w; memcpy(&w, p + i, 8); h = (h ^ w) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
  for (; i < n; i++) { h = (h ^ p[i]) * 0x100000001B3ull; h ^= h >> 29; }
  return h;
}
static uint64_t hash_window(const stress_program *P, const uint8_t *w) { return hash_update(0x243F6A8885A308D3ull ^ P->window, w, P->window) ^ 0x5157ull; }
static uint64_t hash_outputs(const stress_program *P, const uint8_t *w) {
  uint64_t h = 0x13198A2E03707344ull; for (unsigned k = 0; k < P->nout; k++) h = hash_update(h, w + P->out[k][0], P->out[k][1]); return h;
}
#ifdef STRESS_NATIVE
/* Exported for the expectation generator: the same fill and hashes the ELF uses. */
void stress_fill(const stress_program *P, unsigned prog_index, unsigned seed_index, uint8_t *w) { fill_window(P, prog_index, seed_index, w); }
uint64_t stress_hash_window(const stress_program *P, const uint8_t *w) { return hash_window(P, w); }
uint64_t stress_hash_outputs(const stress_program *P, const uint8_t *w) { return hash_outputs(P, w); }
#endif

enum { R_OK, R_HASH, R_TIMEOUT, R_BUSY, R_LOAD, R_START, R_HALT, R_UNCHECKED, R_NREASONS };
static const char *const reason_name[] = {"ok", "hash", "atlas-timeout", "atlas-busy-after-timeout", "load", "start", "bad-halt", "unchecked"};

/* Measurements printed at the end of a run: wall cycles, Atlas start-to-completion cycles, the longest iteration, the most status
 * polls any completed launch needed (the budget is STRESS_POLLS), and the stack high-water mark (target build only). */
static uint64_t stress_launch_cycles, stress_launch_t0;
static uint32_t stress_max_polls;

/* Atlas STATUS: bit 0 halted, bits 2:1 halt reason (0 none, 1 illegal instruction, 2 ECALL, 3 EBREAK). A chip reset leaves Atlas
 * halted with reason 0. Every compiler stream drains its engines before its ECALL, so reason 2 is also quiescent. A fault halt
 * (reason 1 or 3) or a core that keeps running is not: then the run stops before its first fill and asks for a chip reset. */
static int atlas_quiescent_at_start(const atlas_host_mmio *m, uint32_t *status) {
  uintptr_t st = ATLAS_CSR_BASE + ATLAS_CSR_STATUS, rt = ATLAS_CSR_BASE + ATLAS_CSR_RETIRED;
  uint32_t s = 0;
  for (uint32_t n = 0; n < STRESS_POLLS && !((s = m->read32(m->context, st)) & 1u); n++) {}
  *status = s;
  if (!(s & 1u) || ((s >> 1) & 3u) == 1u || ((s >> 1) & 3u) == 3u) return 0;
  uint32_t r0 = m->read32(m->context, rt);
  for (uint32_t n = 0; n < 1000u; n++) if (m->read32(m->context, st) != s) return 0;
  return m->read32(m->context, rt) == r0; /* halted: the retired count must not move */
}

/* Bounded wait that also records the poll count of every completed launch. */
static atlas_host_result atlas_wait_counted(atlas_host *h, int record) {
  for (uint32_t n = 1; n <= STRESS_POLLS; n++) {
    atlas_host_result r = atlas_host_poll(h);
    if (r != ATLAS_HOST_BUSY) { if (record && n > stress_max_polls) stress_max_polls = n; return r; }
  }
  return ATLAS_HOST_TIMEOUT;
}

/* Before touching VMEM or IMEM. Q_OK: no launch outstanding, or the outstanding one (an earlier timeout) has now ended by ECALL.
 * Q_BUSY: still running after one more bounded wait; the caller skips the launch without writing VMEM. Q_FAULT: the outstanding
 * launch ended in a fault halt, so its engines may still be active; the runtime keeps ownership and the caller stops the run. */
enum { Q_OK, Q_BUSY, Q_FAULT };
static int atlas_quiet(atlas_host *h) {
  if (!h->active) return Q_OK;
  atlas_host_result r = atlas_wait_counted(h, 0);
  return r == ATLAS_HOST_OK ? Q_OK : (r == ATLAS_HOST_TIMEOUT || r == ATLAS_HOST_BUSY) ? Q_BUSY : Q_FAULT;
}
__attribute__((unused)) static int atlas_begin(atlas_host *h, const stress_program *P) {
  if (atlas_host_load(h, P->program, P->words) != ATLAS_HOST_OK) return R_LOAD;
  atlas_host_buffer b = {P->base, P->window, ATLAS_HOST_DEVICE_READ_WRITE};
  stress_launch_t0 = cycles();
  return atlas_host_start(h, &b, 1) == ATLAS_HOST_OK ? R_OK : R_START;
}
/* atlas_begin without the IMEM load, for a program already resident (mxu-stress loads once, launches many times). */
__attribute__((unused)) static int atlas_launch(atlas_host *h, const stress_program *P) {
  atlas_host_buffer b = {P->base, P->window, ATLAS_HOST_DEVICE_READ_WRITE};
  stress_launch_t0 = cycles();
  return atlas_host_start(h, &b, 1) == ATLAS_HOST_OK ? R_OK : R_START;
}
/* R_TIMEOUT keeps the launch outstanding (checked again by atlas_quiet); any other non-ECALL end is R_HALT, which stops the run. */
static int atlas_end(atlas_host *h) {
  atlas_host_result r = atlas_wait_counted(h, 1);
  if (r == ATLAS_HOST_OK) stress_launch_cycles += cycles() - stress_launch_t0;
  return r == ATLAS_HOST_OK ? R_OK : r == ATLAS_HOST_TIMEOUT ? R_TIMEOUT : R_HALT;
}

/* Stack high-water mark: paint the free stack below the caller's frame at start, and find the deepest overwritten word at the end. */
#ifdef STRESS_NATIVE
static void stack_paint(void) {}
static uint32_t stack_used(void) { return 0; }
#else
extern uint32_t __stack_start[], __stack_end[];
#define STRESS_STACK_PAINT 0x57AC57ACu
static void stack_paint(void) {
  uintptr_t sp; __asm__ volatile("mv %0, sp" : "=r"(sp));
  for (volatile uint32_t *p = __stack_start; (uintptr_t)p + 256u < sp; p++) *p = STRESS_STACK_PAINT;
}
static uint32_t stack_used(void) {
  const volatile uint32_t *p = __stack_start;
  while (p < __stack_end && *p == STRESS_STACK_PAINT) p++;
  return (uint32_t)((uintptr_t)__stack_end - (uintptr_t)p);
}
#endif
#endif

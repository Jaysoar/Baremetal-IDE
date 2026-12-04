#!/usr/bin/env python3
"""Generate the mxu0-stress Atlas program, its data and the correct answers.

Workload (worst-case MXU0 power): two independent 32x32x192 FP8 matmuls, X and Y, interleaved
one matmul at a time on MXU0, output-stationary over K:

    C_X = sum_k A_Xk . B_Xk    (acc0, weight slot 0)      k = 0..5
    C_Y = sum_k A_Yk . B_Yk    (acc1, weight slot 1)

Every matmul pushes a new weight tile and every 32 cycles a new matmul starts. A pass is 12 matmuls
in 385 cycles (one extra cycle at the pass boundary, as in perf_mm_mxu0_64x64x128.S), so MXU0's
array is busy 384/385 of the time. All operands stay in mregs (Penguin has no DRAM):

    m0-m5   A_X0..5     m6-m11  A_Y0..5      (FP8 activations)
    m12-m17 B_X0..5^T   m18-m23 B_Y0..5^T    (FP8 weights, pre-transposed for VMATPUSH.W)
    m24-m25 G_X         m26-m27 G_Y          (BF16 correct answers, lanes 0-15 / 16-31)
    m28-m29 C_X         m30-m31 C_Y          (BF16 pops; the VPU check works in place here)

Each pass's pops are checked on chip while the next pass runs: the VPU computes
S = (C_X - G_X) + (C_Y - G_Y) and its row sums, VSTOREs them to VMEM, and the Atlas scalar core
ORs the 32 row sums together. Correct results give exactly +0 everywhere, so any nonzero word
(a wrong value, NaN or Inf) is a failure. The MXU only reads m0-m23 and the VPU/VSTORE only
m24-m31, so no mreg bank ever has two readers in the same cycle.

The host (apps/mxu0-stress/src/main.c) copies the tiles into VMEM, writes the program into IMEM,
starts Atlas, and sets a stop flag in VMEM once `seconds` have elapsed. Atlas then finishes and
checks the last pass and reports through its DBG CSRs:
    DBG0 = 1 pass / 2 fail, DBG1 = number of passes checked (on a fail: passes before the failure,
    give or take one).
Atlas has no interrupt line to the CPU, so after writing DBG0 it DMAs a 1 into CLINT msip (hart 0)
to wake the CPU, which sleeps in wfi meanwhile.

Outputs (committed, so the lab build needs neither this script nor chipyard):
    gen/mxu0_stress.S              the scheduled Atlas assembly, cycle-annotated
    include/mxu0_stress_gen.h      program words, VMEM image and layout constants

Usage:
    python3 gen/gen_mxu0_stress.py [--pattern toggle|random] [--seed N] [--atlas <sp26-atlas-acc>]

Needs gcc and numpy, and sp26-atlas-acc (for assembler.py and the MXU0 reference model).
"""

import argparse
import ctypes
import os
import subprocess
import sys
import tempfile
import textwrap

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
APP = os.path.dirname(HERE)
DEFAULT_ATLAS = os.path.normpath(os.path.join(APP, "../../../chipyard/generators/sp26-atlas-acc"))

TILE = 32
K = 6                       # K-tiles per matmul: 6 x 32 = 192
TILE_BYTES = 1024

# mreg map
AX, AY, BX, BY = 0, 6, 12, 18
GX, GY, CX, CY = 24, 26, 28, 30
N_INPUT_MREGS = 28          # m0-m27 are VLOADed from VMEM tiles 0-27 (tile i -> m_i)

# VMEM layout (Atlas-side byte offsets; the host sees VMEM at 0x20000000). Scalar LW/SW take byte
# addresses, but VLOAD/VSTORE take 32-bit word addresses: VMEM[x[rs1] + (imm12 << 5)] in words, as
# branch_on_accel_result_two_path_compute.S shows (VSTORE at x8=512, LW at byte 2048).
VMEM_CHECK = 0x7000         # 1 KiB: VSTOREd row sums of each pass's check
VMEM_FLAG = 0x7400          # host writes nonzero to stop
VMEM_PROGRESS = 0x7404      # Atlas writes the pass count each pass (liveness)
VMEM_MSIP = 0x7420          # 32 B the host fills with {1, 0, ...}: DMAed to CLINT msip to wake the CPU
VMEM_BYTES = 0x7440
CLINT_MSIP = 0x02000000     # hart 0's msip; Atlas DMA addresses are {dma.base = 0, x[rd]}

# ---------------------------------------------------------------------------------------------
# Timing rules. MXU0: SystolicArraySequencer.scala and perf_mm_mxu0_64x64x128.S. VPU, VSTORE and
# pop latencies: the DELAYs that passing tests in sp26-atlas-acc/baremetal/assembly use.
# DELAY n occupies n+1 issue cycles (the DELAY itself plus n stall cycles).
# ---------------------------------------------------------------------------------------------
MATMUL_STRIDE = 32          # back-to-back compute on read port 0
PUSH_AFTER_MATMUL = 63      # same weight slot: wbuf drain countdown (rows + cols - 2) reaches 0
MATMUL_AFTER_PUSH = 1       # PE(0,j) reads lane j one cycle after the push writes it
ACC_REUSE = 64              # same accumulator: previous compute's row 0 written back
POP_DONE = 32               # VMATPOP.BF16; DELAY 31; consumer
VPU_PAIR = 65               # VSUB/VADD.BF16 on a BF16 pair; DELAY 64; consumer
VPU_ROWSUM = 38             # VREDSUM.ROW.BF16; DELAY 37; consumer
VSTORE_DONE = 34            # VSTORE; DELAY 33; consumer
LW_SPACING = 4              # one scalar load in flight at a time (conservative)
LW_USE = 5                  # LW result usable this many cycles after issue (conservative)
VLOAD_SETUP_DELAY = 40      # setup only, untimed

PASS_LEN = 12 * 32 + 1      # 385 cycles per pass


# ---------------------------------------------------------------------------------------------
# Data
# ---------------------------------------------------------------------------------------------
def valid_e4m3(rng, shape):
    """Random E4M3 bytes with exponent field 1..14: no zero, subnormal or NaN, and the bitwise
    complement of each is also such a value (exponent 15 - e)."""
    s = rng.integers(0, 2, shape)
    e = rng.integers(1, 15, shape)
    m = rng.integers(0, 8, shape)
    return ((s << 7) | (e << 3) | m).astype(np.uint8)


def make_tiles(pattern, seed):
    rng = np.random.default_rng(seed)
    if pattern == "random":
        a_x = [valid_e4m3(rng, (TILE, TILE)) for _ in range(K)]
        a_y = [valid_e4m3(rng, (TILE, TILE)) for _ in range(K)]
        bt_x = [valid_e4m3(rng, (TILE, TILE)) for _ in range(K)]
        bt_y = [valid_e4m3(rng, (TILE, TILE)) for _ in range(K)]
    elif pattern == "toggle":
        # Activations: consecutive rows (one per cycle into the array) are bitwise complements.
        def act():
            v = valid_e4m3(rng, (TILE,))
            return np.array([v if r % 2 == 0 else ~v for r in range(TILE)], dtype=np.uint8)
        # Weights: each push into a slot complements every weight register (B_k = ~B_{k-1};
        # K is even, so B_0 and B_5 are complements too and the pass wrap toggles as well).
        def chain():
            b = [valid_e4m3(rng, (TILE, TILE))]
            for _ in range(K - 1):
                b.append(~b[-1])
            return b
        a_x = [act() for _ in range(K)]
        a_y = [act() for _ in range(K)]
        bt_x, bt_y = chain(), chain()
    else:
        raise ValueError(pattern)
    return a_x, a_y, bt_x, bt_y


def e4m3_to_float(b):
    b = np.asarray(b, dtype=np.int64)
    s = np.where(b & 0x80, -1.0, 1.0)
    e = (b >> 3) & 0xF
    m = b & 0x7
    return s * np.where(e == 0, m / 8.0 * 2.0 ** -6, (1 + m / 8.0) * 2.0 ** (e - 7))


def bf16_to_float(u16):
    return (np.asarray(u16, dtype=np.uint32) << 16).view(np.float32).astype(np.float64)


def sa_reference(atlas, a_tiles, bt_tiles):
    """Bit-exact MXU0 result (BF16 bits, 32x32) of sum_k A_k . B_k, accumulated K-tile by K-tile
    through the BF16 accumulator exactly as VMATMUL then VMATMUL.ACC do."""
    hdr = os.path.join(atlas, "baremetal/generators/software_models/mxu0_sa")
    src = textwrap.dedent("""\
        #include <stdint.h>
        #include <stdbool.h>
        #include <stdlib.h>
        #include <string.h>
        #include "fp_formats.h"
        #include "converters.h"
        #include "systolic_array_model.h"
        #include "systolic_array_linear.h"
        void sa_bf16(const uint8_t *x, const uint8_t *w, int k, uint16_t *out) {
            sa_linear_init_luts();
            SystolicArrayParams p; p.rows = 32; p.cols = 32;
            sa_linear_call(&p, x, w, NULL, 32, k, 32, 0, OutputFmtSel_OutBF16, out);
        }
        """)
    kk = TILE * len(a_tiles)
    x = np.ascontiguousarray(np.concatenate(a_tiles, axis=1), dtype=np.uint8)    # [32, K*32]
    w = np.ascontiguousarray(np.concatenate(bt_tiles, axis=1), dtype=np.uint8)   # [32 out, K*32]
    out = np.empty((TILE, TILE), dtype=np.uint16)
    with tempfile.TemporaryDirectory(prefix="mxu0_stress_ref_") as d:
        c, so = os.path.join(d, "ref.c"), os.path.join(d, "ref.so")
        with open(c, "w") as f:
            f.write(src)
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-Wno-unused-function", f"-I{hdr}",
                        "-o", so, c, "-lm"], check=True)
        lib = ctypes.CDLL(so)
        u8p, u16p = ctypes.POINTER(ctypes.c_uint8), ctypes.POINTER(ctypes.c_uint16)
        lib.sa_bf16.argtypes = [u8p, u8p, ctypes.c_int, u16p]
        lib.sa_bf16(x.ctypes.data_as(u8p), w.ctypes.data_as(u8p), kk, out.ctypes.data_as(u16p))
    # Sanity check of the model call (layout/transposition), not of rounding.
    ref = e4m3_to_float(x) @ e4m3_to_float(w).T
    got = bf16_to_float(out)
    scale = np.abs(e4m3_to_float(x)) @ np.abs(e4m3_to_float(w)).T
    err = np.max(np.abs(got - ref) / np.maximum(scale, 1e-30))
    assert err < 0.05, f"reference model disagrees with float matmul (max rel err {err:.3g})"
    assert np.all((out & 0x7F80) != 0x7F80), "correct answer contains Inf/NaN"
    return out


def bf16_pair_bytes(c):
    """A BF16 32x32 tile as the two mregs VMATPOP.BF16 writes: lanes 0-15, then lanes 16-31."""
    lo = np.ascontiguousarray(c[:, :16]).astype("<u2").tobytes()
    hi = np.ascontiguousarray(c[:, 16:]).astype("<u2").tobytes()
    return lo, hi


# ---------------------------------------------------------------------------------------------
# Scheduling
# ---------------------------------------------------------------------------------------------
class Timeline:
    """Instructions at explicit issue cycles; gaps become DELAY (or NOP for a 1-cycle gap)."""

    def __init__(self, length=None):
        self.length = length
        self.slots = {}

    def free(self, c):
        return c not in self.slots and (self.length is None or 0 <= c < self.length)

    def at(self, c, ins, note=""):
        assert self.free(c), f"cycle {c} already holds {self.slots.get(c)}"
        self.slots[c] = (ins, note)
        return c

    def place(self, earliest, ins, note=""):
        c = earliest
        while not self.free(c):
            c += 1
            assert self.length is None or c < self.length, f"no room for {ins} after cycle {earliest}"
        return self.at(c, ins, note)

    def place_pair(self, earliest, ins, ins2, note=""):
        """A branch and its delay slot on two consecutive free cycles."""
        c = earliest
        while not (self.free(c) and self.free(c + 1)):
            c += 1
            assert self.length is None or c + 1 < self.length, f"no room for {ins}"
        self.at(c, ins, note)
        self.at(c + 1, ins2, "(delay slot)")
        return c

    def place_mod(self, earliest, ins, note=""):
        """Place at the first free cycle >= earliest, wrapping into the next pass (the body is a
        loop, so absolute cycle t runs at t mod length, one iteration later). Returns absolute t."""
        t = earliest
        while not self.free(t % self.length):
            t += 1
        self.at(t % self.length, ins, note + (" (prev pass)" if t >= self.length else ""))
        return t

    def lines(self, end=None):
        end = self.length if end is None else end
        out, c = [], 0
        cycles = sorted(self.slots)
        while c < end:
            if c in self.slots:
                ins, note = self.slots[c]
                out.append(f"    {ins:<34}# c{c}{' ' + note if note else ''}")
                c += 1
            else:
                nxt = min([x for x in cycles if x > c] + [end])
                gap = nxt - c
                out.append(f"    {'NOP' if gap == 1 else f'DELAY {gap - 1}':<34}# c{c}..c{nxt - 1}")
                c = nxt
        return out


def beat_times():
    """(push cycle, matmul cycle, slot/acc, k) for the 12 matmuls of a pass, relative to the
    pass start. Beat 0 is 33 cycles: it also pops acc0 (see the body)."""
    beats = [(0, 2, 0, 0), (32, 34, 1, 0)]
    for b in range(2, 12):
        beats.append((1 + 32 * b, 2 + 32 * b, b % 2, b // 2))
    return beats


def verify_mxu_rules(beats, pops):
    """Check the MXU0 spacing rules over three consecutive passes."""
    ev = []
    for p in range(3):
        o = p * PASS_LEN
        for push, mm, s, k in beats:
            ev.append(("push", push + o, s))
            ev.append(("mm", mm + o, s))
        if p:
            for q, s in pops:
                ev.append(("pop", q + o, s))
    mms = sorted(t for kind, t, _ in ev if kind == "mm")
    assert all(b - a >= MATMUL_STRIDE for a, b in zip(mms, mms[1:])), "matmul stride"
    for s in (0, 1):
        pushes = sorted(t for kind, t, x in ev if kind == "push" and x == s)
        mm_s = sorted(t for kind, t, x in ev if kind == "mm" and x == s)
        pops_s = sorted(t for kind, t, x in ev if kind == "pop" and x == s)
        for t in pushes:                       # push after the previous matmul on this slot
            prev = [m for m in mm_s if m < t]
            assert not prev or t - prev[-1] >= PUSH_AFTER_MATMUL, f"slot {s} push at {t}"
        for m in mm_s:                         # matmul after its push, and accumulator reuse
            prev_push = max(u for u in pushes if u < m)
            assert m - prev_push >= MATMUL_AFTER_PUSH, f"slot {s} matmul at {m}"
            prev = [x for x in mm_s if x < m]
            assert not prev or m - prev[-1] >= ACC_REUSE, f"acc {s} matmul at {m}"
        for q in pops_s:
            prev = [x for x in mm_s if x < q]
            assert q - prev[-1] >= ACC_REUSE, f"acc {s} pop at {q}"
    allp = sorted(t for kind, t, _ in ev if kind == "push")
    assert all(b - a >= 32 for a, b in zip(allp, allp[1:])), "push port stride"


def mxu_beats(tl, beats, with_pops):
    for push, mm, s, k in beats:
        a = (AX if s == 0 else AY) + k
        b = (BX if s == 0 else BY) + k
        name = "X" if s == 0 else "Y"
        tl.at(push, f"VMATPUSH.W.MXU0 {s}, {b}", f"slot{s} <- B_{name}{k}^T (m{b})")
        op = "VMATMUL.MXU0" if k == 0 else "VMATMUL.ACC.MXU0"
        tl.at(mm, f"{op} {s}, {a}, {s}", f"acc{s} {'=' if k == 0 else '+='} A_{name}{k}.B_{name}{k}")
    if with_pops:
        tl.at(1, f"VMATPOP.BF16.MXU0 {CX}, 0", "m28,29 <- acc0 (C_X of the previous pass)")
        tl.at(33, f"VMATPOP.BF16.MXU0 {CY}, 1", "m30,31 <- acc1 (C_Y of the previous pass)")


def check_chain(tl, pop_x, pop_y, place):
    """The VPU check of the popped results. Returns the cycle the row sums are in VMEM."""
    t = place(pop_x + POP_DONE, f"VSUB.BF16 {CX}, {CX}, {GX}", "D_X = C_X - G_X (in place)")
    t = place(max(t + VPU_PAIR, pop_y + POP_DONE), f"VSUB.BF16 {CY}, {CY}, {GY}", "D_Y = C_Y - G_Y")
    t = place(t + VPU_PAIR, f"VADD.BF16 {CX}, {CX}, {CY}", "S = D_X + D_Y")
    t = place(t + VPU_PAIR, f"VREDSUM.ROW.BF16 {CY}, {CX}", "m30 row i = sum_j S[i,j]")
    t = place(t + VPU_ROWSUM, f"VSTORE {CY}, x9, 0", "row sums -> VMEM check area")
    return t + VSTORE_DONE


def lw_or_chain(start, place):
    """32 loads of the row sums (one word per row) ORed into x20. Returns the last OR cycle."""
    regs = ["x5", "x6", "x7", "x8"]
    lws, ors = [], []
    t = start
    for i in range(TILE):
        t = place(t, f"LW {regs[i % 4]}, x10, {32 * i}", f"row sum {i}")
        lws.append(t)
        ors.append(place(t + LW_USE, f"OR x20, x20, {regs[i % 4]}", ""))
        t += LW_SPACING
    for i in range(TILE - 4):                 # each OR reads its register before the reuse
        assert ors[i] < lws[i + 4] + 3, f"OR {i} too late"
    return lws, ors


def build_program():
    beats = beat_times()
    pops = [(1, 0), (33, 1)]
    verify_mxu_rules(beats, pops)
    L = PASS_LEN
    asm = []

    # ---- setup (untimed) ----
    asm += ["# ---- setup: registers, then VLOAD every operand and correct answer into m0-m27 ----",
            f"    LI x9, {VMEM_CHECK // 4:#x}                 # check area, word address (VSTORE)",
            f"    LI x10, {VMEM_CHECK:#x}                # check area, byte address (LW)",
            f"    LI x11, {VMEM_FLAG:#x}                 # stop flag (+4: progress word)",
            "    ADDI x20, x0, 0                   # OR of every check word: nonzero = fail",
            "    ADDI x22, x0, 0                   # passes checked",
            f"    LI x12, {CLINT_MSIP:#x}            # CLINT msip (hart 0)",
            f"    LI x13, {VMEM_MSIP // 4:#x}                # msip data, VMEM word address",
            "    ADDI x14, x0, 32                  # DMA size: one 32 B beat",
            "    DMA.CONFIG x0, 0                  # dma.base = 0: DMA addresses are plain SoC addresses"]
    # The body's first ORs read loads issued at the end of the previous iteration: start at 0.
    asm += [f"    ADDI {r}, x0, 0" for r in ("x5", "x6", "x7", "x8")]
    for i in range(N_INPUT_MREGS):
        asm += [f"    VLOAD {i}, x0, {(i * TILE_BYTES // 4) >> 5}", f"    DELAY {VLOAD_SETUP_DELAY}"]

    # ---- prologue: pass 0 (nothing to pop or check yet), same timing as the body ----
    pro = Timeline(L)
    mxu_beats(pro, beats, with_pops=False)
    asm += ["", "# ---- prologue: first pass, nothing to pop or check yet ----"] + pro.lines()

    # ---- body: one pass, popping and checking the previous one ----
    body = Timeline(L)
    mxu_beats(body, beats, with_pops=True)
    body.at(L - 2, "BEQ x21, x0, loop", "keep going until the host sets the stop flag")
    body.at(L - 1, "ADDI x22, x22, 1", "(delay slot) one more pass checked")
    ready = check_chain(body, 1, 33, body.place)
    lws, ors = lw_or_chain(ready, body.place_mod)
    # Fail branch once the (wrapped) ORs of the previous pass's check are in.
    body.place_pair(ors[-1] % L + 1 if ors[-1] >= L else ors[-1] + 1,
                    "BNE x20, x0, fail", "NOP", "a check word was nonzero")
    # Stop flag and progress word, away from the row-sum loads.
    busy = {t % L for t in lws}
    fl = next(c for c in range(150, L) if body.free(c) and all((c - b) % L >= LW_SPACING and (b - c) % L >= LW_SPACING for b in busy))
    body.at(fl, "LW x21, x11, 0", "stop flag")
    body.place(fl + LW_SPACING, "SW x22, x11, 4", "progress word")
    asm += ["", "# ---- body: one pass per iteration; pops and checks the previous pass ----", "loop:"] + body.lines()

    # ---- epilogue: the loads of this iteration's check, then pop and check the last pass ----
    epi = Timeline()
    for c, (ins, note) in body.slots.items():          # the wrapped loads/ORs of the last check
        if note.endswith("(prev pass)"):
            epi.at(c, ins, note.replace(" (prev pass)", ""))
    q0 = epi.place(1, f"VMATPOP.BF16.MXU0 {CX}, 0", "C_X of the last pass")
    q1 = epi.place(33, f"VMATPOP.BF16.MXU0 {CY}, 1", "C_Y of the last pass")
    ready = check_chain(epi, q0, q1, epi.place)
    _, e_ors = lw_or_chain(ready, epi.place)
    t = epi.place_pair(e_ors[-1] + 1, "BNE x20, x0, fail", "NOP")
    t = epi.place(t + 2, "ADDI x22, x22, 1", "the last pass")
    t = epi.place(t + 1, "SW x22, x11, 4")
    t = epi.place(t + 1, "CSRW x22, 0xC11", "DBG1 = passes checked")
    t = epi.place(t + 1, "ADDI x1, x0, 1")
    t = epi.place(t + 1, "CSRRW x0, 0xC10, x1", "DBG0 = 1: pass")
    t = epi.place(t + 1, "DMA.STORE x12, x13, x14, 0", "raise msip: wake the CPU")
    t = epi.place(t + 1, "DMA.WAIT 0")
    t = epi.place(t + 1, "ECALL")
    asm += ["", "# ---- epilogue (host set the stop flag): pop and check the last pass ----"] + epi.lines(t + 1)

    asm += ["", "# ---- a check failed: report and stop ----", "fail:",
            "    CSRW x22, 0xC11                   # DBG1 = passes checked before this one (+-1)",
            "    ADDI x1, x0, 2",
            "    DELAY 400                         # let MXU0/VPU/LSU drain",
            "    CSRRW x0, 0xC10, x1               # DBG0 = 2: fail",
            "    DMA.STORE x12, x13, x14, 0        # raise msip: wake the CPU",
            "    DMA.WAIT 0",
            "    ECALL"]
    return asm


# ---------------------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--pattern", choices=["toggle", "random"], default="toggle")
    ap.add_argument("--seed", type=int, default=290)
    ap.add_argument("--atlas", default=os.environ.get("ATLAS_ACC", DEFAULT_ATLAS))
    args = ap.parse_args()

    a_x, a_y, bt_x, bt_y = make_tiles(args.pattern, args.seed)
    g_x = sa_reference(args.atlas, a_x, bt_x)
    g_y = sa_reference(args.atlas, a_y, bt_y)

    vmem = bytearray(VMEM_BYTES)
    tiles = [t.tobytes() for t in a_x + a_y + bt_x + bt_y]
    tiles += list(bf16_pair_bytes(g_x)) + list(bf16_pair_bytes(g_y))
    assert len(tiles) == N_INPUT_MREGS
    for i, t in enumerate(tiles):
        assert len(t) == TILE_BYTES
        vmem[i * TILE_BYTES:(i + 1) * TILE_BYTES] = t
    image = bytes(vmem[:N_INPUT_MREGS * TILE_BYTES])  # check area, flag and progress: host zeroes

    asm = build_program()
    header = [f"# mxu0_stress.S: generated by gen_mxu0_stress.py --pattern {args.pattern} --seed {args.seed}.",
              "# Do not edit; rerun the generator. See the generator's docstring for the design.",
              "# cN = issue cycle within the block (DELAY n takes n+1 cycles)."]
    s_path = os.path.join(HERE, "mxu0_stress.S")
    with open(s_path, "w") as f:
        f.write("\n".join(header + [""] + asm) + "\n")

    with tempfile.TemporaryDirectory(prefix="mxu0_stress_asm_") as d:
        hexf = os.path.join(d, "p.hex")
        subprocess.run([sys.executable, os.path.join(args.atlas, "baremetal/assembler.py"), s_path,
                        "--out-hex", hexf], check=True, stdout=subprocess.DEVNULL)
        words = [int(x, 16) for x in open(hexf).read().split()]

    def arr(name, ws, per=8):
        rows = [", ".join(f"0x{w:08x}u" for w in ws[i:i + per]) for i in range(0, len(ws), per)]
        return [f"static const uint32_t {name}[{len(ws)}] = {{"] + [f"  {r}," for r in rows] + ["};"]

    vm_words = list(np.frombuffer(image, dtype="<u4"))
    h = ["/* USER CODE BEGIN Header */",
         "/**",
         "  ******************************************************************************",
         "  * @file           : mxu0_stress_gen.h",
         "  * @brief          : Atlas program, VMEM image and layout constants for mxu0-stress.",
         f"  *                   Generated by gen/gen_mxu0_stress.py --pattern {args.pattern} --seed {args.seed}.",
         "  *                   Do not edit; rerun the generator.",
         "  ******************************************************************************",
         "  * @attention",
         "  *",
         "  * This software is licensed under terms that can be found in the LICENSE file",
         "  * in the root directory of this software component.",
         "  * If no LICENSE file comes with this software, it is provided AS-IS.",
         "  *",
         "  ******************************************************************************",
         "  */",
         "/* USER CODE END Header */",
         "",
         "/* Define to prevent recursive inclusion -------------------------------------*/",
         "#ifndef __MXU0_STRESS_GEN_H",
         "#define __MXU0_STRESS_GEN_H",
         "",
         "#ifdef __cplusplus",
         'extern "C" {',
         "#endif",
         "",
         "/* Includes ------------------------------------------------------------------*/",
         "",
         "/* Private includes ----------------------------------------------------------*/",
         "/* USER CODE BEGIN Includes */",
         "#include <stdint.h>",
         "/* USER CODE END Includes */",
         "",
         "/* Private defines -----------------------------------------------------------*/",
         "/* USER CODE BEGIN Private defines */",
         "",
         f'#define MXU0_STRESS_PATTERN         "{args.pattern}"',
         f"#define MXU0_STRESS_SEED            {args.seed}",
         f"#define MXU0_STRESS_PASS_CYCLES     {PASS_LEN}u         // Atlas cycles per pass (12 matmuls)",
         "",
         "// Atlas-side VMEM byte offsets (the CPU sees VMEM at 0x20000000)",
         f"#define MXU0_STRESS_VMEM_CHECK      0x{VMEM_CHECK:x}u     // 1 KiB: row sums of each pass's check",
         f"#define MXU0_STRESS_VMEM_FLAG       0x{VMEM_FLAG:x}u     // nonzero: Atlas finishes the pass and stops",
         f"#define MXU0_STRESS_VMEM_PROGRESS   0x{VMEM_PROGRESS:x}u     // passes checked so far",
         f"#define MXU0_STRESS_VMEM_MSIP       0x{VMEM_MSIP:x}u     // 32 B {{1, 0, ...}}: Atlas DMAs it to CLINT msip when done",
         "",
         "/* USER CODE END Private defines */",
         "",
         "/* Exported types ------------------------------------------------------------*/",
         "/* USER CODE BEGIN ET */",
         "",
         "/* USER CODE END ET */",
         "",
         "/* Exported constants --------------------------------------------------------*/",
         "/* USER CODE BEGIN EC */",
         "",
         "// Atlas program, written to IMEM from word 0",
         ]
    h += arr("mxu0_stress_program", words) + [""]
    h += ["// VMEM image from offset 0: tile i (1 KiB) is VLOADed into m_i"]
    h += arr("mxu0_stress_vmem", vm_words)
    h += ["",
          "/* USER CODE END EC */",
          "",
          "/* Exported macro ------------------------------------------------------------*/",
          "/* USER CODE BEGIN EM */",
          "",
          "/* USER CODE END EM */",
          "",
          "/* Exported functions prototypes ---------------------------------------------*/",
          "/* USER CODE BEGIN EFP */",
          "",
          "/* USER CODE END EFP */",
          "",
          "#ifdef __cplusplus",
          "}",
          "#endif",
          "",
          "#endif /* __MXU0_STRESS_GEN_H */"]
    h_path = os.path.join(APP, "include", "mxu0_stress_gen.h")
    os.makedirs(os.path.dirname(h_path), exist_ok=True)
    with open(h_path, "w") as f:
        f.write("\n".join(h) + "\n")
    print(f"{len(words)} Atlas instructions, {len(image)} B of VMEM data -> {os.path.relpath(h_path)}")


if __name__ == "__main__":
    main()

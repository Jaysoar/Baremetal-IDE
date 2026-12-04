#!/usr/bin/env python3
"""Generate the mxu1-stress Atlas program, its data and the correct answers.

Workload (worst-case MXU1 power): the same two independent 32x32x192 FP8 matmuls as mxu0-stress,
X and Y, output-stationary over K, on MXU1 (the inner-product tree):

    C_X = sum_k A_Xk . B_Xk    (acc0)      k = 0..5
    C_Y = sum_k A_Yk . B_Yk    (acc1)

MXU1 can't start a matmul until the push into its weight slot has finished, nor push into a slot
until the matmul reading it has finished (InnerProductTreesSequencer.scala, wslotComputeReading
and pushWActive). With two slots and a new weight tile for every matmul, the push for the next
matmul and this matmul would need the same issue cycle, so a matmul starts every 33 cycles: MXU1
is busy 32/33 of the time. A pass is 12 matmuls in 396 cycles:

    beat b (33 cycles): VMATMUL[.ACC].MXU1 on slot b%2 ; VMATPUSH.W.MXU1 the other slot (beat b+1)

Beats 0-5 are X's K-chain on acc0 and beats 6-11 Y's on acc1 (MXU1 can reuse an accumulator 4
cycles after the previous matmul on it), while the weight slots alternate every beat. So X is
popped mid-pass and Y at the end, and each pop waits until the last VMATMUL.ACC on its
accumulator has finished reading it (one read port per accumulator buffer).

All operands stay in mregs (Penguin has no DRAM), with the same map as mxu0-stress:

    m0-m5   A_X0..5     m6-m11  A_Y0..5      (FP8 activations)
    m12-m17 B_X0..5^T   m18-m23 B_Y0..5^T    (FP8 weights, pre-transposed for VMATPUSH.W)
    m24-m25 G_X         m26-m27 G_Y          (BF16 correct answers, lanes 0-15 / 16-31)
    m28-m29 C_X         m30-m31 C_Y          (BF16 pops; the VPU check works in place here)

Each pass's pops are checked on chip while the next pass runs: the VPU computes
S = (C_X - G_X) + (C_Y - G_Y) and its row sums, VSTOREs them to VMEM, and the Atlas scalar core
ORs the 32 row sums together. Correct results give exactly +0 everywhere, so any nonzero word
(a wrong value, NaN or Inf) is a failure. The MXU only reads m0-m23 and the VPU/VSTORE only
m24-m31, so no mreg bank ever has two readers in the same cycle.

The host (apps/mxu1-stress/src/main.c) copies the tiles into VMEM, writes the program into IMEM,
starts Atlas, and sets a stop flag in VMEM once `seconds` have elapsed. Atlas then finishes and
checks the last pass and reports through its DBG CSRs:
    DBG0 = 1 pass / 2 fail, DBG1 = number of passes checked (on a fail: passes before the failure,
    give or take one).
Atlas has no interrupt line to the CPU, so after writing DBG0 it DMAs a 1 into CLINT msip (hart 0)
to wake the CPU, which sleeps in wfi meanwhile.

Outputs (committed, so the lab build needs neither this script nor chipyard):
    gen/mxu1_stress.S              the scheduled Atlas assembly, cycle-annotated
    include/mxu1_stress_gen.h      program words, VMEM image and layout constants

Usage:
    python3 gen/gen_mxu1_stress.py [--pattern toggle|random] [--seed N] [--atlas <sp26-atlas-acc>]

Needs gcc and numpy, and sp26-atlas-acc (for assembler.py and the MXU1 reference model).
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
# Timing rules. MXU1: InnerProductTreesSequencer.scala (a matmul accepted at m feeds rows
# m+1..m+32 and writes accumulator row r at m+3+r; a push accepted at u writes columns u+1..u+32;
# each port can take a new command on the last cycle of the previous one) and
# perf_mm_mxu1_64x64x128.S (push at 1, matmul at 33). VPU, VSTORE and pop latencies: the DELAYs
# that passing tests in sp26-atlas-acc/baremetal/assembly use. DELAY n occupies n+1 issue cycles.
# ---------------------------------------------------------------------------------------------
BEAT = 33                   # cycles per matmul (see the docstring)
MATMUL_STRIDE = 32          # back-to-back compute on read port 0
PUSH_STRIDE = 32            # back-to-back pushes on read port 1 (a push to a busy port 1 would
                            # fall back to port 0 and drop the next matmul)
PUSH_AFTER_MATMUL = 32      # same slot: not while the matmul is still reading it
MATMUL_AFTER_PUSH = 32      # same slot: not until the push has written every column
ACC_REUSE = 4               # same accumulator: previous compute's row 0 written back
ACC_READ = 32               # a VMATMUL.ACC reads its accumulator for 32 cycles (one read port)
POP_BEFORE_OVERWRITE = 2    # a pop's row r read (q+r) precedes an overwrite's row r write (m+3+r)
POP_DONE = 33               # VMATPOP.BF16 data lands in the mregs at q+1..q+32
POP_STRIDE = 32             # back-to-back pops on the write ports
VPU_PAIR = 65               # VSUB/VADD.BF16 on a BF16 pair; DELAY 64; consumer
VPU_ROWSUM = 38             # VREDSUM.ROW.BF16; DELAY 37; consumer
VSTORE_DONE = 34            # VSTORE; DELAY 33; consumer
LW_SPACING = 4              # one scalar load in flight: LSU answers 2 cycles after the command
LW_USE = 5                  # ... and the core writes the register back 2 cycles later
VLOAD_SETUP_DELAY = 40      # setup only, untimed

N_BEATS = 12
PASS_LEN = N_BEATS * BEAT   # 396 cycles per pass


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


def beat_matmul(b):
    """(chain 'X'/'Y', k, slot, acc) of beat b."""
    chain = "X" if b < K else "Y"
    return chain, b % K, b % 2, 0 if chain == "X" else 1


def make_tiles(pattern, seed):
    rng = np.random.default_rng(seed)
    if pattern == "random":
        a_x = [valid_e4m3(rng, (TILE, TILE)) for _ in range(K)]
        a_y = [valid_e4m3(rng, (TILE, TILE)) for _ in range(K)]
        bt_x = [valid_e4m3(rng, (TILE, TILE)) for _ in range(K)]
        bt_y = [valid_e4m3(rng, (TILE, TILE)) for _ in range(K)]
    elif pattern == "toggle":
        # Activations: consecutive rows (one per cycle into the trees) are bitwise complements.
        def act():
            v = valid_e4m3(rng, (TILE,))
            return np.array([v if r % 2 == 0 else ~v for r in range(TILE)], dtype=np.uint8)
        a_x = [act() for _ in range(K)]
        a_y = [act() for _ in range(K)]
        # Weights: every push into a slot complements all of its registers. Slot s receives the
        # tiles of beats s, s+2, ... (6 per pass, an even number, so the pass wrap toggles too).
        bt = {}
        for s in (0, 1):
            w = valid_e4m3(rng, (TILE, TILE))
            for i, b in enumerate(range(s, N_BEATS, 2)):
                bt[beat_matmul(b)[:2]] = w if i % 2 == 0 else ~w
        bt_x = [bt[("X", k)] for k in range(K)]
        bt_y = [bt[("Y", k)] for k in range(K)]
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


def ipt_reference(atlas, a_tiles, bt_tiles):
    """Bit-exact MXU1 result (BF16 bits, 32x32) of sum_k A_k . B_k, accumulated K-tile by K-tile
    through the BF16 accumulator exactly as VMATMUL then VMATMUL.ACC do (the IPT model with the
    parameters gen_perf_mm_mxu1_64x64x128.py uses: 32 lanes, vecLen 32, pipeline depth 1)."""
    hdr = os.path.join(atlas, "baremetal/generators/software_models/mxu1_ipt/ipt_c")
    src = textwrap.dedent("""\
        #include "ipt_linear.h"
        void ipt_bf16(const uint8_t *x, const uint8_t *w, int k, uint16_t *out) {
            ipt_linear_init_luts();
            InnerProductTreeParams base;
            base.numLanes = 32; base.vecLen = 32; base.accumIntWidth = 0; base.pipelineCuts = 0;
            InnerProductTreeParams p = IPT_withPipelineDepth(1, &base);
            ipt_linear_call(&p, x, w, NULL, 32, k, 32, 0, OutputFmtSel_OutBF16, out);
        }
        """)
    kk = TILE * len(a_tiles)
    x = np.ascontiguousarray(np.concatenate(a_tiles, axis=1), dtype=np.uint8)    # [32, K*32]
    w = np.ascontiguousarray(np.concatenate(bt_tiles, axis=1), dtype=np.uint8)   # [32 out, K*32]
    out = np.empty((TILE, TILE), dtype=np.uint16)
    with tempfile.TemporaryDirectory(prefix="mxu1_stress_ref_") as d:
        c, so = os.path.join(d, "ref.c"), os.path.join(d, "ref.so")
        with open(c, "w") as f:
            f.write(src)
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-Wno-unused-function", f"-I{hdr}",
                        "-o", so, c, "-lm"], check=True)
        lib = ctypes.CDLL(so)
        u8p, u16p = ctypes.POINTER(ctypes.c_uint8), ctypes.POINTER(ctypes.c_uint16)
        lib.ipt_bf16.argtypes = [u8p, u8p, ctypes.c_int, u16p]
        lib.ipt_bf16(x.ctypes.data_as(u8p), w.ctypes.data_as(u8p), kk, out.ctypes.data_as(u16p))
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
        assert t < 2 * self.length, f"{ins} would run two passes later"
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


def mxu_beats(tl, offset):
    """The 12 matmuls of a pass and the push for each next one, matmul b at offset + 33 b.
    Returns {beat: matmul cycle} relative to the pass start."""
    mm = {}
    for b in range(N_BEATS):
        chain, k, s, acc = beat_matmul(b)
        a = (AX if chain == "X" else AY) + k
        t = BEAT * b
        mm[b] = t
        op = "VMATMUL.MXU1" if k == 0 else "VMATMUL.ACC.MXU1"
        tl.at(offset + t, f"{op} {acc}, {a}, {s}",
              f"acc{acc} {'=' if k == 0 else '+='} A_{chain}{k}.B_{chain}{k} (slot{s})")
        nchain, nk, ns, _ = beat_matmul((b + 1) % N_BEATS)
        nb = (BX if nchain == "X" else BY) + nk
        tl.at(offset + t + 1, f"VMATPUSH.W.MXU1 {ns}, {nb}", f"slot{ns} <- B_{nchain}{nk}^T (m{nb}) for the next matmul")
    return mm


def verify_mxu_rules(mm, pop_x, pop_y):
    """Check the MXU1 spacing rules over three consecutive passes (absolute cycles)."""
    ev = []  # (cycle, kind, slot, acc, accumulate)
    for p in range(3):
        o = p * PASS_LEN
        for b, t in mm.items():
            chain, k, s, acc = beat_matmul(b)
            ev.append((o + t, "mm", s, acc, k > 0))
            ns = beat_matmul((b + 1) % N_BEATS)[2]
            ev.append((o + t + 1, "push", ns, None, None))
        ev.append((o + pop_x, "pop", None, 0, None))
        ev.append((o + pop_y, "pop", None, 1, None))
    ev.sort()
    cycles = [e[0] for e in ev]
    assert len(cycles) == len(set(cycles)), "two MXU1 commands in one cycle"

    def of(kind, **kw):
        return [e for e in ev if e[1] == kind and all(e[{"slot": 2, "acc": 3}[k]] == v for k, v in kw.items())]

    mms, pushes, pops = of("mm"), of("push"), of("pop")
    assert all(b[0] - a[0] >= MATMUL_STRIDE for a, b in zip(mms, mms[1:])), "matmul stride"
    assert all(b[0] - a[0] >= PUSH_STRIDE for a, b in zip(pushes, pushes[1:])), "push stride"
    assert all(b[0] - a[0] >= POP_STRIDE for a, b in zip(pops, pops[1:])), "pop stride"
    for s in (0, 1):
        for u in [e[0] for e in of("push", slot=s)]:
            prev = [e[0] for e in of("mm", slot=s) if e[0] < u]
            assert not prev or u - prev[-1] >= PUSH_AFTER_MATMUL, f"slot {s} push at {u}"
        for m in [e[0] for e in of("mm", slot=s)][1:]:
            prev = [e[0] for e in of("push", slot=s) if e[0] < m]
            assert m - prev[-1] >= MATMUL_AFTER_PUSH, f"slot {s} matmul at {m}"
    for acc in (0, 1):
        comp = of("mm", acc=acc)
        for a, b in zip(comp, comp[1:]):
            assert b[0] - a[0] >= ACC_REUSE, f"acc {acc} reuse at {b[0]}"
        for q in [e[0] for e in of("pop", acc=acc)]:
            prev = [e for e in comp if e[0] < q]
            nxt = [e for e in comp if e[0] > q]
            assert q - prev[-1][0] >= (ACC_READ if prev[-1][4] else ACC_REUSE), f"acc {acc} pop at {q}"
            if nxt:
                assert not nxt[0][4], f"acc {acc}: pop at {q} is followed by an accumulating matmul"
                assert q <= nxt[0][0] + POP_BEFORE_OVERWRITE, f"acc {acc} pop at {q} too late"


def check_chain(tl, pop_x, pop_y, place):
    """The VPU check of the popped results. Returns (row-sum cycle, VSTORE done cycle)."""
    t = place(pop_x + POP_DONE, f"VSUB.BF16 {CX}, {CX}, {GX}", "D_X = C_X - G_X (in place)")
    t = place(max(t + VPU_PAIR, pop_y + POP_DONE), f"VSUB.BF16 {CY}, {CY}, {GY}", "D_Y = C_Y - G_Y")
    t = place(t + VPU_PAIR, f"VADD.BF16 {CX}, {CX}, {CY}", "S = D_X + D_Y")
    r = place(t + VPU_PAIR, f"VREDSUM.ROW.BF16 {CY}, {CX}", "m30 row i = sum_j S[i,j]")
    t = place(r + VPU_ROWSUM, f"VSTORE {CY}, x9, 0", "row sums -> VMEM check area")
    return r, t + VSTORE_DONE


def lw_or_chain(start, place):
    """32 loads of the row sums (one word per row) ORed into x20. Returns the loads and ORs."""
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
    asm += [f"    ADDI {r}, x0, 0" for r in ("x5", "x6", "x7", "x8")]
    for i in range(N_INPUT_MREGS):
        asm += [f"    VLOAD {i}, x0, {(i * TILE_BYTES // 4) >> 5}", f"    DELAY {VLOAD_SETUP_DELAY}"]

    # ---- body: one pass; pops X mid-pass and Y in the loop branch's delay slot ----
    body = Timeline(L)
    mm = mxu_beats(body, 0)
    body.at(L - 2, "BEQ x21, x0, loop", "keep going until the host sets the stop flag")
    pop_y = L - 1
    body.at(pop_y, f"VMATPOP.BF16.MXU1 {CY}, 1", "(delay slot) m30,31 <- acc1 (C_Y)")
    # Pop X as soon as its last VMATMUL.ACC has read acc0, but not before the previous pass's
    # check has finished with m28 (its row sum reads it).
    pop_x = mm[K - 1] + ACC_READ
    while True:
        trial = Timeline(L)
        trial.slots = dict(body.slots)
        px = trial.place(pop_x, f"VMATPOP.BF16.MXU1 {CX}, 0", "m28,29 <- acc0 (C_X)")
        rowsum, ready = check_chain(trial, px, pop_y, trial.place_mod)
        if px + L >= rowsum + VPU_ROWSUM:
            break
        pop_x = px + 1
    body = trial
    verify_mxu_rules(mm, px, pop_y)
    assert pop_y + L >= ready, "next C_Y pop before the VSTORE has read m30"
    lws, ors = lw_or_chain(ready, body.place_mod)
    assert lws[0] >= ready
    body.place_pair(ors[-1] % L + 1 if ors[-1] >= L else ors[-1] + 1,
                    "BNE x20, x0, fail", "NOP", "a check word was nonzero")
    body.place(0, "ADDI x22, x22, 1", "one more pass checked")
    # Stop flag and progress word, away from the row-sum loads.
    busy = {t % L for t in lws}
    fl = next(c for c in range(L) if body.free(c) and all((c - b) % L >= LW_SPACING and (b - c) % L >= LW_SPACING for b in busy))
    body.at(fl, "LW x21, x11, 0", "stop flag")
    body.place(fl + LW_SPACING, "SW x22, x11, 4", "progress word")

    # ---- prologue: the first push, then pass 0 without the previous pass's (wrapped) check ----
    pro = Timeline(L + MATMUL_AFTER_PUSH)
    pro.at(0, f"VMATPUSH.W.MXU1 0, {BX}", f"slot0 <- B_X0^T (m{BX})")
    for c, (ins, note) in body.slots.items():
        if not note.endswith("(prev pass)") and not ins.startswith(("BEQ", "BNE", "ADDI x22", "LW x21", "SW x22")) \
                and note != "(delay slot)" or ins.startswith("VMATPOP"):
            pro.at(c + MATMUL_AFTER_PUSH, ins, note)
    asm += ["", "# ---- prologue: the first push, then pass 0 ----"] + pro.lines()
    asm += ["", "# ---- body: one pass per iteration; also finishes checking the previous pass ----", "loop:"] + body.lines()

    # ---- epilogue: finish checking the last pass (the body's wrapped part) ----
    epi = Timeline()
    for c, (ins, note) in body.slots.items():
        if note.endswith("(prev pass)"):
            epi.at(c, ins, note.replace(" (prev pass)", ""))
    t = epi.place_pair(max(epi.slots) + 1, "BNE x20, x0, fail", "NOP")
    t = epi.place(t + 2, "ADDI x22, x22, 1", "the last pass")
    t = epi.place(t + 1, "SW x22, x11, 4")
    t = epi.place(t + 1, "CSRW x22, 0xC11", "DBG1 = passes checked")
    t = epi.place(t + 1, "ADDI x1, x0, 1")
    t = epi.place(t + 1, "CSRRW x0, 0xC10, x1", "DBG0 = 1: pass")
    t = epi.place(t + 1, "DMA.STORE x12, x13, x14, 0", "raise msip: wake the CPU")
    t = epi.place(t + 1, "DMA.WAIT 0")
    t = epi.place(t + 1, "ECALL")
    asm += ["", "# ---- epilogue (host set the stop flag): finish checking the last pass ----"] + epi.lines(t + 1)

    asm += ["", "# ---- a check failed: report and stop ----", "fail:",
            "    CSRW x22, 0xC11                   # DBG1 = passes checked before this one (+-1)",
            "    ADDI x1, x0, 2",
            "    DELAY 400                         # let MXU1/VPU/LSU drain",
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
    g_x = ipt_reference(args.atlas, a_x, bt_x)
    g_y = ipt_reference(args.atlas, a_y, bt_y)

    vmem = bytearray(VMEM_BYTES)
    tiles = [t.tobytes() for t in a_x + a_y + bt_x + bt_y]
    tiles += list(bf16_pair_bytes(g_x)) + list(bf16_pair_bytes(g_y))
    assert len(tiles) == N_INPUT_MREGS
    for i, t in enumerate(tiles):
        assert len(t) == TILE_BYTES
        vmem[i * TILE_BYTES:(i + 1) * TILE_BYTES] = t
    image = bytes(vmem[:N_INPUT_MREGS * TILE_BYTES])  # check area, flag and progress: host zeroes

    asm = build_program()
    header = [f"# mxu1_stress.S: generated by gen_mxu1_stress.py --pattern {args.pattern} --seed {args.seed}.",
              "# Do not edit; rerun the generator. See the generator's docstring for the design.",
              "# cN = issue cycle within the block (DELAY n takes n+1 cycles)."]
    s_path = os.path.join(HERE, "mxu1_stress.S")
    with open(s_path, "w") as f:
        f.write("\n".join(header + [""] + asm) + "\n")

    with tempfile.TemporaryDirectory(prefix="mxu1_stress_asm_") as d:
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
         "  * @file           : mxu1_stress_gen.h",
         "  * @brief          : Atlas program, VMEM image and layout constants for mxu1-stress.",
         f"  *                   Generated by gen/gen_mxu1_stress.py --pattern {args.pattern} --seed {args.seed}.",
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
         "#ifndef __MXU1_STRESS_GEN_H",
         "#define __MXU1_STRESS_GEN_H",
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
         f'#define MXU1_STRESS_PATTERN         "{args.pattern}"',
         f"#define MXU1_STRESS_SEED            {args.seed}",
         f"#define MXU1_STRESS_PASS_CYCLES     {PASS_LEN}u         // Atlas cycles per pass (12 matmuls)",
         "",
         "// Atlas-side VMEM byte offsets (the CPU sees VMEM at 0x20000000)",
         f"#define MXU1_STRESS_VMEM_CHECK      0x{VMEM_CHECK:x}u     // 1 KiB: row sums of each pass's check",
         f"#define MXU1_STRESS_VMEM_FLAG       0x{VMEM_FLAG:x}u     // nonzero: Atlas finishes the pass and stops",
         f"#define MXU1_STRESS_VMEM_PROGRESS   0x{VMEM_PROGRESS:x}u     // passes checked so far",
         f"#define MXU1_STRESS_VMEM_MSIP       0x{VMEM_MSIP:x}u     // 32 B {{1, 0, ...}}: Atlas DMAs it to CLINT msip when done",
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
    h += arr("mxu1_stress_program", words) + [""]
    h += ["// VMEM image from offset 0: tile i (1 KiB) is VLOADed into m_i"]
    h += arr("mxu1_stress_vmem", vm_words)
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
          "#endif /* __MXU1_STRESS_GEN_H */"]
    h_path = os.path.join(APP, "include", "mxu1_stress_gen.h")
    os.makedirs(os.path.dirname(h_path), exist_ok=True)
    with open(h_path, "w") as f:
        f.write("\n".join(h) + "\n")
    print(f"{len(words)} Atlas instructions, {len(image)} B of VMEM data -> {os.path.relpath(h_path)}")


if __name__ == "__main__":
    main()

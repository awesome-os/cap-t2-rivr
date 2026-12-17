// rivr - RISC-V latency and throughput probes for a CPU model (codegen/cpu.cc):
// cycles per operation of dependent chains and independent streams, by the
// cycle counter of perf_event; on a RISC-V host with V: g++ -O2 rvlat.cc -o
// rvlat (without V: -DSCALAR); taskset -c N ./rvlat [probe]
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include <linux/perf_event.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>

static int fd = -1;
static uint64_t cycles() {
  uint64_t c = 0;
  if (read(fd, &c, sizeof c) != sizeof c)
    return 0;
  return c;
}

#ifdef SCALAR
#define ARCH "+zba,+zbb,+c"
#define VREGS
#define VBODY(name, setup, body, ops)
#define TV(x)
#else
#define ARCH "+v,+zba,+zbb,+c"
#define VREGS , "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24"
#define VBODY(name, setup, body, ops) BODY(name, setup, body, ops)
#define TV(x) T(x),
#endif

#define R4(x) x x x x
#define R16(x) R4(x) R4(x) R4(x) R4(x)
static const long N = 1 << 18;
static const int OPS = 16;
static uint8_t buf[4096] __attribute__((aligned(64)));
static double dbl[64] __attribute__((aligned(64)));

// N iterations of body (asm: %0 the count, %1 buf, %2 dbl) after setup, in
// cycles per op
#define BODY(name, setup, body, ops)                                                   \
  static double name() {                                                               \
    long n = N;                                                                        \
    void* p = buf;                                                                     \
    double* d = dbl;                                                                   \
    uint64_t t0 = cycles();                                                            \
    __asm__ volatile(".option push\n.option arch," ARCH "\n" setup                     \
                     "1:\n" body "addi %0, %0, -1\nbnez %0, 1b\n.option pop\n"         \
                     : "+r"(n), "+r"(p), "+r"(d)                                       \
                     :                                                                 \
                     : "memory", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "a6", "a7", \
                       "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7" VREGS);  \
    return (double)(cycles() - t0) / N / (ops);                                        \
  }

#define VS(e) "vsetvli t0, zero, " e ", m1, ta, ma\n"
#define INT "li t1, 1\nli t2, 3\nmv t3, %1\nsd t3, 0(%1)\n"
#define FP "fld ft0, 0(%2)\nfld ft1, 8(%2)\nfld ft2, 16(%2)\nfld ft3, 24(%2)\n"
#define VEC(e) VS(e) "vmv.v.i v1, 1\nvmv.v.i v2, 1\nvmv.v.i v3, 1\nvmv.v.i v4, 1\n"
#define VF FP VS("e64") "vfmv.v.f v1, ft0\nvfmv.v.f v2, ft1\nvfmv.v.f v3, ft2\nvfmv.v.f v4, ft2\nvfmv.v.f v5, ft2\nvfmv.v.f v6, ft2\nvfmv.v.f v7, ft2\nvfmv.v.f v8, ft2\n"

// dependent chains: latency
BODY(add, INT, R16("add t2, t2, t1\n"), OPS)
BODY(shift, INT, R16("slli t2, t2, 1\n"), OPS)
BODY(sh1add, INT, R16("sh1add t2, t2, t1\n"), OPS)
BODY(mul, INT, R16("mul t2, t2, t1\n"), OPS)
BODY(mulw, INT, R16("mulw t2, t2, t1\n"), OPS)
BODY(ld, INT, R16("ld t3, 0(t3)\n"), OPS)
BODY(lbu, INT "sb zero, 0(%1)\n", R16("lbu t4, 0(t3)\nadd t3, t3, t4\n"), OPS)
BODY(fadd, FP, R16("fadd.d ft0, ft0, ft1\n"), OPS)
BODY(fmul, FP, R16("fmul.d ft0, ft0, ft1\n"), OPS)
BODY(fmadd, FP, R16("fmadd.d ft0, ft0, ft1, ft2\n"), OPS)
BODY(fdiv, FP, R16("fdiv.d ft0, ft3, ft0\n"), OPS)
BODY(fdivs, FP "fcvt.s.d ft0, ft0\nfcvt.s.d ft1, ft1\n", R16("fdiv.s ft0, ft1, ft0\n"), OPS)
BODY(fsqrt, FP, R16("fsqrt.d ft0, ft0\n"), OPS)
BODY(fmvxd, FP, R16("fmv.x.d t4, ft3\nfmv.d.x ft3, t4\n"), OPS)
BODY(fld, FP "li t4, 0\nsd zero, 32(%2)\n", R16("fld ft4, 32(%2)\nfmv.x.d t4, ft4\nadd %2, %2, t4\n"), OPS)
VBODY(vadd8, VEC("e8"), R16("vadd.vv v1, v1, v2\n"), OPS)
VBODY(vadd32, VEC("e32"), R16("vadd.vv v1, v1, v2\n"), OPS)
VBODY(vaddx, VEC("e32"), R16("vadd.vx v1, v1, t1\n"), OPS)
VBODY(vsll, VEC("e16"), R16("vsll.vi v1, v1, 1\n"), OPS)
VBODY(vzext, VEC("e16"), R16("vzext.vf2 v3, v1\nvzext.vf2 v1, v3\n"), OPS * 2)
VBODY(vmul32, VEC("e32"), R16("vmul.vv v1, v1, v2\n"), OPS)
VBODY(vmul16, VEC("e16"), R16("vmul.vx v1, v1, t1\n"), OPS)
VBODY(vfadd, VF, R16("vfadd.vv v1, v1, v2\n"), OPS)
VBODY(vfmul, VF, R16("vfmul.vv v1, v1, v2\n"), OPS)
VBODY(vfmacc, VF, R16("vfmacc.vv v1, v2, v3\n"), OPS)
VBODY(vfdiv, VF, R16("vfdiv.vv v1, v2, v1\n"), OPS)
VBODY(vredsum, VEC("e32"), R16("vredsum.vs v1, v2, v1\n"), OPS)
VBODY(vmsne, VEC("e8"), R16("vmsne.vx v0, v1, zero\nvmerge.vim v1, v1, 1, v0\n"), OPS)
// vector to scalar and back: vmv.x.s and vmv.s.x, csrr vl, vcpop.m
VBODY(vmvxs, VEC("e64"), R16("vmv.s.x v1, t4\nvmv.x.s t4, v1\n"), OPS)
VBODY(vcpop, VEC("e8") "vmset.m v0\nli t4, 0\n", R16("vmv.s.x v2, t4\nvcpop.m t4, v2\n"), OPS)
VBODY(vle, VEC("e8") "li t4, 0\nvmv.v.i v1, 0\nvse8.v v1, (%1)\n", R16("add t5, %1, t4\nvle8.v v1, (t5)\nvmv.x.s t4, v1\n"), OPS)
VBODY(vleff, VEC("e8") "li t4, 0\n", R16("add t5, t0, t4\nvsetvli t5, t5, e8, m1, ta, ma\nvle8ff.v v1, (%1)\ncsrr t4, vl\n"), OPS)
// independent streams: reciprocal throughput
BODY(addT, INT, R4("add t2, t2, t1\nadd t3, t3, t1\nadd t4, t4, t1\nadd t5, t5, t1\n"), OPS)
BODY(mulT, INT, R4("mul t2, t2, t1\nmul t3, t3, t1\nmul t4, t4, t1\nmul t5, t5, t1\n"), OPS)
BODY(ldT, INT, R4("ld t2, 0(%1)\nld t4, 8(%1)\nld t5, 16(%1)\nld t6, 24(%1)\n"), OPS)
BODY(fmaddT, FP, R4("fmadd.d ft4, ft0, ft1, ft2\nfmadd.d ft5, ft0, ft1, ft2\nfmadd.d ft6, ft0, ft1, ft2\nfmadd.d ft7, ft0, ft1, ft2\n"), OPS)
VBODY(vaddT, VEC("e8"), R4("vadd.vv v5, v1, v2\nvadd.vv v6, v1, v2\nvadd.vv v7, v1, v2\nvadd.vv v8, v1, v2\n"), OPS)
VBODY(vmulT, VEC("e32"), R4("vmul.vv v5, v1, v2\nvmul.vv v6, v1, v2\nvmul.vv v7, v1, v2\nvmul.vv v8, v1, v2\n"), OPS)
VBODY(vfmaccT, VF, R4("vfmacc.vv v5, v1, v2\nvfmacc.vv v6, v1, v2\nvfmacc.vv v7, v1, v2\nvfmacc.vv v8, v1, v2\n"), OPS)
VBODY(vleT, VEC("e8"), R4("vle8.v v5, (%1)\nvle8.v v6, (%1)\nvle8.v v7, (%1)\nvle8.v v8, (%1)\n"), OPS)
VBODY(vseT, VEC("e8"), R4("vse8.v v5, (%1)\nvse8.v v6, (%1)\nvse8.v v7, (%1)\nvse8.v v8, (%1)\n"), OPS)
// a load and an add per pair: do the vector load and ALU pipes issue together
VBODY(vleaddT, VEC("e8"), R4("vle8.v v5, (%1)\nvadd.vv v9, v1, v2\nvle8.v v6, (%1)\nvadd.vv v10, v1, v2\n"), OPS / 2)
// load then use, two per group: distinct registers against one reused (no renaming: WAR, WAW)
VBODY(vlduse, VEC("e8"), R4("vle8.v v5, (%1)\nvadd.vv v9, v5, v2\nvle8.v v6, (%1)\nvadd.vv v10, v6, v2\n"), OPS / 2)
VBODY(vlduseR, VEC("e8"), R4("vle8.v v5, (%1)\nvadd.vv v9, v5, v2\nvle8.v v5, (%1)\nvadd.vv v9, v5, v2\n"), OPS / 2)
// two dependent adds, then four independent: in order 8 cycles, out of order 6
VBODY(vinord, VEC("e8"), R4("vadd.vv v1, v1, v2\nvadd.vv v1, v1, v2\nvadd.vv v5, v3, v4\nvadd.vv v6, v3, v4\nvadd.vv v7, v3, v4\nvadd.vv v8, v3, v4\n"), 4)
// a load and its use, the next load waiting for the use to read (no renaming)
VBODY(vldchain, VEC("e8"), R16("vle8.v v5, (%1)\nvadd.vv v1, v1, v5\n"), OPS)
VBODY(vlduse1, VEC("e8"), R16("vle8.v v5, (%1)\nvadd.vv v9, v5, v2\n"), OPS)
BODY(mixT, INT FP, R4("add t2, t2, t1\nld t4, 0(%1)\nfadd.d ft4, ft1, ft2\nadd t3, t3, t1\nld t6, 8(%1)\nfadd.d ft5, ft1, ft2\nadd t5, t5, t1\nadd a6, a6, t1\n"), 8)
BODY(divT, INT "li t2, -1\nsrli t2, t2, 1\nli t4, 7\n", R4("div t3, t2, t4\ndiv t5, t2, t4\ndiv t6, t2, t4\ndiv a6, t2, t4\n"), OPS)
BODY(fdivT, FP, R4("fdiv.d ft4, ft3, ft0\nfdiv.d ft5, ft3, ft0\nfdiv.d ft6, ft3, ft0\nfdiv.d ft7, ft3, ft0\n"), OPS)
BODY(stT, INT, R4("sd t1, 0(%1)\nsd t1, 8(%1)\nsd t1, 16(%1)\nsd t1, 24(%1)\n"), OPS)
BODY(fmulT, FP, R4("fmul.d ft4, ft0, ft1\nfmul.d ft5, ft0, ft1\nfmul.d ft6, ft0, ft1\nfmul.d ft7, ft0, ft1\n"), OPS)
VBODY(vfaddT, VF, R4("vfadd.vv v5, v1, v2\nvfadd.vv v6, v1, v2\nvfadd.vv v7, v1, v2\nvfadd.vv v8, v1, v2\n"), OPS)
VBODY(vaddmulT, VEC("e32"), R4("vadd.vv v5, v1, v2\nvmul.vv v6, v1, v2\nvadd.vv v7, v1, v2\nvmul.vv v8, v1, v2\n"), OPS)
VBODY(vaddfT, VF, R4("vadd.vv v5, v1, v2\nvfadd.vv v6, v1, v2\nvadd.vv v7, v1, v2\nvfadd.vv v8, v1, v2\n"), OPS)
BODY(divvar, INT "li t2, -1\nsrli t2, t2, 1\nli t4, 7\n", R16("div t5, t2, t4\nandi t5, t5, 1\nadd t2, t2, t5\n"), OPS)
BODY(divwvar, INT "li t2, -1\nsrli t2, t2, 33\nli t4, 7\n", R16("divw t5, t2, t4\nandi t5, t5, 1\naddw t2, t2, t5\n"), OPS)
BODY(divsmall, INT "li t2, 1000\nli t4, 7\n", R16("div t5, t2, t4\nandi t5, t5, 1\nadd t2, t2, t5\n"), OPS)
// independent adds behind a vfdiv chain: the vector unit's issue order
VBODY(vdivalone, VF, R4("vfdiv.vv v1, v2, v1\n"), 4)
VBODY(vdivadds, VF,
      R4("vfdiv.vv v1, v2, v1\n" R4("vadd.vv v5, v3, v4\nvadd.vv v6, v3, v4\n")), 4)
// scalar adds behind a vfdiv chain: does the scalar core run ahead
VBODY(vdivsadds, VF,
      R4("vfdiv.vv v1, v2, v1\n" R16("add t2, t2, t1\n")), 4)
// which operations issue together: units shared or apart
BODY(andiT, INT, R4("andi t2, t1, 15\nandi t3, t1, 15\nandi t4, t1, 15\nandi t5, t1, 15\n"), OPS)
BODY(shT, INT, R4("slli t2, t1, 15\nslli t3, t1, 15\nslli t4, t1, 15\nslli t5, t1, 15\n"), OPS)
BODY(minT, INT, R4("minu t2, t1, t6\nminu t3, t1, t6\nminu t4, t1, t6\nminu t5, t1, t6\n"), OPS)
BODY(brT, INT, R4("beq t1, t2, 1b\nadd t3, t1, t1\nbeq t1, t2, 1b\nadd t4, t1, t1\n"), OPS)
BODY(jT, INT, R16("j 2f\n2:\n"), OPS)
BODY(btaken, INT, R16("bne t1, t2, 2f\n2:\n"), OPS)
BODY(ldstT, INT, R4("ld t3, 0(%1)\nsd t1, 8(%1)\nld t4, 16(%1)\nsd t1, 24(%1)\n"), OPS)
BODY(ldaddT, INT, R4("ld t3, 0(%1)\nadd t2, t2, t1\nld t4, 16(%1)\nadd t5, t5, t1\n"), OPS)
BODY(faddT, FP, R4("fadd.d ft4, ft0, ft1\nfadd.d ft5, ft0, ft1\nfadd.d ft6, ft0, ft1\nfadd.d ft7, ft0, ft1\n"), OPS)
BODY(stfwd, INT, R16("sd t3, 0(%1)\nld t3, 0(%1)\n"), OPS)
BODY(cmpbr, INT, R16("sltu t4, t1, t2\nbeqz t4, 1b\n"), OPS)
BODY(muladd, INT FP, R4("mul t2, t1, t1\nadd t3, t1, t1\nadd t4, t1, t1\n"), 12)
BODY(shladd, INT FP, R4("slli t2, t1, 3\nslli t3, t1, 3\nslli t4, t1, 3\nadd t5, t1, t1\n"), 16)
BODY(ldsdadd, INT FP, R4("ld t2, 0(%1)\nsd t1, 8(%1)\nadd t3, t1, t1\n"), 12)
BODY(ldmuladd, INT FP, R4("ld t2, 0(%1)\nmul t4, t1, t1\nadd t3, t1, t1\n"), 12)
BODY(fpld, INT FP, R4("fadd.d ft4, ft0, ft1\nfmul.d ft5, ft0, ft1\nfld ft6, 0(%2)\n"), 12)
BODY(fpadd, INT FP, R4("fadd.d ft4, ft0, ft1\nfmul.d ft5, ft0, ft1\nadd t2, t1, t1\n"), 12)
BODY(bradd, INT FP, R4("bne t1, t1, 1b\nadd t2, t1, t1\nadd t3, t1, t1\n"), 12)
BODY(br2, INT FP, R4("bne t1, t1, 1b\nbne t2, t2, 1b\n"), 8)
BODY(cvt, INT FP, R4("fcvt.d.l ft4, t1\n"), 4)
BODY(cvtl, INT FP, R4("fcvt.l.d t2, ft0\n"), 4)
BODY(fmvx, INT FP, R4("fmv.x.d t2, ft0\n"), 4)
BODY(divw, INT FP "li t6, 7\n", R4("divw t2, t1, t6\n"), 4)

struct Test {
  const char* name;
  double (*f)();
};
#define T(x) {#x, x}
static const Test tests[] = {
    T(add),
    T(shift),
    T(sh1add),
    T(mul),
    T(mulw),
    T(ld),
    T(lbu),
    T(fadd),
    T(fmul),
    T(fmadd),
    T(fdiv),
    T(fdivs),
    T(fsqrt),
    T(fmvxd),
    T(fld),
    TV(vadd8)
        TV(vadd32)
            TV(vaddx)
                TV(vsll)
                    TV(vzext)
                        TV(vmul32)
                            TV(vmul16)
                                TV(vfadd)
                                    TV(vfmul)
                                        TV(vfmacc)
                                            TV(vfdiv)
                                                TV(vredsum)
                                                    TV(vmsne)
                                                        TV(vmvxs)
                                                            TV(vcpop)
                                                                TV(vle)
                                                                    TV(vleff)
                                                                        T(addT),
    T(mulT),
    T(ldT),
    T(fmaddT),
    TV(vaddT)
        TV(vmulT)
            TV(vfmaccT)
                TV(vleT)
                    TV(vseT)
                        TV(vleaddT)
                            TV(vlduse)
                                TV(vlduseR)
                                    TV(vdivalone)
                                        TV(vdivadds)
                                            TV(vdivsadds)
                                                TV(vinord)
                                                    TV(vldchain)
                                                        T(divvar),
    T(divwvar),
    T(divsmall),
    TV(vlduse1)
        T(mixT),
    T(divT),
    T(fdivT),
    T(stT),
    T(fmulT),
    T(andiT),
    T(shT),
    T(minT),
    T(brT),
    T(jT),
    T(btaken),
    T(ldstT),
    T(ldaddT),
    T(faddT),
    T(stfwd),
    T(cmpbr),
    T(muladd),
    T(shladd),
    T(ldsdadd),
    T(ldmuladd),
    T(fpld),
    T(fpadd),
    T(bradd),
    T(br2),
    T(cvt),
    T(cvtl),
    T(fmvx),
    T(divw),
    TV(vfaddT)
        TV(vaddmulT)
            TV(vaddfT)};

int main(int argc, char** argv) {
  struct perf_event_attr a;
  memset(&a, 0, sizeof a);
  a.type = PERF_TYPE_HARDWARE;
  a.size = sizeof a;
  a.config = PERF_COUNT_HW_CPU_CYCLES;
  a.exclude_kernel = 1;
  a.exclude_hv = 1;
  fd = (int)syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
  if (fd < 0) {
    perror("perf_event_open");
    return 1;
  }
  dbl[0] = 1.5;
  dbl[1] = 1.0;
  dbl[2] = 0.5;
  dbl[3] = 2.0;
  for (const Test& t : tests) {
    if (argc > 1 && std::string_view(argv[1]) != t.name)
      continue;
    double best = 1e30;
    for (int r = 0; r < 5; r++) {
      double c = t.f();
      if (c < best)
        best = c;
    }
    printf("%-10s %6.2f\n", t.name, best);
  }
  return 0;
}

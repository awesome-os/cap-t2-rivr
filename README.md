# Awesome-OS T2 rivr Native Compiler Capability (`cap-t2-rivr`)

Self-contained, dependency-free C++17 native compiler, SSA optimizing code generator, C11 and `rivr` systems programming language frontends, ELF/Mach-O/PE linker, DWARF debug info emitter, and in-process JIT forked from [`rxrbln/rivr`](https://github.com/rxrbln/rivr) (by René Rebe / T2 Linux) and packaged as an **Awesome-OS Native Capability** (`io.github.awesome-os.cap-t2-rivr`).

- **Frontends (`front/`, `front/c/`):** Statically typed `rivr` systems language (RAII, move semantics, generics, inline asm, built-in `--format`) plus a streaming C11 preprocessor & parser (`-x c`, `-std=c11`, System V / AAPCS64 libc ABI compatibility).
- **Optimizer (`comp/`):** Direct Braun-et-al. SSA lowering, value numbering, TBAA, SROA, Load PRE, inlining, loop/early-exit/SLP auto-vectorization, `-Os`/`-Oz`, and binary SSA IR serialization (`--emit-ir`, `.rvir`).
- **Backends (`codegen/`):** 16 backend families (`alpha`, `arm`, `arm32`, `avr`, `bfin`, `bpf`, `hppa`, `i860`, `ia64`, `m68k`, `mips`, `ppc`, `riscv`, `sh`, `sparc`, `x86`) covering 30+ targets (Linux ELF, macOS Mach-O with ad-hoc SHA-256 signing, Windows PE32/PE32+, `krnl` microkernel, eBPF, and freestanding AVR) with zero external assembler, linker, or LLVM dependencies.
- **Standard Library (`lib/`):** Freestanding syscall layers (`lib/sys/`), C headers (`lib/c/`), and `std.*` modules (`fmt`, `regex`, `deflate`, `crypto`/`tls`, `net`/`http2`, `uring`, `math`).
- **License:** `GPL-2.0-only` — Copyright (C) 2026 René Rebe `<rene@exactco.de>`, preserving upstream [`COPYING`](COPYING) verbatim.

## What Was Cleaned Up

- Removed upstream non-Awesome-OS files (`editors/`, `AGENTS.md`) and ~820 KB of chronological benchmark/log dumps (`HISTORY.md`, `PERF.md`).
- Preserved the complete C++17 compiler source tree (`front/`, `comp/`, `codegen/`, `lib/`, `tests/`, `examples/`, `Makefile`, `msvc.bat`, `STYLE.md`, `COPYING`).
- Added the zero-dependency Awesome-OS TypeScript capability layer (`cap/index.mts`, `cap/capability.mts`), SemVer-Triplet OCI-CAS prebuilt builder (`scripts/build-prebuilt.mts`), native build driver (`scripts/build-native.mts`), and GitHub Actions CI (`.github/workflows/ci.yml`).

## Commands

```bash
npm test                                      # Run capability & source-tree verification tests
npm run build:native                          # Build dist/rivr (all 16 backend families) via make
node scripts/build-native.mts --awesome-os-core # Build x86/arm/riscv/bpf core profile
node scripts/build-native.mts --host-only     # Build minimal single-backend host binary
npm run build:prebuilt                        # Compute SemVer-Triplet & pack OCI-CAS prebuilt
```

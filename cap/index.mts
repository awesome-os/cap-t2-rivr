/**
 * @file cap/index.mts
 * @description Clean zero-dependency TypeScript capability API for
 * `io.github.awesome-os.cap-t2-rivr` — T2 `rivr` minimal native compiler,
 * SSA optimizing code generator, C11/rivr frontends, and in-process JIT
 * (forked from `rxrbln/rivr`, GPL-2.0-only).
 */
import { spawnSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

export type RivrBackendFamily =
  | 'alpha'
  | 'arm'
  | 'arm32'
  | 'avr'
  | 'bfin'
  | 'bpf'
  | 'hppa'
  | 'i860'
  | 'ia64'
  | 'm68k'
  | 'mips'
  | 'ppc'
  | 'riscv'
  | 'sh'
  | 'sparc'
  | 'x86';

export type RivrObjectFormat = 'elf64' | 'elf32' | 'macho64' | 'pe32+' | 'pe32';

export interface RivrTargetSpec {
  id: string;
  backend: RivrBackendFamily;
  arch: string;
  format: RivrObjectFormat;
  jit: boolean;
  notes: string;
}

export type RivrBuildProfile = 'all-targets' | 'awesome-os-core' | 'host-only';

export interface RivrProfileSpec {
  id: RivrBuildProfile;
  description: string;
  backends: readonly RivrBackendFamily[];
}

export type RivrOptLevel = 'O0' | 'O1' | 'O2' | 'O3' | 'Os' | 'Oz';

export interface RivrCompileOptions {
  target?: string;
  cpu?: string;
  opt?: RivrOptLevel;
  output?: string;
  includeDirs?: readonly string[];
  defines?: readonly string[];
  undefines?: readonly string[];
  language?: 'c' | 'rivr';
  cStd?: string;
  objectOnly?: boolean;
  shared?: boolean;
  pie?: boolean;
  pic?: boolean;
  libs?: readonly string[];
  dynamicLinker?: string;
  debug?: boolean;
  jit?: boolean;
  emitIr?: boolean;
  dumpIr?: boolean;
  verifyIr?: boolean;
  emitAsm?: boolean;
  extraArgs?: readonly string[];
  jitArgs?: readonly string[];
}

export interface RivrCliResult {
  ok: boolean;
  status: number;
  stdout: string;
  stderr: string;
  binary: string;
}

export const RIVR_BACKENDS: readonly RivrBackendFamily[] = [
  'alpha',
  'arm',
  'arm32',
  'avr',
  'bfin',
  'bpf',
  'hppa',
  'i860',
  'ia64',
  'm68k',
  'mips',
  'ppc',
  'riscv',
  'sh',
  'sparc',
  'x86',
];

export const RIVR_TARGETS: readonly RivrTargetSpec[] = [
  { id: 'x86-64', backend: 'x86', arch: 'AMD64', format: 'elf64', jit: true, notes: 'Linux ELF64 + SSE2/AVX/AVX2/AVX-512' },
  { id: 'x86-64-krnl', backend: 'x86', arch: 'AMD64', format: 'elf64', jit: false, notes: 'krnl microkernel AMD64 target' },
  { id: 'x86-64-macos', backend: 'x86', arch: 'AMD64', format: 'macho64', jit: true, notes: 'Darwin/XNU Intel macOS Mach-O 64' },
  { id: 'x86-64-windows', backend: 'x86', arch: 'AMD64', format: 'pe32+', jit: true, notes: 'Windows PE32+ (.exe/.dll/COFF .obj)' },
  { id: 'i386', backend: 'x86', arch: 'x86', format: 'elf32', jit: true, notes: '32-bit x86 (i486 + x87/SSE)' },
  { id: 'i386-krnl', backend: 'x86', arch: 'x86', format: 'elf32', jit: false, notes: 'krnl microkernel i386 target' },
  { id: 'i386-windows', backend: 'x86', arch: 'x86', format: 'pe32', jit: true, notes: 'Windows PE32 (.exe/.dll/COFF .obj)' },
  { id: 'arm64', backend: 'arm', arch: 'AArch64', format: 'elf64', jit: true, notes: 'Linux AArch64 + NEON/FP16/SVE/SVE2' },
  { id: 'arm64-krnl', backend: 'arm', arch: 'AArch64', format: 'elf64', jit: false, notes: 'krnl microkernel AArch64 target' },
  { id: 'arm64-macos', backend: 'arm', arch: 'AArch64', format: 'macho64', jit: true, notes: 'Apple Silicon Mach-O 64 with ad-hoc SHA-256 signing' },
  { id: 'arm', backend: 'arm32', arch: 'ARMv7-A', format: 'elf32', jit: true, notes: 'ARMv7-A (A32) + VFPv3/VFPv4/NEON' },
  { id: 'rv64', backend: 'riscv', arch: 'RV64GC', format: 'elf64', jit: true, notes: 'RISC-V 64 + Zba/Zbb/Zbs/Zfh/RVV' },
  { id: 'rv64-krnl', backend: 'riscv', arch: 'RV64GC', format: 'elf64', jit: false, notes: 'krnl microkernel RV64 target' },
  { id: 'ppc64', backend: 'ppc', arch: 'PowerPC64 LE', format: 'elf64', jit: true, notes: 'ELFv2 PowerPC64 LE + AltiVec/VSX/ISA 3.1' },
  { id: 'ppc64be', backend: 'ppc', arch: 'PowerPC64 BE', format: 'elf64', jit: true, notes: 'ELFv2 PowerPC64 BE + AltiVec/VSX' },
  { id: 'ppc', backend: 'ppc', arch: 'PowerPC32', format: 'elf32', jit: true, notes: '32-bit PowerPC BE + G3/G4 AltiVec' },
  { id: 'ppc-krnl', backend: 'ppc', arch: 'PowerPC32', format: 'elf32', jit: false, notes: 'krnl microkernel PowerPC32 target' },
  { id: 'mips', backend: 'mips', arch: 'MIPS32 BE', format: 'elf32', jit: true, notes: 'MIPS II/32r2 o32 big-endian' },
  { id: 'mipsel', backend: 'mips', arch: 'MIPS32 LE', format: 'elf32', jit: true, notes: 'MIPS II/32r2 o32 little-endian' },
  { id: 'mips64', backend: 'mips', arch: 'MIPS64 BE', format: 'elf64', jit: true, notes: 'MIPS IV/64r2 n64 big-endian' },
  { id: 'mips64el', backend: 'mips', arch: 'MIPS64 LE', format: 'elf64', jit: true, notes: 'MIPS IV/64r2 n64 little-endian' },
  { id: 'mips64-krnl', backend: 'mips', arch: 'MIPS64', format: 'elf64', jit: false, notes: 'krnl microkernel MIPS64 target' },
  { id: 'sparc', backend: 'sparc', arch: 'SPARC32', format: 'elf32', jit: false, notes: 'SPARC V7/V8/V8+' },
  { id: 'sparc64', backend: 'sparc', arch: 'SPARC64', format: 'elf64', jit: false, notes: 'SPARC V9 + VIS 1/2/3' },
  { id: 'alpha', backend: 'alpha', arch: 'Alpha', format: 'elf64', jit: false, notes: 'DEC Alpha EV56/EV6 (BWX/FIX/CIX/MVI)' },
  { id: 'hppa', backend: 'hppa', arch: 'PA-RISC 1.1', format: 'elf32', jit: false, notes: '32-bit PA-RISC 1.1 + MAX-1/2' },
  { id: 'hppa64', backend: 'hppa', arch: 'PA-RISC 2.0', format: 'elf64', jit: false, notes: '64-bit PA-RISC 2.0 wide mode' },
  { id: 'ia64', backend: 'ia64', arch: 'Itanium 2', format: 'elf64', jit: false, notes: 'Itanium 2 explicit bundles & software pipelining' },
  { id: 'm68k', backend: 'm68k', arch: 'm68k', format: 'elf32', jit: false, notes: 'Motorola 68020 + 68881/68882 FPU' },
  { id: 'sh4', backend: 'sh', arch: 'SuperH SH-4', format: 'elf32', jit: false, notes: 'SuperH SH-4 + FPU' },
  { id: 'i860', backend: 'i860', arch: 'Intel i860XR', format: 'elf32', jit: false, notes: 'Intel i860XR dual-instruction mode' },
  { id: 'bfin', backend: 'bfin', arch: 'Blackfin', format: 'elf32', jit: false, notes: 'Analog Devices Blackfin DSP' },
  { id: 'avr', backend: 'avr', arch: 'AVR', format: 'elf32', jit: false, notes: '8-bit AVR ATmega2560 freestanding' },
  { id: 'bpf', backend: 'bpf', arch: 'eBPF', format: 'elf64', jit: false, notes: 'Linux eBPF (host endianness)' },
  { id: 'bpfel', backend: 'bpf', arch: 'eBPF LE', format: 'elf64', jit: false, notes: 'Linux eBPF little-endian' },
  { id: 'bpfeb', backend: 'bpf', arch: 'eBPF BE', format: 'elf64', jit: false, notes: 'Linux eBPF big-endian' },
];

export const RIVR_BUILD_PROFILES: Record<RivrBuildProfile, RivrProfileSpec> = {
  'all-targets': {
    id: 'all-targets',
    description: 'Full multi-target rivr binary with all 16 backend families (~2.4 MB stripped)',
    backends: RIVR_BACKENDS,
  },
  'awesome-os-core': {
    id: 'awesome-os-core',
    description: 'Awesome-OS core targets: x86-64/i386, AArch64, RISC-V 64, and eBPF',
    backends: ['x86', 'arm', 'riscv', 'bpf'],
  },
  'host-only': {
    id: 'host-only',
    description: 'Minimal single-backend rivr binary for the host architecture (~1.8 MB stripped)',
    backends: ['x86'],
  },
};

export function getMakeBuildArgs(
  profile: RivrBuildProfile = 'all-targets',
  options: {
    cxx?: string;
    cxxFlags?: string;
    buildDir?: string;
    backends?: readonly RivrBackendFamily[];
    jobs?: number;
  } = {},
): string[] {
  const spec = RIVR_BUILD_PROFILES[profile];
  const backends = options.backends ?? spec.backends;
  const args: string[] = [];
  if (options.jobs && options.jobs > 0) {
    args.push(`-j${options.jobs}`);
  }
  if (options.cxx) {
    args.push(`CXX=${options.cxx}`);
  }
  if (options.cxxFlags) {
    args.push(`CXXFLAGS=${options.cxxFlags}`);
  }
  if (options.buildDir) {
    args.push(`BUILD=${options.buildDir}`);
  }
  args.push(`BACKENDS=${backends.join(' ')}`);
  return args;
}

export function buildRivrCompileArgs(
  sources: readonly string[],
  options: RivrCompileOptions = {},
): string[] {
  const args: string[] = [];
  if (options.target) args.push('--target', options.target);
  if (options.cpu) args.push('--cpu', options.cpu);
  if (options.opt) args.push(`-${options.opt}`);
  if (options.language === 'c') args.push('-x', 'c');
  if (options.cStd) args.push(`-std=${options.cStd}`);
  for (const dir of options.includeDirs ?? []) args.push('-I', dir);
  for (const def of options.defines ?? []) args.push('-D', def);
  for (const undef of options.undefines ?? []) args.push('-U', undef);
  if (options.objectOnly) args.push('-c');
  if (options.shared) args.push('-shared');
  if (options.pie) args.push('-pie');
  if (options.pic) args.push('--pic');
  if (options.dynamicLinker) args.push('--dynamic-linker', options.dynamicLinker);
  for (const lib of options.libs ?? []) args.push(`-l${lib}`);
  if (options.debug) args.push('-g');
  if (options.jit) args.push('--jit');
  if (options.emitIr) args.push('--emit-ir');
  if (options.dumpIr) args.push('--dump-ir');
  if (options.verifyIr) args.push('--verify-ir');
  if (options.emitAsm) args.push('-S');
  if (options.output) args.push('-o', options.output);
  if (options.extraArgs) args.push(...options.extraArgs);
  args.push(...sources);
  if (options.jit && options.jitArgs && options.jitArgs.length > 0) {
    args.push('--', ...options.jitArgs);
  }
  return args;
}

const CAP_ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');

export function resolveRivrBinary(explicitPath?: string): string | null {
  const candidates = [
    explicitPath,
    process.env.RIVR_BIN,
    join(CAP_ROOT, 'dist', 'rivr'),
    join(CAP_ROOT, 'dist', 'rivr.exe'),
    join(CAP_ROOT, 'build', 'rivr'),
    join(CAP_ROOT, 'build', 'rivr.exe'),
  ].filter((p): p is string => Boolean(p));
  for (const c of candidates) {
    if (existsSync(c)) return c;
  }
  return null;
}

export function runRivrCli(
  cliArgs: readonly string[],
  binaryPath?: string,
): RivrCliResult {
  const binary = resolveRivrBinary(binaryPath);
  if (!binary) {
    return {
      ok: false,
      status: 127,
      stdout: '',
      stderr: 'rivr binary not built yet; run `npm run build:native` (or `make` / `msvc.bat`) first.',
      binary: 'rivr',
    };
  }
  const res = spawnSync(binary, [...cliArgs], { encoding: 'utf8' });
  return {
    ok: res.status === 0,
    status: res.status ?? 1,
    stdout: res.stdout ?? '',
    stderr: res.stderr ?? (res.error ? res.error.message : ''),
    binary,
  };
}

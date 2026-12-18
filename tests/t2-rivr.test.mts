/**
 * @file tests/t2-rivr.test.mts
 * @description Unit tests for `awesome-os/cap-t2-rivr` C++17 source tree integrity,
 * backend/target catalog, Make & CLI argument builders, and Native Capability handlers.
 */
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import {
  buildRivrCompileArgs,
  getMakeBuildArgs,
  RIVR_BACKENDS,
  RIVR_BUILD_PROFILES,
  RIVR_TARGETS,
} from '../cap/index.mts';
import { capabilityManifest, createT2RivrCapability } from '../cap/capability.mts';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');

test('Core C++17 rivr compiler sources, stdlib, build scripts, and GPL-2.0 COPYING are intact', () => {
  for (const rel of [
    'COPYING',
    'Makefile',
    'msvc.bat',
    'comp/main.cc',
    'comp/compile.h',
    'comp/ir.h',
    'codegen/target.h',
    'front',
    'front/c',
    'lib',
    'lib/c',
    'lib/std',
    'lib/sys',
  ]) {
    assert.ok(existsSync(join(root, rel)), `missing required rivr path: ${rel}`);
  }
  const copying = readFileSync(join(root, 'COPYING'), 'utf8');
  assert.ok(copying.includes('GNU GENERAL PUBLIC LICENSE'), 'COPYING must preserve GPL-2.0 verbatim');
  assert.ok(copying.includes('Version 2, June 1991'), 'COPYING must be GPL version 2');

  for (const removed of ['editors', 'HISTORY.md', 'PERF.md', 'AGENTS.md']) {
    assert.equal(existsSync(join(root, removed)), false, `upstream bloat should be stripped: ${removed}`);
  }
});

test('Every declared backend family directory exists under codegen/', () => {
  assert.equal(RIVR_BACKENDS.length, 16);
  for (const backend of RIVR_BACKENDS) {
    assert.ok(existsSync(join(root, 'codegen', backend)), `missing backend dir codegen/${backend}`);
  }
});

test('RIVR_TARGETS covers primary Awesome-OS, desktop, krnl, and eBPF targets', () => {
  const ids = new Set(RIVR_TARGETS.map((t) => t.id));
  for (const required of [
    'x86-64',
    'x86-64-macos',
    'x86-64-windows',
    'x86-64-krnl',
    'arm64',
    'arm64-macos',
    'rv64',
    'ppc64',
    'bpf',
  ]) {
    assert.ok(ids.has(required), `missing target ${required}`);
  }
});

test('getMakeBuildArgs builds valid Make variables for all profiles', () => {
  assert.deepEqual(Object.keys(RIVR_BUILD_PROFILES).sort(), [
    'all-targets',
    'awesome-os-core',
    'host-only',
  ]);

  const allArgs = getMakeBuildArgs('all-targets', { cxx: 'clang++', jobs: 8 });
  assert.ok(allArgs.includes('-j8'));
  assert.ok(allArgs.includes('CXX=clang++'));
  assert.ok(allArgs.some((a) => a.startsWith('BACKENDS=') && a.includes('x86') && a.includes('riscv')));

  const coreArgs = getMakeBuildArgs('awesome-os-core', { buildDir: 'build/core' });
  assert.ok(coreArgs.includes('BUILD=build/core'));
  assert.ok(coreArgs.includes('BACKENDS=x86 arm riscv bpf'));
});

test('buildRivrCompileArgs formats AOT, C11, and JIT CLI invocations accurately', () => {
  const aot = buildRivrCompileArgs(['prog.rv'], {
    target: 'arm64',
    cpu: 'cortex-a55',
    opt: 'O2',
    debug: true,
    output: 'prog',
  });
  assert.deepEqual(aot, ['--target', 'arm64', '--cpu', 'cortex-a55', '-O2', '-g', '-o', 'prog', 'prog.rv']);

  const c11 = buildRivrCompileArgs(['hello.c'], {
    language: 'c',
    cStd: 'c11',
    defines: ['NDEBUG=1'],
    includeDirs: ['include'],
    objectOnly: true,
    opt: 'Os',
  });
  assert.deepEqual(c11, ['-Os', '-x', 'c', '-std=c11', '-I', 'include', '-D', 'NDEBUG=1', '-c', 'hello.c']);

  const jit = buildRivrCompileArgs(['script.rv'], {
    opt: 'O2',
    jit: true,
    jitArgs: ['--flag', '42'],
  });
  assert.deepEqual(jit, ['-O2', '--jit', 'script.rv', '--', '--flag', '42']);
});

test('createT2RivrCapability exposes manifest and typed handlers with GPL-2.0-only license', () => {
  assert.equal(capabilityManifest.id, 'io.github.awesome-os.cap-t2-rivr');
  assert.equal(capabilityManifest.license, 'GPL-2.0-only');
  assert.equal(capabilityManifest.prebuilt, 'prebuilt/manifest');

  const cap = createT2RivrCapability();
  assert.equal(cap['rivr.backends']().length, 16);
  assert.ok(cap['rivr.targets']('x86').some((t) => t.id === 'x86-64'));
  assert.equal(cap['rivr.profiles']().length, 3);
  assert.ok(cap['rivr.makeArgs']('awesome-os-core').includes('BACKENDS=x86 arm riscv bpf'));
  assert.deepEqual(cap['rivr.compileArgs'](['a.rv'], { opt: 'O3' }), ['-O3', 'a.rv']);
});

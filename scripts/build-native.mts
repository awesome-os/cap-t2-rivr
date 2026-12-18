#!/usr/bin/env node
/**
 * @file scripts/build-native.mts
 * @description Compiles the dependency-free C++17 `rivr` native compiler via
 * `make` (or `msvc.bat` on Windows), verifies the binary with `--host-target`,
 * and copies the output into `dist/`.
 */
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { copyFileSync, existsSync, mkdirSync, readFileSync } from 'node:fs';
import { availableParallelism } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { getMakeBuildArgs, type RivrBuildProfile } from '../cap/index.mts';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const args = process.argv.slice(2);
const profile: RivrBuildProfile = args.includes('--awesome-os-core')
  ? 'awesome-os-core'
  : args.includes('--host-only')
    ? 'host-only'
    : 'all-targets';

const distDir = join(root, 'dist');
mkdirSync(distDir, { recursive: true });

const cxx = process.env.CXX || 'g++';
const jobs = Math.max(1, availableParallelism());
const buildDir = `build/${profile}`;

const makeArgs = getMakeBuildArgs(profile, {
  cxx,
  buildDir,
  jobs,
});

const build = spawnSync('make', makeArgs, { cwd: root, stdio: 'inherit' });
if (build.status !== 0) {
  throw new Error(`make failed with exit code ${build.status}`);
}

const builtPath = join(root, buildDir, process.platform === 'win32' ? 'rivr.exe' : 'rivr');
if (!existsSync(builtPath)) {
  throw new Error(`Expected built binary not found at ${builtPath}`);
}

const dst = join(distDir, process.platform === 'win32' ? 'rivr.exe' : 'rivr');
copyFileSync(builtPath, dst);
const bytes = readFileSync(dst);
const isElf64 =
  bytes.byteLength >= 64 &&
  bytes[0] === 0x7f &&
  bytes[1] === 0x45 &&
  bytes[2] === 0x4c &&
  bytes[3] === 0x46 &&
  bytes[4] === 0x02;

const probe = spawnSync(dst, ['--host-target'], { encoding: 'utf8' });
if (probe.status !== 0) {
  throw new Error(`rivr --host-target failed (exit ${probe.status}): ${probe.stderr || probe.stdout}`);
}

console.log(
  JSON.stringify({
    ok: true,
    profile,
    cxx,
    hostTarget: probe.stdout.trim(),
    binary: {
      path: dst,
      bytes: bytes.byteLength,
      sha256: createHash('sha256').update(bytes).digest('hex'),
      elf64: isElf64,
    },
  }),
);

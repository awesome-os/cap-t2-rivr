/**
 * @file cap/capability.mts
 * @description Native Capability entrypoint (`io.github.awesome-os.cap-t2-rivr`).
 */
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  buildRivrCompileArgs,
  getMakeBuildArgs,
  resolveRivrBinary,
  RIVR_BACKENDS,
  RIVR_BUILD_PROFILES,
  RIVR_TARGETS,
  runRivrCli,
  type RivrBackendFamily,
  type RivrBuildProfile,
  type RivrCliResult,
  type RivrCompileOptions,
  type RivrObjectFormat,
  type RivrOptLevel,
  type RivrProfileSpec,
  type RivrTargetSpec,
} from './index.mts';

export {
  buildRivrCompileArgs,
  getMakeBuildArgs,
  resolveRivrBinary,
  RIVR_BACKENDS,
  RIVR_BUILD_PROFILES,
  RIVR_TARGETS,
  runRivrCli,
  type RivrBackendFamily,
  type RivrBuildProfile,
  type RivrCliResult,
  type RivrCompileOptions,
  type RivrObjectFormat,
  type RivrOptLevel,
  type RivrProfileSpec,
  type RivrTargetSpec,
};

const root = join(dirname(fileURLToPath(import.meta.url)), '..');

export const capabilityManifest = JSON.parse(
  readFileSync(join(root, 'manifest.json'), 'utf8'),
) as Record<string, unknown>;

export function createT2RivrCapability() {
  return {
    'rivr.backends': () => [...RIVR_BACKENDS],
    'rivr.targets': (backend?: RivrBackendFamily) =>
      backend ? RIVR_TARGETS.filter((t) => t.backend === backend) : [...RIVR_TARGETS],
    'rivr.profiles': () => Object.values(RIVR_BUILD_PROFILES),
    'rivr.makeArgs': (profile?: RivrBuildProfile) => getMakeBuildArgs(profile),
    'rivr.compileArgs': (sources: readonly string[], options?: RivrCompileOptions) =>
      buildRivrCompileArgs(sources, options),
    'rivr.compile': (
      sources: readonly string[],
      options?: RivrCompileOptions,
      binaryPath?: string,
    ) => runRivrCli(buildRivrCompileArgs(sources, options), binaryPath),
    'rivr.jit': (
      sources: readonly string[],
      options: Omit<RivrCompileOptions, 'jit'> = {},
      binaryPath?: string,
    ) => runRivrCli(buildRivrCompileArgs(sources, { ...options, jit: true }), binaryPath),
    'rivr.format': (
      files: readonly string[],
      mode: 'stdout' | 'in-place' | 'check' = 'stdout',
      binaryPath?: string,
    ) => {
      const modeFlag = mode === 'in-place' ? ['-i'] : mode === 'check' ? ['--check'] : [];
      return runRivrCli(['--format', ...modeFlag, ...files], binaryPath);
    },
    'rivr.hostTarget': (binaryPath?: string) => runRivrCli(['--host-target'], binaryPath),
  };
}

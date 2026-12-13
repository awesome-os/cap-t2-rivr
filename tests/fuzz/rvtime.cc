// rivr - test harness: runs a command and writes its CPU time in seconds
// (user and system: the wall time depends on the machine's other load) and
// its peak resident memory in KiB to a file, for tests/fuzz/scale.sh
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include <cstdio>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: rvtime FILE COMMAND [ARGUMENT...]\n");
    return 2;
  }
  pid_t p = fork();
  if (p == 0) {
    execvp(argv[2], argv + 2);
    _exit(127);
  }
  int st = 0;
  rusage ru;
  if (p < 0 || wait4(p, &st, 0, &ru) < 0) {
    perror("rvtime");
    return 1;
  }
  FILE* f = fopen(argv[1], "w");
  if (!f) {
    perror(argv[1]);
    return 1;
  }
  double cpu = ru.ru_utime.tv_sec + ru.ru_stime.tv_sec + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
  fprintf(f, "%.2f %ld\n", cpu, ru.ru_maxrss);
  fclose(f);
  return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

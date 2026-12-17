/* rivr - the C tests' output through the system's C library
   Copyright (C) 2026 René Rebe <rene@exactco.de>
   SPDX-License-Identifier: GPL-2.0-only */
#include "rt.h"
#include <stdio.h>
#include <string.h>

void puti(long long v) { printf("%lld ", v); }
void putu(unsigned long long v) { printf("%llu ", v); }
void putd(double v) {
  unsigned long long b;
  memcpy(&b, &v, sizeof b);
  printf("%llx ", b);
}
void putstr(const char* s) { fputs(s, stdout); }

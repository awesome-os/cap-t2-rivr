// rivr - the half precision layer of lib/nn16.rv in C (_Float16, float
// accumulation), the same loops, compiled with the prefix PFX
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include <stddef.h>

#define CAT2(a, b) a##b
#define CAT(a, b) CAT2(a, b)
#define K(name) CAT(PFX, name)
typedef _Float16 h;

void K(matvec)(h* y, const h* w, const h* x, ptrdiff_t m, ptrdiff_t n) {
  for (ptrdiff_t i = 0; i < m; i++) {
    float s = 0;
    for (ptrdiff_t j = 0; j < n; j++)
      s += (float)w[i * n + j] * (float)x[j];
    y[i] = s;
  }
}

void K(matmul)(h* c, const h* a, const h* bt, ptrdiff_t n) {
  for (ptrdiff_t i = 0; i < n; i++)
    for (ptrdiff_t j = 0; j < n; j++) {
      float s = 0;
      for (ptrdiff_t k = 0; k < n; k++)
        s += (float)a[i * n + k] * (float)bt[j * n + k];
      c[i * n + j] = s;
    }
}

void K(relu)(h* y, const h* x, ptrdiff_t n) {
  for (ptrdiff_t i = 0; i < n; i++)
    y[i] = x[i] > 0 ? x[i] : 0;
}

// lib/nn16.rv's exponential for half precision results
static inline float exp16(float x) {
  float c = x < -32.0f ? -32.0f : x;
  c = c > 32.0f ? 32.0f : c;
  float z = c * 0.015625f;
  float p = 0.00142682198f * z + 0.00843272253f;
  p = p * z + 0.0416576445f;
  p = p * z + 0.166652373f;
  p = p * z + 0.500000449f;
  p = p * z + 1.00000051f;
  p = p * z + 1.0f;
  p *= p;
  p *= p;
  p *= p;
  p *= p;
  p *= p;
  return p * p;
}

void K(gelu)(h* y, const h* x, ptrdiff_t n) {
  for (ptrdiff_t i = 0; i < n; i++) {
    float v = x[i];
    y[i] = v / (1.0f + exp16(-1.5957691216f * (v + 0.044715f * v * v * v)));
  }
}

void K(softmax)(h* y, const h* x, ptrdiff_t n) {
  float mx = x[0], s = 0;
  for (ptrdiff_t i = 1; i < n; i++)
    if (x[i] > mx)
      mx = x[i];
  for (ptrdiff_t i = 0; i < n; i++)
    s += exp16(x[i] - mx);
  float r = 1.0f / s;
  for (ptrdiff_t i = 0; i < n; i++)
    y[i] = exp16(x[i] - mx) * r;
}

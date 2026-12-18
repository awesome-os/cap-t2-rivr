/* rivr C23 <stdckdint.h>
 * Copyright (C) 2026 René Rebe <rene@exactco.de>
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef _RIVR_STDCKDINT_H
#define _RIVR_STDCKDINT_H

#include <stdbool.h>
#include <stdint.h>

#define __rivr_is_signed(x) \
  _Generic((x),             \
      char: ((char)-1 < 0), \
      signed char: 1,       \
      short: 1,             \
      int: 1,               \
      long: 1,              \
      long long: 1,         \
      default: 0)

static inline bool __rivr_ckd_fits(bool neg, uint64_t hi, uint64_t lo, int rsign, unsigned rbits, uint64_t *out) {
  uint64_t val = neg ? (0ULL - lo) : lo;
  *out = val;
  if (hi)
    return true;
  if (rsign) {
    uint64_t maxp = (rbits >= 64) ? 0x7fffffffffffffffULL : ((1ULL << (rbits - 1)) - 1ULL);
    if (neg)
      return lo > maxp + 1ULL;
    return lo > maxp;
  } else {
    if (neg && lo)
      return true;
    uint64_t maxu = (rbits >= 64) ? ~0ULL : ((1ULL << rbits) - 1ULL);
    return lo > maxu;
  }
}

static inline bool __rivr_ckd_addsub(bool sub, int sa, uint64_t ua, int sb, uint64_t ub, int sr, unsigned rbits,
                                     uint64_t *out) {
  bool na = sa && (int64_t)ua < 0;
  bool nb = sb && (int64_t)ub < 0;
  uint64_t ma = na ? (0ULL - ua) : ua;
  uint64_t mb = nb ? (0ULL - ub) : ub;
  if (sub)
    nb = !nb;
  bool neg;
  uint64_t lo, hi = 0;
  if (na == nb) {
    neg = na;
    lo = ma + mb;
    hi = lo < ma ? 1 : 0;
  } else if (ma >= mb) {
    neg = na;
    lo = ma - mb;
  } else {
    neg = nb;
    lo = mb - ma;
  }
  return __rivr_ckd_fits(neg, hi, lo, sr, rbits, out);
}

static inline bool __rivr_ckd_mul(int sa, uint64_t ua, int sb, uint64_t ub, int sr, unsigned rbits, uint64_t *out) {
  bool na = sa && (int64_t)ua < 0;
  bool nb = sb && (int64_t)ub < 0;
  uint64_t ma = na ? (0ULL - ua) : ua;
  uint64_t mb = nb ? (0ULL - ub) : ub;
  uint64_t a0 = ma & 0xffffffffULL, a1 = ma >> 32;
  uint64_t b0 = mb & 0xffffffffULL, b1 = mb >> 32;
  uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
  uint64_t mid = (p00 >> 32) + (p01 & 0xffffffffULL) + (p10 & 0xffffffffULL);
  uint64_t lo = (p00 & 0xffffffffULL) | (mid << 32);
  uint64_t hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
  bool neg = (na != nb) && (lo || hi);
  return __rivr_ckd_fits(neg, hi, lo, sr, rbits, out);
}

#define __rivr_ckd_op(fn, r, a, b)                                                                            \
  ({                                                                                                          \
    __typeof__(a) __a = (a);                                                                                  \
    __typeof__(b) __b = (b);                                                                                  \
    __typeof__(r) __r = (r);                                                                                  \
    uint64_t __out = 0;                                                                                       \
    int __sa = __rivr_is_signed(__a), __sb = __rivr_is_signed(__b);                                           \
    uint64_t __ua = __sa ? (uint64_t)(int64_t)__a : (uint64_t)__a;                                            \
    uint64_t __ub = __sb ? (uint64_t)(int64_t)__b : (uint64_t)__b;                                            \
    bool __ov = fn(__sa, __ua, __sb, __ub, __rivr_is_signed(*__r), (unsigned)(sizeof(*__r) * 8), &__out);     \
    *__r = (__typeof__(*__r))__out;                                                                           \
    __ov;                                                                                                     \
  })

#define ckd_add(r, a, b) __rivr_ckd_op(__rivr_ckd_addsub_add, (r), (a), (b))
#define ckd_sub(r, a, b) __rivr_ckd_op(__rivr_ckd_addsub_sub, (r), (a), (b))
#define ckd_mul(r, a, b) __rivr_ckd_op(__rivr_ckd_mul, (r), (a), (b))

static inline bool __rivr_ckd_addsub_add(int sa, uint64_t ua, int sb, uint64_t ub, int sr, unsigned rbits,
                                         uint64_t *out) {
  return __rivr_ckd_addsub(false, sa, ua, sb, ub, sr, rbits, out);
}
static inline bool __rivr_ckd_addsub_sub(int sa, uint64_t ua, int sb, uint64_t ub, int sr, unsigned rbits,
                                         uint64_t *out) {
  return __rivr_ckd_addsub(true, sa, ua, sb, ub, sr, rbits, out);
}

#endif

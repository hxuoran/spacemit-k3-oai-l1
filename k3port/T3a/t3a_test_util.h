/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * 自测公共函数。只给带 V 扩展的编译单元用（t3a_vlenb 会执行 vsetvlmax）。
 * 已写，未在本机编译、未运行。
 */
#ifndef T3A_TEST_UTIL_H
#define T3A_TEST_UTIL_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "platform_types.h"
#ifndef __riscv_v
#error "t3a_test_util.h 需要带 V 扩展的 -march"
#endif
#include <riscv_vector.h>

#define T3A_SAMPLES 9
#define T3A_INNER 20

static volatile uint32_t t3a_sink;

static void *t3a_alloc(size_t bytes)
{
  const size_t align = 64;
  size_t n = (bytes + align - 1) & ~(align - 1);
  if (n < align)
    n = align;
  void *p = aligned_alloc(align, n);
  if (!p) {
    fprintf(stderr, "aligned_alloc(%zu) failed\n", n);
    abort();
  }
  memset(p, 0x5A, n);
  return p;
}

static uint32_t t3a_rng(uint32_t *s)
{
  uint32_t x = *s ? *s : 1u;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *s = x;
  return x;
}

static int16_t t3a_pat(int pattern, uint32_t *seed, uint32_t index)
{
  switch (pattern) {
    case 1:
      return 0;
    case 2:
      return 32767;
    case 3:
      return -32768;
    case 4:
      return (index & 1u) ? (int16_t)-32768 : (int16_t)32767;
    default:
      return (int16_t)t3a_rng(seed);
  }
}

static void t3a_fill_c16(c16_t *p, uint32_t n, int pattern, uint32_t seed)
{
  for (uint32_t i = 0; i < n; i++) {
    p[i].r = t3a_pat(pattern, &seed, i * 2u);
    p[i].i = t3a_pat(pattern, &seed, i * 2u + 1u);
  }
}

static int t3a_cmp_i16(const char *what, int id, const int16_t *ref, const int16_t *got, uint32_t n)
{
  for (uint32_t i = 0; i < n; i++) {
    if (ref[i] != got[i]) {
      fprintf(stderr,
              "MISMATCH %s id=%d i=%u ref=%d got=%d\n",
              what,
              id,
              i,
              (int)ref[i],
              (int)got[i]);
      return 1;
    }
  }
  return 0;
}

/* logical 前面 8 个字节应仍是分配时填的 0x5A。调用方保证这块内存在指针之前。 */
static int t3a_prefix_ok(const void *logical)
{
  const uint8_t *p = (const uint8_t *)logical;
  for (int i = 1; i <= 8; i++) {
    if (p[-i] != 0x5A)
      return 0;
  }
  return 1;
}

static uint64_t t3a_now(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static uint64_t t3a_median(uint64_t *v, int n)
{
  for (int i = 1; i < n; i++) {
    uint64_t x = v[i];
    int j = i;
    while (j > 0 && v[j - 1] > x) {
      v[j] = v[j - 1];
      j--;
    }
    v[j] = x;
  }
  return v[n / 2];
}

/*
 * 计时循环。stmt 每次执行一遍。先热 2 次，再取 9 组、每组 INNER 次的中位数。
 * 不设通过门限，只打印。
 */
#define T3A_TIME_NS(dst, stmt)                                                                 \
  do {                                                                                         \
    uint64_t _samples[T3A_SAMPLES];                                                            \
    for (int _w = 0; _w < 2; _w++) {                                                           \
      stmt;                                                                                    \
    }                                                                                          \
    for (int _k = 0; _k < T3A_SAMPLES; _k++) {                                                 \
      uint64_t _t0 = t3a_now();                                                                \
      for (int _i = 0; _i < T3A_INNER; _i++) {                                                 \
        stmt;                                                                                  \
      }                                                                                        \
      _samples[_k] = t3a_now() - _t0;                                                          \
    }                                                                                          \
    (dst) = t3a_median(_samples, T3A_SAMPLES);                                                 \
  } while (0)

static size_t t3a_vlenb(void)
{
  return __riscv_vsetvlmax_e8m1();
}

static void t3a_report_time(const char *name, const char *cfg, uint64_t ref_ns, uint64_t rvv_ns)
{
  printf("TIME %s vlenb=%zu cfg=%s ref_ns=%llu rvv_ns=%llu\n",
         name,
         t3a_vlenb(),
         cfg,
         (unsigned long long)ref_ns,
         (unsigned long long)rvv_ns);
  fflush(stdout);
}

static void t3a_consume(const void *p, size_t n)
{
  const uint8_t *b = (const uint8_t *)p;
  uint32_t s = t3a_sink;
  for (size_t i = 0; i < n; i++)
    s = s * 131u + b[i];
  t3a_sink = s;
}

#endif /* T3A_TEST_UTIL_H */

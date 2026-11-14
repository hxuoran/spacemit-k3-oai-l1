/* Circular-copy LMUL / threshold sweep for Z=384 segments. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <riscv_vector.h>

static double ns_now(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
  return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static void cpy_m1(int8_t *d, const int8_t *s, uint32_t n)
{
  for (uint32_t i = 0; i < n;) {
    size_t vl = __riscv_vsetvl_e8m1(n - i);
    __riscv_vse8_v_i8m1(d + i, __riscv_vle8_v_i8m1(s + i, vl), vl);
    i += (uint32_t)vl;
  }
}
static void cpy_m2(int8_t *d, const int8_t *s, uint32_t n)
{
  for (uint32_t i = 0; i < n;) {
    size_t vl = __riscv_vsetvl_e8m2(n - i);
    __riscv_vse8_v_i8m2(d + i, __riscv_vle8_v_i8m2(s + i, vl), vl);
    i += (uint32_t)vl;
  }
}
static void cpy_m4(int8_t *d, const int8_t *s, uint32_t n)
{
  for (uint32_t i = 0; i < n;) {
    size_t vl = __riscv_vsetvl_e8m4(n - i);
    __riscv_vse8_v_i8m4(d + i, __riscv_vle8_v_i8m4(s + i, vl), vl);
    i += (uint32_t)vl;
  }
}
static void cpy_m8(int8_t *d, const int8_t *s, uint32_t n)
{
  for (uint32_t i = 0; i < n;) {
    size_t vl = __riscv_vsetvl_e8m8(n - i);
    __riscv_vse8_v_i8m8(d + i, __riscv_vle8_v_i8m8(s + i, vl), vl);
    i += (uint32_t)vl;
  }
}
static void cpy_libc(int8_t *d, const int8_t *s, uint32_t n) { memcpy(d, s, n); }

typedef void (*cpy_t)(int8_t *, const int8_t *, uint32_t);

static double bench_circ(cpy_t cpy, int8_t *dst, const int8_t *src, uint16_t Z, uint16_t s, int reps)
{
  for (int w = 0; w < 5; w++) {
    cpy(dst, src + s, Z - s);
    cpy(dst + (Z - s), src, s);
  }
  double t0 = ns_now();
  for (int r = 0; r < reps; r++) {
    cpy(dst, src + s, (uint32_t)(Z - s));
    cpy(dst + (Z - s), src, s);
  }
  return (ns_now() - t0) / (double)reps / 1000.0;
}

int main(void)
{
  uint16_t Z = 384;
  int8_t *src = aligned_alloc(64, Z + 64);
  int8_t *dst = aligned_alloc(64, Z + 64);
  for (uint16_t i = 0; i < Z; i++)
    src[i] = (int8_t)i;
  printf("VLEN m1=%zu m2=%zu m4=%zu m8=%zu\n",
         __riscv_vsetvlmax_e8m1(), __riscv_vsetvlmax_e8m2(),
         __riscv_vsetvlmax_e8m4(), __riscv_vsetvlmax_e8m8());
  uint16_t shifts[] = {0, 1, 7, 32, 64, 128, 192, 256, 320, 383};
  const char *names[] = {"libc", "m1", "m2", "m4", "m8"};
  cpy_t fns[] = {cpy_libc, cpy_m1, cpy_m2, cpy_m4, cpy_m8};
  for (unsigned si = 0; si < sizeof(shifts) / sizeof(shifts[0]); si++) {
    uint16_t s = shifts[si];
    printf("shift=%3u ", s);
    for (int fi = 0; fi < 5; fi++) {
      double us;
      if (s == 0) {
        for (int w = 0; w < 5; w++)
          fns[fi](dst, src, Z);
        double t0 = ns_now();
        for (int r = 0; r < 20000; r++)
          fns[fi](dst, src, Z);
        us = (ns_now() - t0) / 20000.0 / 1000.0;
      } else {
        us = bench_circ(fns[fi], dst, src, Z, s, 20000);
      }
      printf("%s=%.3f ", names[fi], us);
    }
    printf("us\n");
  }
  return 0;
}

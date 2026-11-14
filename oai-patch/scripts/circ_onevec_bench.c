/* A100: whole-vector circular shift when Z <= VLMAX */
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

static void circ_two(int8_t *dst, const int8_t *src, uint16_t Z, uint16_t s)
{
  if (s == 0 || s >= Z) {
    for (uint32_t i = 0; i < Z;) {
      size_t vl = __riscv_vsetvl_e8m4(Z - i);
      __riscv_vse8_v_i8m4(dst + i, __riscv_vle8_v_i8m4(src + i, vl), vl);
      i += (uint32_t)vl;
    }
    return;
  }
  uint16_t rem = (uint16_t)(Z - s);
  for (uint32_t i = 0; i < rem;) {
    size_t vl = __riscv_vsetvl_e8m4(rem - i);
    __riscv_vse8_v_i8m4(dst + i, __riscv_vle8_v_i8m4(src + s + i, vl), vl);
    i += (uint32_t)vl;
  }
  for (uint32_t i = 0; i < s;) {
    size_t vl = __riscv_vsetvl_e8m4(s - i);
    __riscv_vse8_v_i8m4(dst + rem + i, __riscv_vle8_v_i8m4(src + i, vl), vl);
    i += (uint32_t)vl;
  }
}

static void circ_one(int8_t *dst, const int8_t *src, uint16_t Z, uint16_t s)
{
  size_t vl = Z;
  vint8m4_t v = __riscv_vle8_v_i8m4(src, vl);
  if (s == 0 || s >= Z) {
    __riscv_vse8_v_i8m4(dst, v, vl);
    return;
  }
  vint8m4_t lo = __riscv_vslidedown_vx_i8m4(v, s, vl);
  vint8m4_t out = __riscv_vslideup_vx_i8m4(lo, v, (size_t)(Z - s), vl);
  __riscv_vse8_v_i8m4(dst, out, vl);
}

static void inv_one(int8_t *dst, const int8_t *src, uint16_t Z, uint16_t s)
{
  size_t vl = Z;
  vint8m4_t v = __riscv_vle8_v_i8m4(src, vl);
  if (s == 0 || s >= Z) {
    __riscv_vse8_v_i8m4(dst, v, vl);
    return;
  }
  vint8m4_t lo = __riscv_vslidedown_vx_i8m4(v, (size_t)(Z - s), vl);
  vint8m4_t out = __riscv_vslideup_vx_i8m4(lo, v, s, vl);
  __riscv_vse8_v_i8m4(dst, out, vl);
}

int main(void)
{
  uint16_t Z = 384;
  printf("VLMAX_e8m4=%zu\n", __riscv_vsetvlmax_e8m4());
  if (__riscv_vsetvlmax_e8m4() < Z) {
    printf("skip: Z > VLMAX\n");
    return 0;
  }
  int8_t *src = aligned_alloc(64, Z);
  int8_t *a = aligned_alloc(64, Z);
  int8_t *b = aligned_alloc(64, Z);
  for (uint16_t i = 0; i < Z; i++)
    src[i] = (int8_t)(i * 3);

  uint16_t shifts[] = {0, 1, 7, 32, 64, 128, 192, 256, 320, 383};
  for (unsigned i = 0; i < sizeof(shifts) / sizeof(shifts[0]); i++) {
    uint16_t s = shifts[i];
    circ_two(a, src, Z, s);
    circ_one(b, src, Z, s);
    int mis = memcmp(a, b, Z);
    /* also check inv against scalar ref */
    for (uint16_t j = 0; j < Z; j++)
      a[j] = src[(j + Z - s) % Z]; /* inv: dst[j]=src[(j-s+Z)%Z]? wait */
    /* inv: dst[s:Z]=src[0:Z-s], dst[0:s]=src[Z-s:Z]
       => dst[j] = src[(j-s+Z)%Z] yes */
    for (uint16_t j = 0; j < Z; j++)
      a[j] = src[(j + Z - s) % Z];
    inv_one(b, src, Z, s);
    int mis_inv = memcmp(a, b, Z);

    for (int w = 0; w < 20; w++)
      circ_two(b, src, Z, s);
    double t0 = ns_now();
    for (int r = 0; r < 50000; r++)
      circ_two(b, src, Z, s);
    double us2 = (ns_now() - t0) / 50000.0 / 1000.0;

    for (int w = 0; w < 20; w++)
      circ_one(b, src, Z, s);
    t0 = ns_now();
    for (int r = 0; r < 50000; r++)
      circ_one(b, src, Z, s);
    double us1 = (ns_now() - t0) / 50000.0 / 1000.0;

    printf("s=%3u circ_two=%.4f circ_one=%.4f mis=%d mis_inv=%d\n", s, us2, us1, mis, mis_inv);
  }
  return 0;
}

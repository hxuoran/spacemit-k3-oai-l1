/* Microbench: llr2bit RVV variants on K3 X100 vs A100 */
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

static void hd_m8(uint8_t *out, const int8_t *llr, uint32_t n)
{
  for (uint32_t i = 0; i < n;) {
    size_t vl = __riscv_vsetvl_e8m8(n - i);
    vint8m8_t v = __riscv_vle8_v_i8m8(llr + i, vl);
    vint8m8_t bits = __riscv_vand_vx_i8m8(__riscv_vsra_vx_i8m8(v, 7, vl), 1, vl);
    __riscv_vse8_v_i8m8((int8_t *)(out + i), bits, vl);
    i += (uint32_t)vl;
  }
}

static void hd_m1(uint8_t *out, const int8_t *llr, uint32_t n)
{
  for (uint32_t i = 0; i < n;) {
    size_t vl = __riscv_vsetvl_e8m1(n - i);
    vint8m1_t v = __riscv_vle8_v_i8m1(llr + i, vl);
    vint8m1_t bits = __riscv_vand_vx_i8m1(__riscv_vsra_vx_i8m1(v, 7, vl), 1, vl);
    __riscv_vse8_v_i8m1((int8_t *)(out + i), bits, vl);
    i += (uint32_t)vl;
  }
}

static void hd_m8_vmslt(uint8_t *out, const int8_t *llr, uint32_t n)
{
  for (uint32_t i = 0; i < n;) {
    size_t vl = __riscv_vsetvl_e8m8(n - i);
    vint8m8_t v = __riscv_vle8_v_i8m8(llr + i, vl);
    vbool1_t m = __riscv_vmslt_vx_i8m8_b1(v, 0, vl);
    vint8m8_t bits = __riscv_vmerge_vxm_i8m8(__riscv_vmv_v_x_i8m8(0, vl), 1, m, vl);
    __riscv_vse8_v_i8m8((int8_t *)(out + i), bits, vl);
    i += (uint32_t)vl;
  }
}

static void hd_scalar(uint8_t *out, const int8_t *llr, uint32_t n)
{
  for (uint32_t i = 0; i < n; i++)
    out[i] = (uint8_t)(llr[i] < 0);
}

static void hd_scalar_srl(uint8_t *out, const int8_t *llr, uint32_t n)
{
  for (uint32_t i = 0; i < n; i++)
    out[i] = (uint8_t)(((uint8_t)llr[i]) >> 7);
}

typedef void (*hd_fn)(uint8_t *, const int8_t *, uint32_t);

static double bench(hd_fn fn, uint8_t *out, const int8_t *llr, uint32_t n, int reps)
{
  for (int w = 0; w < 5; w++)
    fn(out, llr, n);
  double t0 = ns_now();
  for (int r = 0; r < reps; r++)
    fn(out, llr, n);
  double t1 = ns_now();
  return (t1 - t0) / (double)reps / 1000.0; /* us */
}

int main(int argc, char **argv)
{
  uint32_t n = 8448;
  int reps = 2000;
  if (argc > 1)
    n = (uint32_t)atoi(argv[1]);
  if (argc > 2)
    reps = atoi(argv[2]);

  int8_t *llr = aligned_alloc(64, n);
  uint8_t *out = aligned_alloc(64, n);
  if (!llr || !out)
    return 1;
  for (uint32_t i = 0; i < n; i++)
    llr[i] = (int8_t)((i * 37) ^ 0xA5);

  size_t vlmax = __riscv_vsetvlmax_e8m1();
  printf("VLEN_bytes=%zu n=%u reps=%d\n", vlmax, n, reps);
  printf("scalar      %.3f us\n", bench(hd_scalar, out, llr, n, reps));
  printf("scalar_srl  %.3f us\n", bench(hd_scalar_srl, out, llr, n, reps));
  printf("rvv_m1      %.3f us\n", bench(hd_m1, out, llr, n, reps));
  printf("rvv_m8      %.3f us\n", bench(hd_m8, out, llr, n, reps));
  printf("rvv_m8_merge%.3f us\n", bench(hd_m8_vmslt, out, llr, n, reps));

  /* correctness spot-check */
  uint8_t *ref = malloc(n);
  hd_scalar(ref, llr, n);
  hd_m8(out, llr, n);
  int mism = 0;
  for (uint32_t i = 0; i < n; i++)
    if (out[i] != ref[i])
      mism++;
  printf("m8_mismatches=%d\n", mism);
  free(ref);
  free(llr);
  free(out);
  return 0;
}

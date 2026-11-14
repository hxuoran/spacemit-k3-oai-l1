/* Compare packed hard-decision paths used by ldpctest (outMode=BIT). */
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

/* OAI comment: byte i bit7=a[8i] ... bit0=a[8i+7] */
static void packed_scalar(uint8_t *out, const int8_t *llr, uint16_t numLLR)
{
  const uint32_t M = numLLR >> 3;
  const uint32_t Mr = numLLR & 7;
  for (uint32_t i = 0; i < M; i++) {
    const int8_t *p = llr + (i << 3);
    uint8_t b = 0;
    b |= (uint8_t)(p[0] < 0) << 7;
    b |= (uint8_t)(p[1] < 0) << 6;
    b |= (uint8_t)(p[2] < 0) << 5;
    b |= (uint8_t)(p[3] < 0) << 4;
    b |= (uint8_t)(p[4] < 0) << 3;
    b |= (uint8_t)(p[5] < 0) << 2;
    b |= (uint8_t)(p[6] < 0) << 1;
    b |= (uint8_t)(p[7] < 0) << 0;
    out[i] = b;
  }
  if (Mr) {
    const int8_t *p = llr + (M << 3);
    uint8_t b = 0;
    for (uint32_t k = 0; k < Mr; k++)
      b |= (uint8_t)(p[k] < 0) << (7 - k);
    out[M] = b;
  }
}

/* RVV: sign→0/1 then pack 8 lanes with weighted sum (MSB-first). */
static void packed_rvv_wsum(uint8_t *out, const int8_t *llr, uint16_t numLLR)
{
  static const uint8_t weights[8] __attribute__((aligned(8))) =
      {128, 64, 32, 16, 8, 4, 2, 1};
  const uint32_t M = numLLR >> 3;
  const uint32_t Mr = numLLR & 7;
  const vuint8m1_t w = __riscv_vle8_v_u8m1(weights, 8);

  for (uint32_t i = 0; i < M; i++) {
    vint8m1_t v = __riscv_vle8_v_i8m1(llr + (i << 3), 8);
    vuint8m1_t s = __riscv_vsrl_vx_u8m1(__riscv_vreinterpret_v_i8m1_u8m1(v), 7, 8);
    vuint16m2_t prod = __riscv_vwmulu_vv_u16m2(s, w, 8);
    vuint16m1_t z = __riscv_vmv_v_x_u16m1(0, 1);
    vuint16m1_t sum = __riscv_vredsum_vs_u16m2_u16m1(prod, z, 8);
    out[i] = (uint8_t)__riscv_vmv_x_s_u16m1_u16(sum);
  }
  if (Mr) {
    const int8_t *p = llr + (M << 3);
    uint8_t b = 0;
    for (uint32_t k = 0; k < Mr; k++)
      b |= (uint8_t)(p[k] < 0) << (7 - k);
    out[M] = b;
  }
}

/* RVV m8 batch: process many groups via scalar pack of vector signs (hybrid). */
static void packed_rvv_m8_extract(uint8_t *out, const int8_t *llr, uint16_t numLLR)
{
  const uint32_t n = numLLR & ~7u;
  uint32_t i = 0;
  for (; i < n;) {
    size_t vl = __riscv_vsetvl_e8m8(n - i);
    vl = vl & ~7u;
    if (vl == 0)
      break;
    vint8m8_t v = __riscv_vle8_v_i8m8(llr + i, vl);
    vuint8m8_t s = __riscv_vsrl_vx_u8m8(__riscv_vreinterpret_v_i8m8_u8m8(v), 7, vl);
    /* store 0/1 then scalar-pack — stresses store path like old unpacked */
    uint8_t tmp[1024];
    if (vl > sizeof(tmp))
      vl = sizeof(tmp) & ~7u;
    __riscv_vse8_v_u8m8(tmp, s, vl);
    uint32_t nb = (uint32_t)(vl >> 3);
    for (uint32_t g = 0; g < nb; g++) {
      const uint8_t *p = tmp + (g << 3);
      out[(i >> 3) + g] =
          (uint8_t)((p[0] << 7) | (p[1] << 6) | (p[2] << 5) | (p[3] << 4) |
                    (p[4] << 3) | (p[5] << 2) | (p[6] << 1) | p[7]);
    }
    i += (uint32_t)vl;
  }
  if (i < numLLR) {
    uint8_t b = 0;
    uint32_t base = i;
    for (; i < numLLR; i++)
      b |= (uint8_t)(llr[i] < 0) << (7 - (i - base));
    out[base >> 3] = b;
  }
}

/* Unrolled scalar using unsigned >>7 (branchless). */
static void packed_scalar_srl(uint8_t *out, const int8_t *llr, uint16_t numLLR)
{
  const uint32_t M = numLLR >> 3;
  const uint32_t Mr = numLLR & 7;
  for (uint32_t i = 0; i < M; i++) {
    const uint8_t *p = (const uint8_t *)(llr + (i << 3));
    out[i] = (uint8_t)((p[0] >> 7) << 7 | (p[1] >> 7) << 6 | (p[2] >> 7) << 5 |
                       (p[3] >> 7) << 4 | (p[4] >> 7) << 3 | (p[5] >> 7) << 2 |
                       (p[6] >> 7) << 1 | (p[7] >> 7));
  }
  if (Mr) {
    const uint8_t *p = (const uint8_t *)(llr + (M << 3));
    uint8_t b = 0;
    for (uint32_t k = 0; k < Mr; k++)
      b |= (uint8_t)(p[k] >> 7) << (7 - k);
    out[M] = b;
  }
}

typedef void (*fn_t)(uint8_t *, const int8_t *, uint16_t);

static double bench(fn_t fn, uint8_t *out, const int8_t *llr, uint16_t n, int reps)
{
  for (int w = 0; w < 10; w++)
    fn(out, llr, n);
  double t0 = ns_now();
  for (int r = 0; r < reps; r++)
    fn(out, llr, n);
  return (ns_now() - t0) / (double)reps / 1000.0;
}

int main(int argc, char **argv)
{
  uint16_t n = 8448;
  int reps = 5000;
  if (argc > 1)
    n = (uint16_t)atoi(argv[1]);
  if (argc > 2)
    reps = atoi(argv[2]);

  int8_t *llr = aligned_alloc(64, n + 32);
  uint8_t *out = aligned_alloc(64, (n + 7) / 8 + 32);
  uint8_t *ref = aligned_alloc(64, (n + 7) / 8 + 32);
  for (uint16_t i = 0; i < n; i++)
    llr[i] = (int8_t)((i * 37) ^ 0xA5);

  size_t vl1 = __riscv_vsetvlmax_e8m1();
  printf("VLEN_e8m1=%zu n=%u reps=%d\n", vl1, n, reps);
  packed_scalar(ref, llr, n);
  packed_rvv_wsum(out, llr, n);
  int mism = memcmp(ref, out, (n + 7) / 8);
  printf("wsum_mismatch=%d\n", mism);
  packed_scalar_srl(out, llr, n);
  printf("srl_mismatch=%d\n", memcmp(ref, out, (n + 7) / 8));
  packed_rvv_m8_extract(out, llr, n);
  printf("m8_mismatch=%d\n", memcmp(ref, out, (n + 7) / 8));

  printf("scalar      %.3f us\n", bench(packed_scalar, out, llr, n, reps));
  printf("scalar_srl  %.3f us\n", bench(packed_scalar_srl, out, llr, n, reps));
  printf("rvv_wsum    %.3f us\n", bench(packed_rvv_wsum, out, llr, n, reps));
  printf("rvv_m8ext   %.3f us\n", bench(packed_rvv_m8_extract, out, llr, n, reps));
  free(llr);
  free(out);
  free(ref);
  return 0;
}

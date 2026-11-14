/* A100: vsm mask pack vs wsum for packed HD */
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

static inline uint8_t brev8(uint8_t b)
{
  b = (uint8_t)(((b & 0xF0) >> 4) | ((b & 0x0F) << 4));
  b = (uint8_t)(((b & 0xCC) >> 2) | ((b & 0x33) << 2));
  b = (uint8_t)(((b & 0xAA) >> 1) | ((b & 0x55) << 1));
  return b;
}

static void packed_scalar(uint8_t *out, const int8_t *llr, uint16_t numLLR)
{
  const uint32_t M = numLLR >> 3;
  for (uint32_t i = 0; i < M; i++) {
    const uint8_t *p = (const uint8_t *)(llr + (i << 3));
    out[i] = (uint8_t)(((p[0] >> 7) << 7) | ((p[1] >> 7) << 6) | ((p[2] >> 7) << 5) |
                       ((p[3] >> 7) << 4) | ((p[4] >> 7) << 3) | ((p[5] >> 7) << 2) |
                       ((p[6] >> 7) << 1) | (p[7] >> 7));
  }
}

static void packed_wsum(uint8_t *out, const int8_t *llr, uint16_t numLLR)
{
  static const uint8_t weights[8] __attribute__((aligned(8))) =
      {128, 64, 32, 16, 8, 4, 2, 1};
  const uint32_t M = numLLR >> 3;
  const vuint8m1_t w = __riscv_vle8_v_u8m1(weights, 8);
  for (uint32_t i = 0; i < M; i++) {
    vint8m1_t v = __riscv_vle8_v_i8m1(llr + (i << 3), 8);
    vuint8m1_t s = __riscv_vsrl_vx_u8m1(__riscv_vreinterpret_v_i8m1_u8m1(v), 7, 8);
    vuint16m2_t prod = __riscv_vwmulu_vv_u16m2(s, w, 8);
    vuint16m1_t sum = __riscv_vredsum_vs_u16m2_u16m1(prod, __riscv_vmv_v_x_u16m1(0, 1), 8);
    out[i] = (uint8_t)__riscv_vmv_x_s_u16m1_u16(sum);
  }
}

static void packed_vsm(uint8_t *out, const int8_t *llr, uint16_t numLLR)
{
  uint32_t n = numLLR & ~7u;
  uint32_t i = 0;
  for (; i < n;) {
    size_t vl = __riscv_vsetvl_e8m1(n - i);
    vl &= ~7u;
    if (!vl)
      break;
    vint8m1_t v = __riscv_vle8_v_i8m1(llr + i, vl);
    vbool8_t m = __riscv_vmslt_vx_i8m1_b8(v, 0, vl);
    __riscv_vsm_v_b8(out + (i >> 3), m, vl);
    uint32_t nbytes = (uint32_t)(vl >> 3);
    for (uint32_t j = 0; j < nbytes; j++)
      out[(i >> 3) + j] = brev8(out[(i >> 3) + j]);
    i += (uint32_t)vl;
  }
}

#ifdef __riscv_zvbb
static void packed_vsm_vbrev8(uint8_t *out, const int8_t *llr, uint16_t numLLR)
{
  uint32_t n = numLLR & ~7u;
  uint32_t i = 0;
  for (; i < n;) {
    size_t vl = __riscv_vsetvl_e8m1(n - i);
    vl &= ~7u;
    if (!vl)
      break;
    vint8m1_t v = __riscv_vle8_v_i8m1(llr + i, vl);
    vbool8_t m = __riscv_vmslt_vx_i8m1_b8(v, 0, vl);
    uint32_t nbytes = (uint32_t)(vl >> 3);
    __riscv_vsm_v_b8(out + (i >> 3), m, vl);
    size_t vl2 = __riscv_vsetvl_e8m1(nbytes);
    vuint8m1_t bytes = __riscv_vle8_v_u8m1(out + (i >> 3), vl2);
    bytes = __riscv_vbrev8_v_u8m1(bytes, vl2);
    __riscv_vse8_v_u8m1(out + (i >> 3), bytes, vl2);
    i += (uint32_t)vl;
  }
}
#endif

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
  int reps = 8000;
  if (argc > 1)
    n = (uint16_t)atoi(argv[1]);
  int8_t *llr = aligned_alloc(64, n);
  uint8_t *out = aligned_alloc(64, n / 8 + 64);
  uint8_t *ref = aligned_alloc(64, n / 8 + 64);
  for (uint16_t i = 0; i < n; i++)
    llr[i] = (int8_t)((i * 37) ^ 0xA5);

  printf("VLEN_e8m1=%zu\n", __riscv_vsetvlmax_e8m1());
  packed_scalar(ref, llr, n);
  packed_vsm(out, llr, n);
  printf("vsm_mismatch=%d\n", memcmp(ref, out, n / 8));
  packed_wsum(out, llr, n);
  printf("wsum_mismatch=%d\n", memcmp(ref, out, n / 8));

  printf("scalar  %.3f us\n", bench(packed_scalar, out, llr, n, reps));
  printf("wsum    %.3f us\n", bench(packed_wsum, out, llr, n, reps));
  printf("vsm     %.3f us\n", bench(packed_vsm, out, llr, n, reps));
#ifdef __riscv_zvbb
  packed_vsm_vbrev8(out, llr, n);
  printf("vbrev_mismatch=%d\n", memcmp(ref, out, n / 8));
  printf("vsm_brev%.3f us\n", bench(packed_vsm_vbrev8, out, llr, n, reps));
#else
  printf("zvbb not enabled at compile time\n");
#endif
  return 0;
}

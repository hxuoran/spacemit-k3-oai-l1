/* A100 VLEN=1024: CN/BN/circ LMUL m4 vs m8 with realistic nEl. */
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

static void cn_m4(int8_t *buf, int8_t *res, uint32_t d, uint32_t nEl, uint32_t off)
{
  for (uint32_t i = 0; i < nEl;) {
    size_t vl = __riscv_vsetvl_e8m4(nEl - i);
    vint8m4_t vmin1 = __riscv_vmv_v_x_i8m4(127, vl);
    vint8m4_t vmin2 = __riscv_vmv_v_x_i8m4(127, vl);
    vint8m4_t vsgn = __riscv_vmv_v_x_i8m4(0, vl);
    for (uint32_t k = 0; k < d; k++) {
      vint8m4_t vk = __riscv_vle8_v_i8m4(buf + (size_t)k * off + i, vl);
      vint8m4_t a = __riscv_vmax_vv_i8m4(vk, __riscv_vneg_v_i8m4(vk, vl), vl);
      vsgn = __riscv_vxor_vv_i8m4(vsgn, vk, vl);
      vuint8m4_t ua = __riscv_vreinterpret_v_i8m4_u8m4(a);
      vuint8m4_t u1 = __riscv_vreinterpret_v_i8m4_u8m4(vmin1);
      vuint8m4_t u2 = __riscv_vreinterpret_v_i8m4_u8m4(vmin2);
      vmin1 = __riscv_vreinterpret_v_u8m4_i8m4(__riscv_vminu_vv_u8m4(u1, ua, vl));
      vmin2 = __riscv_vreinterpret_v_u8m4_i8m4(
          __riscv_vminu_vv_u8m4(u2, __riscv_vmaxu_vv_u8m4(u1, ua, vl), vl));
    }
    for (uint32_t k = 0; k < d; k++) {
      vint8m4_t vk = __riscv_vle8_v_i8m4(buf + (size_t)k * off + i, vl);
      vint8m4_t a = __riscv_vmax_vv_i8m4(vk, __riscv_vneg_v_i8m4(vk, vl), vl);
      vbool2_t eq = __riscv_vmseq_vv_i8m4_b2(a, vmin1, vl);
      vint8m4_t mag = __riscv_vmerge_vvm_i8m4(vmin1, vmin2, eq, vl);
      vbool2_t neg = __riscv_vmslt_vx_i8m4_b2(__riscv_vxor_vv_i8m4(vsgn, vk, vl), 0, vl);
      __riscv_vse8_v_i8m4(res + (size_t)k * off + i,
                          __riscv_vmerge_vvm_i8m4(mag, __riscv_vneg_v_i8m4(mag, vl), neg, vl), vl);
    }
    i += (uint32_t)vl;
  }
}

static void cn_m8(int8_t *buf, int8_t *res, uint32_t d, uint32_t nEl, uint32_t off)
{
  for (uint32_t i = 0; i < nEl;) {
    size_t vl = __riscv_vsetvl_e8m8(nEl - i);
    vint8m8_t vmin1 = __riscv_vmv_v_x_i8m8(127, vl);
    vint8m8_t vmin2 = __riscv_vmv_v_x_i8m8(127, vl);
    vint8m8_t vsgn = __riscv_vmv_v_x_i8m8(0, vl);
    for (uint32_t k = 0; k < d; k++) {
      vint8m8_t vk = __riscv_vle8_v_i8m8(buf + (size_t)k * off + i, vl);
      vint8m8_t a = __riscv_vmax_vv_i8m8(vk, __riscv_vneg_v_i8m8(vk, vl), vl);
      vsgn = __riscv_vxor_vv_i8m8(vsgn, vk, vl);
      vuint8m8_t ua = __riscv_vreinterpret_v_i8m8_u8m8(a);
      vuint8m8_t u1 = __riscv_vreinterpret_v_i8m8_u8m8(vmin1);
      vuint8m8_t u2 = __riscv_vreinterpret_v_i8m8_u8m8(vmin2);
      vmin1 = __riscv_vreinterpret_v_u8m8_i8m8(__riscv_vminu_vv_u8m8(u1, ua, vl));
      vmin2 = __riscv_vreinterpret_v_u8m8_i8m8(
          __riscv_vminu_vv_u8m8(u2, __riscv_vmaxu_vv_u8m8(u1, ua, vl), vl));
    }
    for (uint32_t k = 0; k < d; k++) {
      vint8m8_t vk = __riscv_vle8_v_i8m8(buf + (size_t)k * off + i, vl);
      vint8m8_t a = __riscv_vmax_vv_i8m8(vk, __riscv_vneg_v_i8m8(vk, vl), vl);
      vbool1_t eq = __riscv_vmseq_vv_i8m8_b1(a, vmin1, vl);
      vint8m8_t mag = __riscv_vmerge_vvm_i8m8(vmin1, vmin2, eq, vl);
      vbool1_t neg = __riscv_vmslt_vx_i8m8_b1(__riscv_vxor_vv_i8m8(vsgn, vk, vl), 0, vl);
      __riscv_vse8_v_i8m8(res + (size_t)k * off + i,
                          __riscv_vmerge_vvm_i8m8(mag, __riscv_vneg_v_i8m8(mag, vl), neg, vl), vl);
    }
    i += (uint32_t)vl;
  }
}

static void bn_m2(int8_t *buf, int8_t *qdst, int8_t *res, int8_t *llr, uint32_t d, uint32_t nEl, uint32_t off)
{
  for (uint32_t i = 0; i < nEl;) {
    size_t vl = __riscv_vsetvl_e8m2(nEl - i);
    vint16m4_t acc = __riscv_vwcvt_x_x_v_i16m4(__riscv_vle8_v_i8m2(buf + i, vl), vl);
    for (uint32_t k = 1; k < d; k++)
      acc = __riscv_vadd_vv_i16m4(acc, __riscv_vwcvt_x_x_v_i16m4(__riscv_vle8_v_i8m2(buf + (size_t)k * off + i, vl), vl), vl);
    acc = __riscv_vadd_vv_i16m4(acc, __riscv_vwcvt_x_x_v_i16m4(__riscv_vle8_v_i8m2(llr + i, vl), vl), vl);
    vint8m2_t q = __riscv_vnclip_wx_i8m2(acc, 0, __RISCV_VXRM_RNU, vl);
    __riscv_vse8_v_i8m2(qdst + i, q, vl);
    for (uint32_t k = 0; k < d; k++) {
      vint8m2_t r = __riscv_vle8_v_i8m2(buf + (size_t)k * off + i, vl);
      __riscv_vse8_v_i8m2(res + (size_t)k * off + i, __riscv_vssub_vv_i8m2(q, r, vl), vl);
    }
    i += (uint32_t)vl;
  }
}

static void bn_m4(int8_t *buf, int8_t *qdst, int8_t *res, int8_t *llr, uint32_t d, uint32_t nEl, uint32_t off)
{
  for (uint32_t i = 0; i < nEl;) {
    size_t vl = __riscv_vsetvl_e8m4(nEl - i);
    vint16m8_t acc = __riscv_vwcvt_x_x_v_i16m8(__riscv_vle8_v_i8m4(buf + i, vl), vl);
    for (uint32_t k = 1; k < d; k++)
      acc = __riscv_vadd_vv_i16m8(acc, __riscv_vwcvt_x_x_v_i16m8(__riscv_vle8_v_i8m4(buf + (size_t)k * off + i, vl), vl), vl);
    acc = __riscv_vadd_vv_i16m8(acc, __riscv_vwcvt_x_x_v_i16m8(__riscv_vle8_v_i8m4(llr + i, vl), vl), vl);
    vint8m4_t q = __riscv_vnclip_wx_i8m4(acc, 0, __RISCV_VXRM_RNU, vl);
    __riscv_vse8_v_i8m4(qdst + i, q, vl);
    for (uint32_t k = 0; k < d; k++) {
      vint8m4_t r = __riscv_vle8_v_i8m4(buf + (size_t)k * off + i, vl);
      __riscv_vse8_v_i8m4(res + (size_t)k * off + i, __riscv_vssub_vv_i8m4(q, r, vl), vl);
    }
    i += (uint32_t)vl;
  }
}

static void circ_m4(int8_t *dst, const int8_t *src, uint16_t Z, uint16_t s)
{
  size_t vl = Z;
  vint8m4_t v = __riscv_vle8_v_i8m4(src, vl);
  if (!s) {
    __riscv_vse8_v_i8m4(dst, v, vl);
    return;
  }
  __riscv_vse8_v_i8m4(dst, __riscv_vslideup_vx_i8m4(__riscv_vslidedown_vx_i8m4(v, s, vl), v, (size_t)(Z - s), vl), vl);
}

static void circ_m8(int8_t *dst, const int8_t *src, uint16_t Z, uint16_t s)
{
  size_t vl = Z;
  vint8m8_t v = __riscv_vle8_v_i8m8(src, vl);
  if (!s) {
    __riscv_vse8_v_i8m8(dst, v, vl);
    return;
  }
  __riscv_vse8_v_i8m8(dst, __riscv_vslideup_vx_i8m8(__riscv_vslidedown_vx_i8m8(v, s, vl), v, (size_t)(Z - s), vl), vl);
}

int main(void)
{
  printf("VLMAX m1=%zu m2=%zu m4=%zu m8=%zu\n",
         __riscv_vsetvlmax_e8m1(), __riscv_vsetvlmax_e8m2(),
         __riscv_vsetvlmax_e8m4(), __riscv_vsetvlmax_e8m8());

  uint32_t Z = 384;
  uint32_t nels[] = {384, 768, 1536, 3072, 6144, 12288};
  uint32_t deg = 6;
  size_t cap = 20ull * 20000;
  int8_t *buf = aligned_alloc(64, cap);
  int8_t *res = aligned_alloc(64, cap);
  int8_t *ref = aligned_alloc(64, cap);
  int8_t *llr = aligned_alloc(64, cap);
  int8_t *q = aligned_alloc(64, cap);
  for (size_t i = 0; i < cap; i++)
    buf[i] = (int8_t)((i * 17) ^ 0x3c);

  printf("--- CN m4 vs m8 ---\n");
  for (unsigned ni = 0; ni < sizeof(nels) / sizeof(nels[0]); ni++) {
    uint32_t nEl = nels[ni];
    uint32_t off = 64 * Z;
    cn_m4(buf, ref, deg, nEl, off);
    cn_m8(buf, res, deg, nEl, off);
    int mis = memcmp(ref, res, (size_t)deg * off > (size_t)nEl ? nEl : (size_t)deg * off);
    /* compare only first plane strip length used */
    mis = memcmp(ref, res, nEl); /* rough: first plane only; full check: */
    size_t bytes = (size_t)deg * off;
    if (bytes > cap)
      bytes = cap;
    cn_m4(buf, ref, deg, nEl, off);
    cn_m8(buf, res, deg, nEl, off);
    mis = memcmp(ref, res, (size_t)deg * off);

    for (int w = 0; w < 5; w++)
      cn_m4(buf, res, deg, nEl, off);
    double t0 = ns_now();
    for (int r = 0; r < 100; r++)
      cn_m4(buf, res, deg, nEl, off);
    double t4 = (ns_now() - t0) / 100.0 / 1000.0;

    for (int w = 0; w < 5; w++)
      cn_m8(buf, res, deg, nEl, off);
    t0 = ns_now();
    for (int r = 0; r < 100; r++)
      cn_m8(buf, res, deg, nEl, off);
    double t8 = (ns_now() - t0) / 100.0 / 1000.0;
    printf("nEl=%5u  m4=%.2f m8=%.2f us  ratio=%.2f  mis=%d\n", nEl, t4, t8, t4 / t8, mis);
  }

  printf("--- BN fused m2 vs m4 (d=6) ---\n");
  for (unsigned ni = 0; ni < 4; ni++) {
    uint32_t nEl = nels[ni + 2];
    uint32_t off = 32 * Z;
    for (int w = 0; w < 5; w++)
      bn_m2(buf, q, res, llr, deg, nEl, off);
    double t0 = ns_now();
    for (int r = 0; r < 100; r++)
      bn_m2(buf, q, res, llr, deg, nEl, off);
    double t2 = (ns_now() - t0) / 100.0 / 1000.0;
    for (int w = 0; w < 5; w++)
      bn_m4(buf, q, res, llr, deg, nEl, off);
    t0 = ns_now();
    for (int r = 0; r < 100; r++)
      bn_m4(buf, q, res, llr, deg, nEl, off);
    double t4 = (ns_now() - t0) / 100.0 / 1000.0;
    printf("nEl=%5u  m2=%.2f m4=%.2f us  ratio=%.2f\n", nEl, t2, t4, t2 / t4);
  }

  if (__riscv_vsetvlmax_e8m8() >= 384) {
    int8_t *src = aligned_alloc(64, 384);
    int8_t *d4 = aligned_alloc(64, 384);
    int8_t *d8 = aligned_alloc(64, 384);
    for (int i = 0; i < 384; i++)
      src[i] = (int8_t)i;
    printf("--- circ onevec m4 vs m8 Z=384 ---\n");
    uint16_t sh[] = {1, 7, 64, 128, 192, 320};
    for (unsigned i = 0; i < 6; i++) {
      uint16_t s = sh[i];
      circ_m4(d4, src, 384, s);
      circ_m8(d8, src, 384, s);
      int mis = memcmp(d4, d8, 384);
      double t0 = ns_now();
      for (int r = 0; r < 40000; r++)
        circ_m4(d4, src, 384, s);
      double u4 = (ns_now() - t0) / 40000.0 / 1000.0;
      t0 = ns_now();
      for (int r = 0; r < 40000; r++)
        circ_m8(d8, src, 384, s);
      double u8 = (ns_now() - t0) / 40000.0 / 1000.0;
      printf("s=%3u m4=%.4f m8=%.4f mis=%d\n", s, u4, u8, mis);
    }
  }
  return 0;
}

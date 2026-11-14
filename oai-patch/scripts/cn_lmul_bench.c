/* CN min-sum LMUL sweep on K3 (synthetic buffers). */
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

#define OFF 384

static void cn_m1(int8_t *buf, int8_t *res, uint32_t numBN, uint32_t nEl, uint32_t byteOff)
{
  for (uint32_t i = 0; i < nEl;) {
    size_t vl = __riscv_vsetvl_e8m1(nEl - i);
    vint8m1_t vmin1 = __riscv_vmv_v_x_i8m1(127, vl);
    vint8m1_t vmin2 = __riscv_vmv_v_x_i8m1(127, vl);
    vint8m1_t vsgn = __riscv_vmv_v_x_i8m1(0, vl);
    for (uint32_t k = 0; k < numBN; k++) {
      vint8m1_t vk = __riscv_vle8_v_i8m1(buf + (size_t)k * byteOff + i, vl);
      vint8m1_t vak = __riscv_vmax_vv_i8m1(vk, __riscv_vneg_v_i8m1(vk, vl), vl);
      vsgn = __riscv_vxor_vv_i8m1(vsgn, vk, vl);
      vuint8m1_t u1 = __riscv_vreinterpret_v_i8m1_u8m1(vmin1);
      vuint8m1_t u2 = __riscv_vreinterpret_v_i8m1_u8m1(vmin2);
      vuint8m1_t ua = __riscv_vreinterpret_v_i8m1_u8m1(vak);
      vuint8m1_t n1 = __riscv_vminu_vv_u8m1(u1, ua, vl);
      vuint8m1_t n2 = __riscv_vminu_vv_u8m1(u2, __riscv_vmaxu_vv_u8m1(u1, ua, vl), vl);
      vmin1 = __riscv_vreinterpret_v_u8m1_i8m1(n1);
      vmin2 = __riscv_vreinterpret_v_u8m1_i8m1(n2);
    }
    for (uint32_t k = 0; k < numBN; k++) {
      vint8m1_t vk = __riscv_vle8_v_i8m1(buf + (size_t)k * byteOff + i, vl);
      vint8m1_t vak = __riscv_vmax_vv_i8m1(vk, __riscv_vneg_v_i8m1(vk, vl), vl);
      vbool8_t eq = __riscv_vmseq_vv_i8m1_b8(vak, vmin1, vl);
      vint8m1_t mag = __riscv_vmerge_vvm_i8m1(vmin1, vmin2, eq, vl);
      vint8m1_t ox = __riscv_vxor_vv_i8m1(vsgn, vk, vl);
      vbool8_t neg = __riscv_vmslt_vx_i8m1_b8(ox, 0, vl);
      vint8m1_t out = __riscv_vmerge_vvm_i8m1(mag, __riscv_vneg_v_i8m1(mag, vl), neg, vl);
      __riscv_vse8_v_i8m1(res + (size_t)k * byteOff + i, out, vl);
    }
    i += (uint32_t)vl;
  }
}

static void cn_m2(int8_t *buf, int8_t *res, uint32_t numBN, uint32_t nEl, uint32_t byteOff)
{
  for (uint32_t i = 0; i < nEl;) {
    size_t vl = __riscv_vsetvl_e8m2(nEl - i);
    vint8m2_t vmin1 = __riscv_vmv_v_x_i8m2(127, vl);
    vint8m2_t vmin2 = __riscv_vmv_v_x_i8m2(127, vl);
    vint8m2_t vsgn = __riscv_vmv_v_x_i8m2(0, vl);
    for (uint32_t k = 0; k < numBN; k++) {
      vint8m2_t vk = __riscv_vle8_v_i8m2(buf + (size_t)k * byteOff + i, vl);
      vint8m2_t vak = __riscv_vmax_vv_i8m2(vk, __riscv_vneg_v_i8m2(vk, vl), vl);
      vsgn = __riscv_vxor_vv_i8m2(vsgn, vk, vl);
      vuint8m2_t u1 = __riscv_vreinterpret_v_i8m2_u8m2(vmin1);
      vuint8m2_t u2 = __riscv_vreinterpret_v_i8m2_u8m2(vmin2);
      vuint8m2_t ua = __riscv_vreinterpret_v_i8m2_u8m2(vak);
      vuint8m2_t n1 = __riscv_vminu_vv_u8m2(u1, ua, vl);
      vuint8m2_t n2 = __riscv_vminu_vv_u8m2(u2, __riscv_vmaxu_vv_u8m2(u1, ua, vl), vl);
      vmin1 = __riscv_vreinterpret_v_u8m2_i8m2(n1);
      vmin2 = __riscv_vreinterpret_v_u8m2_i8m2(n2);
    }
    for (uint32_t k = 0; k < numBN; k++) {
      vint8m2_t vk = __riscv_vle8_v_i8m2(buf + (size_t)k * byteOff + i, vl);
      vint8m2_t vak = __riscv_vmax_vv_i8m2(vk, __riscv_vneg_v_i8m2(vk, vl), vl);
      vbool4_t eq = __riscv_vmseq_vv_i8m2_b4(vak, vmin1, vl);
      vint8m2_t mag = __riscv_vmerge_vvm_i8m2(vmin1, vmin2, eq, vl);
      vint8m2_t ox = __riscv_vxor_vv_i8m2(vsgn, vk, vl);
      vbool4_t neg = __riscv_vmslt_vx_i8m2_b4(ox, 0, vl);
      vint8m2_t out = __riscv_vmerge_vvm_i8m2(mag, __riscv_vneg_v_i8m2(mag, vl), neg, vl);
      __riscv_vse8_v_i8m2(res + (size_t)k * byteOff + i, out, vl);
    }
    i += (uint32_t)vl;
  }
}

static void cn_m4(int8_t *buf, int8_t *res, uint32_t numBN, uint32_t nEl, uint32_t byteOff)
{
  for (uint32_t i = 0; i < nEl;) {
    size_t vl = __riscv_vsetvl_e8m4(nEl - i);
    vint8m4_t vmin1 = __riscv_vmv_v_x_i8m4(127, vl);
    vint8m4_t vmin2 = __riscv_vmv_v_x_i8m4(127, vl);
    vint8m4_t vsgn = __riscv_vmv_v_x_i8m4(0, vl);
    for (uint32_t k = 0; k < numBN; k++) {
      vint8m4_t vk = __riscv_vle8_v_i8m4(buf + (size_t)k * byteOff + i, vl);
      vint8m4_t vak = __riscv_vmax_vv_i8m4(vk, __riscv_vneg_v_i8m4(vk, vl), vl);
      vsgn = __riscv_vxor_vv_i8m4(vsgn, vk, vl);
      vuint8m4_t u1 = __riscv_vreinterpret_v_i8m4_u8m4(vmin1);
      vuint8m4_t u2 = __riscv_vreinterpret_v_i8m4_u8m4(vmin2);
      vuint8m4_t ua = __riscv_vreinterpret_v_i8m4_u8m4(vak);
      vuint8m4_t n1 = __riscv_vminu_vv_u8m4(u1, ua, vl);
      vuint8m4_t n2 = __riscv_vminu_vv_u8m4(u2, __riscv_vmaxu_vv_u8m4(u1, ua, vl), vl);
      vmin1 = __riscv_vreinterpret_v_u8m4_i8m4(n1);
      vmin2 = __riscv_vreinterpret_v_u8m4_i8m4(n2);
    }
    for (uint32_t k = 0; k < numBN; k++) {
      vint8m4_t vk = __riscv_vle8_v_i8m4(buf + (size_t)k * byteOff + i, vl);
      vint8m4_t vak = __riscv_vmax_vv_i8m4(vk, __riscv_vneg_v_i8m4(vk, vl), vl);
      vbool2_t eq = __riscv_vmseq_vv_i8m4_b2(vak, vmin1, vl);
      vint8m4_t mag = __riscv_vmerge_vvm_i8m4(vmin1, vmin2, eq, vl);
      vint8m4_t ox = __riscv_vxor_vv_i8m4(vsgn, vk, vl);
      vbool2_t neg = __riscv_vmslt_vx_i8m4_b2(ox, 0, vl);
      vint8m4_t out = __riscv_vmerge_vvm_i8m4(mag, __riscv_vneg_v_i8m4(mag, vl), neg, vl);
      __riscv_vse8_v_i8m4(res + (size_t)k * byteOff + i, out, vl);
    }
    i += (uint32_t)vl;
  }
}

typedef void (*fn_t)(int8_t *, int8_t *, uint32_t, uint32_t, uint32_t);

static double bench(fn_t fn, int8_t *buf, int8_t *res, uint32_t d, uint32_t nEl, uint32_t off, int reps)
{
  for (int w = 0; w < 3; w++)
    fn(buf, res, d, nEl, off);
  double t0 = ns_now();
  for (int r = 0; r < reps; r++)
    fn(buf, res, d, nEl, off);
  return (ns_now() - t0) / (double)reps / 1000.0;
}

int main(void)
{
  uint32_t degrees[] = {3, 4, 6, 10, 19};
  uint32_t nEl = 16 * 384; /* one typical large plane chunk */
  uint32_t maxd = 19;
  size_t bytes = (size_t)maxd * OFF * 64; /* plenty */
  int8_t *buf = aligned_alloc(64, (size_t)maxd * OFF * 20);
  int8_t *res = aligned_alloc(64, (size_t)maxd * OFF * 20);
  int8_t *ref = aligned_alloc(64, (size_t)maxd * OFF * 20);
  for (size_t i = 0; i < (size_t)maxd * OFF * 20; i++)
    buf[i] = (int8_t)((i * 13) ^ 0x5a);

  printf("VLEN_e8m1=%zu e8m2=%zu e8m4=%zu\n",
         __riscv_vsetvlmax_e8m1(), __riscv_vsetvlmax_e8m2(), __riscv_vsetvlmax_e8m4());

  for (unsigned di = 0; di < sizeof(degrees) / sizeof(degrees[0]); di++) {
    uint32_t d = degrees[di];
    uint32_t nel = 8 * 384;
    uint32_t off = 8 * OFF;
    cn_m1(buf, ref, d, nel, off);
    cn_m2(buf, res, d, nel, off);
    int m2mis = memcmp(ref, res, (size_t)d * off);
    cn_m4(buf, res, d, nel, off);
    int m4mis = memcmp(ref, res, (size_t)d * off);
    double t1 = bench(cn_m1, buf, res, d, nel, off, 200);
    double t2 = bench(cn_m2, buf, res, d, nel, off, 200);
    double t4 = bench(cn_m4, buf, res, d, nel, off, 200);
    printf("deg=%u nel=%u  m1=%.2f m2=%.2f m4=%.2f us  mis m2=%d m4=%d\n",
           d, nel, t1, t2, t4, m2mis, m4mis);
  }
  return 0;
}

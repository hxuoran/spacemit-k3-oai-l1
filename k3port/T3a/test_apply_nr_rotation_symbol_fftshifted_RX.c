/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * 原 apply / rotate_cpx_vector / mult_cpx_vector 在 ref_slot_fep.c 里，用 rv64gc 编。
 * 公开函数的长度总是 12 的倍数；不是 4 的倍数的长度直接比两个核。
 * rotate 在移位 >=32 且 N 不是 4 的倍数时，原标量尾的 >> 是未定义行为，这种组合不测。
 * 不对齐指针只交给 RVV。已写，未在本机编译、未运行。
 */
#include "t3a_test_util.h"
#include "apply_nr_rotation_symbol_fftshifted_RX_rvv.h"

void k3_ref_rotate_cpx(const c16_t *x, c16_t alpha, c16_t *y, uint32_t N, uint16_t output_shift);
void k3_ref_mult_cpx(const c16_t *x1, const c16_t *x2, c16_t *y, uint32_t N, int output_shift);
void apply_nr_rotation_symbol_fftshifted_RX(const int symbols_per_slot,
                                            const int slots_per_subframe,
                                            const c16_t *shift_rot,
                                            c16_t *rxdataF,
                                            const c16_t *rot,
                                            const int nb_rb,
                                            const int slot,
                                            const int symbol);

static void *rot_mem(void **slot, size_t bytes, int skew_bytes)
{
  if (skew_bytes == 0) {
    void *p = t3a_alloc(bytes);
    *slot = p;
    return p;
  }
  uint8_t *raw = (uint8_t *)t3a_alloc(bytes + 128);
  *slot = raw;
  return raw + 64 + skew_bytes;
}

static int run_rotate_kernel(int id, uint32_t N, int shift, c16_t alpha, int pattern, uint32_t seed, int inplace, int skew)
{
  uint32_t cap = N + 4u;
  void *base[4] = {0, 0, 0, 0};
  c16_t *rx = (c16_t *)rot_mem(&base[0], (size_t)(cap ? cap : 1) * sizeof(c16_t), 0);
  c16_t *ry = inplace ? rx : (c16_t *)rot_mem(&base[1], (size_t)cap * sizeof(c16_t), 0);
  c16_t *gx = (c16_t *)rot_mem(&base[2], (size_t)(cap ? cap : 1) * sizeof(c16_t), skew);
  c16_t *gy = inplace ? gx : (c16_t *)rot_mem(&base[3], (size_t)cap * sizeof(c16_t), skew);
  int rc = 0;
  t3a_fill_c16(rx, N, pattern, seed);
  t3a_fill_c16(gx, N, pattern, seed);
  k3_ref_rotate_cpx(rx, alpha, ry, N, (uint16_t)shift);
  k3_rotate_cpx_rvv(gx, alpha, gy, N, (uint16_t)shift);
  if (t3a_cmp_i16("rot.y", id, (int16_t *)ry, (int16_t *)gy, cap * 2u))
    rc = 1;
  if (!rc && !inplace && t3a_cmp_i16("rot.x", id, (int16_t *)rx, (int16_t *)gx, cap * 2u))
    rc = 1;
  if (!rc && skew && (!t3a_prefix_ok(gx) || (!inplace && !t3a_prefix_ok(gy)))) {
    fprintf(stderr, "MISMATCH rot.prefix id=%d\n", id);
    rc = 1;
  }
  for (int i = 0; i < 4; i++)
    free(base[i]);
  return rc;
}

static int run_mult_kernel(int id, uint32_t N, int shift, int pattern, uint32_t seed, int inplace, int skew)
{
  uint32_t cap = N + 4u;
  void *base[6] = {0, 0, 0, 0, 0, 0};
  c16_t *rx1 = (c16_t *)rot_mem(&base[0], (size_t)(cap ? cap : 1) * sizeof(c16_t), 0);
  c16_t *rx2 = (c16_t *)rot_mem(&base[1], (size_t)(cap ? cap : 1) * sizeof(c16_t), 0);
  c16_t *ry = inplace ? rx1 : (c16_t *)rot_mem(&base[2], (size_t)cap * sizeof(c16_t), 0);
  c16_t *gx1 = (c16_t *)rot_mem(&base[3], (size_t)(cap ? cap : 1) * sizeof(c16_t), skew);
  c16_t *gx2 = (c16_t *)rot_mem(&base[4], (size_t)(cap ? cap : 1) * sizeof(c16_t), skew);
  c16_t *gy = inplace ? gx1 : (c16_t *)rot_mem(&base[5], (size_t)cap * sizeof(c16_t), skew);
  int rc = 0;
  t3a_fill_c16(rx1, N, pattern, seed);
  t3a_fill_c16(rx2, N, pattern, seed + 3u);
  t3a_fill_c16(gx1, N, pattern, seed);
  t3a_fill_c16(gx2, N, pattern, seed + 3u);
  if (inplace) {
    /* 原函数原地时 x1 就是 y。参照和 RVV 各自一份。 */
  }
  k3_ref_mult_cpx(rx1, rx2, ry, N, shift);
  k3_mult_cpx_rvv(gx1, gx2, gy, N, shift);
  if (t3a_cmp_i16("mul.y", id, (int16_t *)ry, (int16_t *)gy, cap * 2u))
    rc = 1;
  if (!rc && !inplace && t3a_cmp_i16("mul.x1", id, (int16_t *)rx1, (int16_t *)gx1, cap * 2u))
    rc = 1;
  if (!rc && t3a_cmp_i16("mul.x2", id, (int16_t *)rx2, (int16_t *)gx2, cap * 2u))
    rc = 1;
  if (!rc && skew && (!t3a_prefix_ok(gx1) || !t3a_prefix_ok(gx2) || (!inplace && !t3a_prefix_ok(gy)))) {
    fprintf(stderr, "MISMATCH mul.prefix id=%d\n", id);
    rc = 1;
  }
  for (int i = 0; i < 6; i++)
    free(base[i]);
  return rc;
}

static int run_apply(int id, int nb_rb, int slot, int symbol, c16_t at, int pattern, uint32_t seed)
{
  const int symbols_per_slot = 14;
  const int slots_per_subframe = 2;
  uint32_t n = (uint32_t)nb_rb * 12u;
  uint32_t cap = n + 4u;
  int index = (slot % slots_per_subframe) * symbols_per_slot + symbol;
  void *base[6] = {0, 0, 0, 0, 0, 0};
  c16_t *rot = (c16_t *)rot_mem(&base[0], 32 * sizeof(c16_t), 0);
  c16_t *rot_keep = (c16_t *)rot_mem(&base[1], 32 * sizeof(c16_t), 0);
  c16_t *shift = (c16_t *)rot_mem(&base[2], (size_t)(cap ? cap : 1) * sizeof(c16_t), 0);
  c16_t *shift_keep = (c16_t *)rot_mem(&base[3], (size_t)(cap ? cap : 1) * sizeof(c16_t), 0);
  c16_t *ref = (c16_t *)rot_mem(&base[4], (size_t)(cap ? cap : 1) * sizeof(c16_t), 0);
  c16_t *got = (c16_t *)rot_mem(&base[5], (size_t)(cap ? cap : 1) * sizeof(c16_t), 0);
  int rc = 0;
  if (index < 0 || index >= 32) {
    fprintf(stderr, "MISMATCH apply id=%d index %d\n", id, index);
    rc = 1;
    goto out;
  }
  t3a_fill_c16(rot, 32, pattern, seed);
  rot[index] = at;
  /* 和“只看 symbol、不看 slot”区分开。两边公式若不一致，这里会对不上。 */
  if (index != symbol)
    rot[symbol] = (c16_t){.r = 1, .i = 2};
  t3a_fill_c16(shift, n, pattern == 3 ? 4 : pattern, seed + 9u);
  if (n > 3)
    shift[3].i = -32768;
  t3a_fill_c16(ref, n, pattern, seed + 11u);
  memcpy(got, ref, (size_t)n * sizeof(c16_t));
  memcpy(rot_keep, rot, 32 * sizeof(c16_t));
  memcpy(shift_keep, shift, (size_t)(n ? n : 1) * sizeof(c16_t));
  apply_nr_rotation_symbol_fftshifted_RX(symbols_per_slot, slots_per_subframe, shift, ref, rot, nb_rb, slot, symbol);
  apply_nr_rotation_symbol_fftshifted_RX_rvv(symbols_per_slot, slots_per_subframe, shift, got, rot, nb_rb, slot, symbol);
  if (t3a_cmp_i16("apply.rx", id, (int16_t *)ref, (int16_t *)got, cap * 2u) ||
      t3a_cmp_i16("apply.rot", id, (int16_t *)rot_keep, (int16_t *)rot, 32 * 2u) ||
      t3a_cmp_i16("apply.shift", id, (int16_t *)shift_keep, (int16_t *)shift, cap * 2u))
    rc = 1;
out:
  for (int i = 0; i < 6; i++)
    free(base[i]);
  return rc;
}

__attribute__((noinline)) static void time_ref_apply(const c16_t *shift, c16_t *rx, const c16_t *rot, int nb_rb)
{
  apply_nr_rotation_symbol_fftshifted_RX(14, 1, shift, rx, rot, nb_rb, 0, 0);
  __asm__ __volatile__("" ::: "memory");
}

__attribute__((noinline)) static void time_rvv_apply(const c16_t *shift, c16_t *rx, const c16_t *rot, int nb_rb)
{
  apply_nr_rotation_symbol_fftshifted_RX_rvv(14, 1, shift, rx, rot, nb_rb, 0, 0);
  __asm__ __volatile__("" ::: "memory");
}

int main(void)
{
  static const uint32_t ns[] = {0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17};
  static const int shifts[] = {0, 15, 31};
  c16_t alphas[] = {{23170, -23170}, {-32768, 1}, {1, -32768}, {32767, 32767}, {-32768, -32768}};
  int rc = 0;
  int ncase = 0;
  for (unsigned ni = 0; ni < sizeof(ns) / sizeof(ns[0]); ni++) {
    for (unsigned si = 0; si < sizeof(shifts) / sizeof(shifts[0]); si++) {
      for (unsigned ai = 0; ai < sizeof(alphas) / sizeof(alphas[0]); ai++) {
        int id = (int)(ni * 100u + si * 10u + ai);
        ncase++;
        if (run_rotate_kernel(id, ns[ni], shifts[si], alphas[ai], (int)(ai % 5u), 0xB100u + id, ni & 1u, 0))
          rc = 1;
      }
    }
  }
  /* 移位 32 只在没有标量尾时和原 SSE 的符号填充比。 */
  ncase += 2;
  if (run_rotate_kernel(900, 8, 32, (c16_t){-32768, -32768}, 3, 0xB200u, 0, 0) ||
      run_rotate_kernel(901, 16, 32, (c16_t){32767, -32768}, 2, 0xB201u, 1, 0))
    rc = 1;
  for (unsigned ni = 0; ni < sizeof(ns) / sizeof(ns[0]); ni++) {
    for (int shift = 0; shift <= 32; shift = shift == 0 ? 15 : shift == 15 ? 31 : shift == 31 ? 32 : 99) {
      ncase++;
      if (run_mult_kernel(1000 + (int)ni * 10 + shift, ns[ni], shift, ni & 1 ? 3 : 0, 0xC300u + ni, ni & 1u, 0))
        rc = 1;
    }
  }
  ncase += 4;
  if (run_rotate_kernel(1100, 5, 15, (c16_t){100, -32768}, 3, 0xD1u, 0, 4) ||
      run_rotate_kernel(1101, 17, 15, (c16_t){-32768, -32768}, 9, 0xD2u, 1, 2) ||
      run_mult_kernel(1102, 5, 15, 3, 0xD3u, 0, 4) || run_mult_kernel(1103, 17, 32, 4, 0xD4u, 1, 2))
    rc = 1;

  {
    static const int rbs[] = {0, 1, 2, 3, 8, 9, 106, 273};
    c16_t marks[] = {{32767, 0}, {-32768, 123}, {0, -32768}, {-32768, -32768}};
    for (unsigned i = 0; i < sizeof(rbs) / sizeof(rbs[0]); i++) {
      ncase++;
      if (run_apply(1200 + (int)i, rbs[i], 3, 5, marks[i % 4u], (int)(i % 5u), 0xE400u + i))
        rc = 1;
    }
    ncase++;
    if (run_apply(1210, 106, 0, 0, (c16_t){-32768, 1}, 0, 0xE410u))
      rc = 1;
  }

  printf("apply_nr_rotation_symbol_fftshifted_RX cases=%d result=%s\n", ncase, rc ? "fail" : "ok");
  if (!rc) {
    const int nb_rb = 106;
    uint32_t n = (uint32_t)nb_rb * 12u;
    c16_t *rot = (c16_t *)t3a_alloc(32 * sizeof(c16_t));
    c16_t *shift = (c16_t *)t3a_alloc((size_t)n * sizeof(c16_t));
    c16_t *rx_ref = (c16_t *)t3a_alloc((size_t)n * sizeof(c16_t));
    c16_t *rx_rvv = (c16_t *)t3a_alloc((size_t)n * sizeof(c16_t));
    uint64_t ref_ns = 0;
    uint64_t rvv_ns = 0;
    t3a_fill_c16(rot, 32, 0, 0xF1u);
    t3a_fill_c16(shift, n, 0, 0xF2u);
    t3a_fill_c16(rx_ref, n, 0, 0xF3u);
    memcpy(rx_rvv, rx_ref, (size_t)n * sizeof(c16_t));
    T3A_TIME_NS(ref_ns, time_ref_apply(shift, rx_ref, rot, nb_rb));
    T3A_TIME_NS(rvv_ns, time_rvv_apply(shift, rx_rvv, rot, nb_rb));
    t3a_consume(rx_ref, (size_t)n * sizeof(c16_t));
    t3a_consume(rx_rvv, (size_t)n * sizeof(c16_t));
    t3a_report_time("apply_nr_rotation_symbol_fftshifted_RX", "nb_rb=106,N=1272,shift=15,inplace", ref_ns, rvv_ns);
    free(rot);
    free(shift);
    free(rx_ref);
    free(rx_rvv);
  }
  fflush(stdout);
  return rc ? 1 : 0;
}

/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * apply_nr_rotation_symbol_fftshifted_RX 的 RVV 版，以及它调用的两个核。
 * k3 不是 x86，rotate_cpx_vector 的 AVX2/AVX512 被宏关掉，走 SSE 128 位
 * （4 个复数一组）加 c16mulShiftSat 标量尾。mult_cpx_vector 只有 4 个一组，没有尾。
 * 公开函数的长度是 nb_rb*12，总能被 4 整除，尾部在这个入口上不会跑到；
 * 两个核仍按原分割实现，自测用不是 4 的倍数的长度直接比核。
 *
 * 两趟不要并成一趟。第一趟是每个符号一个常数（先把虚部取负），第二趟是逐点
 * 时移表。中间的饱和会改变后一趟的输入。
 * 已写，未在本机编译。
 */
#ifndef APPLY_NR_ROTATION_SYMBOL_FFTSHIFTED_RX_RVV_H
#define APPLY_NR_ROTATION_SYMBOL_FFTSHIFTED_RX_RVV_H

#include <stdint.h>
#include "platform_types.h"
#include "k3_q15_rvv.h"

#ifndef NR_NB_SC_PER_RB
#define NR_NB_SC_PER_RB 12
#endif

/* tools_defs.h 的 c16mulShiftSat。shift 在 0..31 时与原表达式相同。
 * shift>=32 时原式的 >> 是未定义行为，公开函数传的是 15，自测不在有尾部的长度上用 >=32。 */
static inline c16_t k3_c16mulShiftSat(const c16_t a, const c16_t b, const int shift)
{
  int32_t r = ((int32_t)a.r * b.r - (int32_t)a.i * b.i) >> shift;
  int32_t im = ((int32_t)a.r * b.i + (int32_t)a.i * b.r) >> shift;
  return (c16_t){.r = (int16_t)(r > INT16_MAX ? INT16_MAX : r < INT16_MIN ? INT16_MIN : r),
                 .i = (int16_t)(im > INT16_MAX ? INT16_MAX : im < INT16_MIN ? INT16_MIN : im)};
}

static inline void k3_rotate_cpx_rvv(const c16_t *x, const c16_t alpha, c16_t *y, uint32_t N, uint16_t output_shift)
{
  const uint32_t nvec = N & ~3u;
  const uint32_t sh = output_shift;
  for (uint32_t i = 0; i < nvec;) {
    size_t vl = __riscv_vsetvl_e16m2((size_t)nvec - i);
    vint16m2_t xr, xi, yr, yi;
    k3_load_c16_m2(x + i, vl, &xr, &xi);
    /* 取负的是 alpha.i，不是数据的虚部。alpha 放在 z1。 */
    k3_cpx_mul_m2(__riscv_vmv_v_x_i16m2(alpha.r, vl),
                  __riscv_vmv_v_x_i16m2(alpha.i, vl),
                  xr,
                  xi,
                  sh,
                  vl,
                  &yr,
                  &yi);
    k3_store_c16_m2(y + i, yr, yi, vl);
    i += (uint32_t)vl;
  }
  for (uint32_t i = nvec; i < N; i++)
    y[i] = k3_c16mulShiftSat(x[i], alpha, (int)output_shift);
}

static inline void k3_mult_cpx_rvv(const c16_t *x1, const c16_t *x2, c16_t *y, uint32_t N, int output_shift)
{
  const uint32_t nvec = N & ~3u;
  /* 负数移位在原 oai_mm_cpx_mult 的 SIMDe 路径上是未定义行为。公开函数传 15。 */
  const uint32_t sh = output_shift < 0 ? 0u : (uint32_t)output_shift;
  for (uint32_t i = 0; i < nvec;) {
    size_t vl = __riscv_vsetvl_e16m2((size_t)nvec - i);
    vint16m2_t ar, ai, br, bi, yr, yi;
    k3_load_c16_m2(x1 + i, vl, &ar, &ai);
    k3_load_c16_m2(x2 + i, vl, &br, &bi);
    /* oai_mm_cpx_mult(x1, x2)：取负的是 x1 的虚部。 */
    k3_cpx_mul_m2(ar, ai, br, bi, sh, vl, &yr, &yi);
    k3_store_c16_m2(y + i, yr, yi, vl);
    i += (uint32_t)vl;
  }
}

static inline void apply_nr_rotation_symbol_fftshifted_RX_rvv(const int symbols_per_slot,
                                                             const int slots_per_subframe,
                                                             const c16_t *shift_rot,
                                                             c16_t *rxdataF,
                                                             const c16_t *rot,
                                                             const int nb_rb,
                                                             const int slot,
                                                             const int symbol)
{
  const int symb_offset = (slot % slots_per_subframe) * symbols_per_slot;
  c16_t rot2 = rot[symbol + symb_offset];
  rot2.i = -rot2.i;
  const uint32_t n = (uint32_t)(nb_rb * NR_NB_SC_PER_RB);
  k3_rotate_cpx_rvv(rxdataF, rot2, rxdataF, n, 15);
  k3_mult_cpx_rvv(rxdataF, shift_rot, rxdataF, n, 15);
}

#endif /* APPLY_NR_ROTATION_SYMBOL_FFTSHIFTED_RX_RVV_H */

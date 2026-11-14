/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * nr_16qam_llr 的 RVV 版。k3 上 USE_128BIT 没定义，原函数先按 8 个 RE 走 AVX，
 * 再按 4 个走 SSE，最后 0..3 个走 saturating_sub。AVX 和 SSE 的算术相同
 * （protected_abs + psubs），所以这里把 nb_re & ~3 合成一段，尾部仍用标量。
 * 尾部不能并进向量：标量 abs(-32768)=32768，并且夹到 [-32767, 32767]；
 * SIMD 的 protected_abs(-32768)=32767，psubs 可以给出 -32768。
 * 每个 RE 输出 4 个 int16：y.r, y.i, mag.r-|y.r|, mag.i-|y.i|。
 * 已写，未在本机编译。
 */
#ifndef NR_16QAM_LLR_RVV_H
#define NR_16QAM_LLR_RVV_H

#include <stdint.h>
#include <stdlib.h>
#include "platform_types.h"
#include "k3_q15_rvv.h"

/* 与 nr_compute_llr.c 里的 saturating_sub 同一表达式。夹到 ±32767，不是 ±32768。 */
static inline c16_t k3_saturating_sub(c16_t a, c16_t b)
{
  int32_t r = (int32_t)a.r - abs((int)b.r);
  int32_t i = (int32_t)a.i - abs((int)b.i);
  if (r > 32767)
    r = 32767;
  if (i > 32767)
    i = 32767;
  if (r < -32767)
    r = -32767;
  if (i < -32767)
    i = -32767;
  return (c16_t){.r = (int16_t)r, .i = (int16_t)i};
}

static inline void nr_16qam_llr_rvv(const c16_t *rxdataF_comp, const c16_t *ch_mag_in, int16_t *llr, uint32_t nb_re)
{
  const uint32_t nsimd = nb_re & ~3u;
  for (uint32_t i = 0; i < nsimd;) {
    size_t vl = __riscv_vsetvl_e16m1((size_t)nsimd - i);
    vint16m1_t yr, yi, mr, mi;
    k3_load_c16_m1(rxdataF_comp + i, vl, &yr, &yi);
    k3_load_c16_m1(ch_mag_in + i, vl, &mr, &mi);
    vint16m1_t br = __riscv_vssub_vv_i16m1(mr, k3_protected_abs_m1(yr, vl), vl);
    vint16m1_t bi = __riscv_vssub_vv_i16m1(mi, k3_protected_abs_m1(yi, vl), vl);
    __riscv_vsseg4e16_v_i16m1x4(llr + (size_t)i * 4, __riscv_vcreate_v_i16m1x4(yr, yi, br, bi), vl);
    i += (uint32_t)vl;
  }
  for (uint32_t i = nsimd; i < nb_re; i++) {
    c16_t tmp = rxdataF_comp[i];
    c16_t *out = (c16_t *)(llr + (size_t)i * 4);
    out[0] = tmp;
    out[1] = k3_saturating_sub(ch_mag_in[i], tmp);
  }
}

#endif /* NR_16QAM_LLR_RVV_H */

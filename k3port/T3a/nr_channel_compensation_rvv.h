/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * nr_channel_compensation 的 RVV 版。签名与原函数一致，名字加 _rvv。
 * 对齐的是 k3 上实际编进去的 AVX2 路径（USE_128BIT 只在 aarch64 打开）：
 * 每次 8 个复数，buffer_length>>3 组，余数不写。
 * 幅度来自原始信道的 re*re+im*im，不乘 cpe。cpe 那一次复数乘的移位固定是 15。
 * 第 0 根接收天线直接存；后面的天线 rxComp 和幅度回绕加，rho 饱和加。
 * 已写，未在本机编译。
 */
#ifndef NR_CHANNEL_COMPENSATION_RVV_H
#define NR_CHANNEL_COMPENSATION_RVV_H

#include <stdint.h>
#include "platform_types.h"
#include "k3_q15_rvv.h"

/* impl_defs_top.h，上游 dfb296a。这里写死数值，避免这个头把 utils/LOG 拉进来。
 * 自测把本头和原 .c 放在同一个程序里比，数值若和宏不一致，板上会报出来。 */
enum {
  K3_QAM16_N1 = 20724,
  K3_QAM64_N1 = 20225,
  K3_QAM64_N2 = 10112,
  K3_QAM256_N1 = 20106,
  K3_QAM256_N2 = 10053,
  K3_QAM256_N3 = 5026
};

static inline void k3_acc_dup_m2(c16_t *dst, vint16m2_t mag, int16_t q, int acc, size_t vl)
{
  vint16m2_t a = k3_mulhrs_vx_m2(mag, q, vl);
  vint16m2_t r;
  vint16m2_t i;
  if (acc) {
    vint16m2_t pr;
    vint16m2_t pi;
    k3_load_c16_m2(dst, vl, &pr, &pi);
    r = __riscv_vadd_vv_i16m2(pr, a, vl);
    i = __riscv_vadd_vv_i16m2(pi, a, vl);
  } else {
    r = a;
    i = a;
  }
  k3_store_c16_m2(dst, r, i, vl);
}

static inline void k3_comp_one_antenna(uint32_t n,
                                      int acc,
                                      int mod_order,
                                      uint32_t output_shift,
                                      c16_t cpe,
                                      int16_t qa,
                                      int16_t qb,
                                      int16_t qc,
                                      const c16_t *rx,
                                      const c16_t *ch,
                                      c16_t *comp,
                                      c16_t *maga,
                                      c16_t *magb,
                                      c16_t *magc)
{
  for (uint32_t i = 0; i < n;) {
    size_t vl = __riscv_vsetvl_e16m2((size_t)n - i);
    vint16m2_t chr, chi, rxr, rxi, cr, ci, orr, oi;
    k3_load_c16_m2(ch + i, vl, &chr, &chi);
    k3_load_c16_m2(rx + i, vl, &rxr, &rxi);
    k3_cpx_mul_m2(chr,
                  chi,
                  __riscv_vmv_v_x_i16m2(cpe.r, vl),
                  __riscv_vmv_v_x_i16m2(cpe.i, vl),
                  15,
                  vl,
                  &cr,
                  &ci);
    k3_cpx_conj_mul_m2(cr, ci, rxr, rxi, output_shift, vl, &orr, &oi);
    if (acc) {
      vint16m2_t pr, pi;
      k3_load_c16_m2(comp + i, vl, &pr, &pi);
      orr = __riscv_vadd_vv_i16m2(pr, orr, vl);
      oi = __riscv_vadd_vv_i16m2(pi, oi, vl);
    }
    k3_store_c16_m2(comp + i, orr, oi, vl);

    if (mod_order > 2) {
      /* smadd(ch, ch)：re*re+im*im。packs 再 unpacklo 之后，每个复数的两路都是这个幅度。 */
      vint16m2_t mag = k3_sra_sat_m2(k3_madd_m2(chr, chi, chr, chi, vl), output_shift, vl);
      k3_acc_dup_m2(maga + i, mag, qa, acc, vl);
      if (mod_order > 4)
        k3_acc_dup_m2(magb + i, mag, qb, acc, vl);
      if (mod_order > 6)
        k3_acc_dup_m2(magc + i, mag, qc, acc, vl);
    }
    i += (uint32_t)vl;
  }
}

static inline void nr_channel_compensation_rvv(uint32_t buffer_length,
                                              uint32_t pdsch_buf_size_max,
                                              int nb_rx_ant,
                                              int nb_layers,
                                              c16_t rxFext[nb_rx_ant][buffer_length],
                                              c16_t chFext[nb_layers][nb_rx_ant][buffer_length],
                                              c16_t ch_maga[nb_layers][pdsch_buf_size_max],
                                              c16_t ch_magb[nb_layers][pdsch_buf_size_max],
                                              c16_t ch_magc[nb_layers][pdsch_buf_size_max],
                                              c16_t **rxComp,
                                              c16_t (*rho)[nb_layers][pdsch_buf_size_max],
                                              c16_t cpe,
                                              int mod_order,
                                              uint32_t symbol,
                                              uint32_t output_shift)
{
  /* 原函数在 nb_rx_ant<1 且 nb_layers>=1 时会无条件取天线 0。合法调用 nb_rx_ant>=1。
   * 这里直接返回，避免把非法调用编成越界读。NOTES 里记了这条差异。 */
  const uint32_t n = buffer_length & ~7u;
  int16_t qa = 0;
  int16_t qb = 0;
  int16_t qc = 0;
  (void)pdsch_buf_size_max;
  if (nb_rx_ant < 1)
    return;
  if (mod_order == 4) {
    qa = (int16_t)K3_QAM16_N1;
  } else if (mod_order == 6) {
    qa = (int16_t)K3_QAM64_N1;
    qb = (int16_t)K3_QAM64_N2;
  } else if (mod_order == 8) {
    qa = (int16_t)K3_QAM256_N1;
    qb = (int16_t)K3_QAM256_N2;
    qc = (int16_t)K3_QAM256_N3;
  }

  for (int aatx = 0; aatx < nb_layers; aatx++) {
    /* symbol 与 buffer_length 都是 uint32，乘积按 uint32 回绕，和原式 rxComp[aatx][symbol * buffer_length] 一致。 */
    c16_t *comp = rxComp[aatx] + (symbol * buffer_length);
    for (int aarx = 0; aarx < nb_rx_ant; aarx++) {
      const int acc = aarx > 0;
      const c16_t *ch = chFext[aatx][aarx];
      k3_comp_one_antenna(n,
                          acc,
                          mod_order,
                          output_shift,
                          cpe,
                          qa,
                          qb,
                          qc,
                          rxFext[aarx],
                          ch,
                          comp,
                          ch_maga[aatx],
                          ch_magb[aatx],
                          ch_magc[aatx]);
      if (!rho)
        continue;
      for (int atx = 0; atx < nb_layers; atx++) {
        const c16_t *ch2 = chFext[atx][aarx];
        c16_t *rd = &rho[aatx][atx][0];
        for (uint32_t i = 0; i < n;) {
          size_t vl = __riscv_vsetvl_e16m2((size_t)n - i);
          vint16m2_t ar, ai, br, bi, rr, ri;
          k3_load_c16_m2(ch + i, vl, &ar, &ai);
          k3_load_c16_m2(ch2 + i, vl, &br, &bi);
          k3_cpx_conj_mul_m2(ar, ai, br, bi, output_shift, vl, &rr, &ri);
          if (acc) {
            vint16m2_t pr, pi;
            k3_load_c16_m2(rd + i, vl, &pr, &pi);
            rr = __riscv_vsadd_vv_i16m2(pr, rr, vl);
            ri = __riscv_vsadd_vv_i16m2(pi, ri, vl);
          }
          k3_store_c16_m2(rd + i, rr, ri, vl);
          i += (uint32_t)vl;
        }
      }
    }
  }
}

#endif /* NR_CHANNEL_COMPENSATION_RVV_H */

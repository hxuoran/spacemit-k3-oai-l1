/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * Q15 复数核，语义对齐 k3 上实际编译到的 x86 指令（SIMDe 降成标量的那份）。
 * 已写，未在本机编译。可变向量长度：调用方传入的 vl 来自 vsetvl，不假设 256 或 1024。
 *
 * 对应关系（细节和不确定项在 NOTES.md）：
 *   PMADDWD     vwmul + vadd          低 32 位回绕。(-32768)*(-32768) 相加会绕到 0x80000000。
 *   PSRAD/PSRA  vsra                  计数 >31 时先收成 31，得到符号填充。RVV 自身只看低 5 位，
 *                                     计数 32 会被它当成 0，不能直接交给 vsra。
 *   PACKSSDW    vsra 之后 vnclip 移 0 位   饱和到 int16。移 0 位时 vxrm 不参与舍入。
 *   PMULHRSW    vwmul + 0x4000 + vnsra 15  截断窄化，不是饱和窄化。
 *                                     (-32768)*(-32768) 得到 32768，截成 int16 是 -32768。
 *   PSIGNW      vneg                  (-32768) 取负仍是 -32768。
 *   PADDD/PADDW vadd                  回绕。
 *   PADDSW      vsadd                 饱和。
 *   PSUBSW      vssub                 饱和。
 */
#ifndef K3_Q15_RVV_H
#define K3_Q15_RVV_H

#include <stddef.h>
#include <stdint.h>
#include "platform_types.h"

#ifndef __riscv_v
#error "k3_q15_rvv.h 需要带 V 扩展的 -march（rv64gcv...）"
#endif
#include <riscv_vector.h>

static inline size_t k3_shift_count(uint32_t shift)
{
  /* VPSRAD/PSRA：count > 31 时结果为符号位，不是把计数掩成 5 位。 */
  return shift > 31u ? (size_t)31 : (size_t)shift;
}

static inline vint16m2_t k3_neg16_m2(vint16m2_t a, size_t vl)
{
  return __riscv_vneg_v_i16m2(a, vl);
}

static inline vint16m1_t k3_neg16_m1(vint16m1_t a, size_t vl)
{
  return __riscv_vneg_v_i16m1(a, vl);
}

/* 两个相邻 int16 乘积相加，低 32 位回绕。不要写成 C 的有符号加法。 */
static inline vint32m4_t k3_madd_m2(vint16m2_t a0, vint16m2_t a1, vint16m2_t b0, vint16m2_t b1, size_t vl)
{
  vint32m4_t p0 = __riscv_vwmul_vv_i32m4(a0, b0, vl);
  vint32m4_t p1 = __riscv_vwmul_vv_i32m4(a1, b1, vl);
  return __riscv_vadd_vv_i32m4(p0, p1, vl);
}

/* 算术右移，再饱和到 int16。与 srai + packs_epi32 同序。移 0 位的 vnclip 不舍入。 */
static inline vint16m2_t k3_sra_sat_m2(vint32m4_t v, uint32_t shift, size_t vl)
{
  vint32m4_t shifted = __riscv_vsra_vx_i32m4(v, k3_shift_count(shift), vl);
  return __riscv_vnclip_wx_i16m2(shifted, 0, __RISCV_VXRM_RNU, vl);
}

/* PMULHRSW：(int32)a*b + 0x4000，算术右移 15，截断成 int16。 */
static inline vint16m2_t k3_mulhrs_vx_m2(vint16m2_t a, int16_t b, size_t vl)
{
  vint32m4_t p = __riscv_vwmul_vx_i32m4(a, b, vl);
  p = __riscv_vadd_vx_i32m4(p, (int32_t)0x4000, vl);
  return __riscv_vnsra_wx_i16m2(p, 15, vl);
}

/*
 * z1 * z2。取负落在 z1 的虚部上。
 * rotate 的 SSE 体是 z1=标量 alpha、z2=数据；mult / oai_mm_cpx_mult 是 z1=x1、z2=x2。
 * 两侧乘积在 int32 里交换律成立，回绕也只取决于相加的那两个乘积，所以广播标量放在 z1 与
 * “数据在前、系数在后”是同一条指令，只要被取负的那个操作数不变。
 */
static inline void k3_cpx_mul_m2(vint16m2_t z1r,
                                vint16m2_t z1i,
                                vint16m2_t z2r,
                                vint16m2_t z2i,
                                uint32_t shift,
                                size_t vl,
                                vint16m2_t *outr,
                                vint16m2_t *outi)
{
  vint16m2_t nz1i = k3_neg16_m2(z1i, vl);
  *outr = k3_sra_sat_m2(k3_madd_m2(z1r, nz1i, z2r, z2i, vl), shift, vl);
  *outi = k3_sra_sat_m2(k3_madd_m2(z1i, z1r, z2r, z2i, vl), shift, vl);
}

/* conj(z1)*z2。实部是 z1.r*z2.r + z1.i*z2.i，不是先把虚部取负再乘。 */
static inline void k3_cpx_conj_mul_m2(vint16m2_t z1r,
                                     vint16m2_t z1i,
                                     vint16m2_t z2r,
                                     vint16m2_t z2i,
                                     uint32_t shift,
                                     size_t vl,
                                     vint16m2_t *outr,
                                     vint16m2_t *outi)
{
  vint16m2_t nz1i = k3_neg16_m2(z1i, vl);
  *outr = k3_sra_sat_m2(k3_madd_m2(z1r, z1i, z2r, z2i, vl), shift, vl);
  *outi = k3_sra_sat_m2(k3_madd_m2(nz1i, z1r, z2r, z2i, vl), shift, vl);
}

static inline void k3_load_c16_m2(const c16_t *p, size_t vl, vint16m2_t *r, vint16m2_t *i)
{
  vint16m2x2_t t = __riscv_vlseg2e16_v_i16m2x2((const int16_t *)p, vl);
  *r = __riscv_vget_v_i16m2x2_i16m2(t, 0);
  *i = __riscv_vget_v_i16m2x2_i16m2(t, 1);
}

static inline void k3_store_c16_m2(c16_t *p, vint16m2_t r, vint16m2_t i, size_t vl)
{
  __riscv_vsseg2e16_v_i16m2x2((int16_t *)p, __riscv_vcreate_v_i16m2x2(r, i), vl);
}

static inline void k3_load_c16_m1(const c16_t *p, size_t vl, vint16m1_t *r, vint16m1_t *i)
{
  vint16m1x2_t t = __riscv_vlseg2e16_v_i16m1x2((const int16_t *)p, vl);
  *r = __riscv_vget_v_i16m1x2_i16m1(t, 0);
  *i = __riscv_vget_v_i16m1x2_i16m1(t, 1);
}

/*
 * protected_abs128/256：先饱和减 1、饱和加 1，把 -32768 收成 -32767，再取绝对值。
 * 经过这一步之后不会再出现 -32768，vmax(t, -t) 与 PABSW 一致。
 * 不能对原始 -32768 做 vmax(x, vneg(x))：vneg(-32768) 仍是 -32768，结果是 -32768，
 * 而 protected_abs(-32768) 是 32767。
 */
static inline vint16m1_t k3_protected_abs_m1(vint16m1_t in, size_t vl)
{
  vint16m1_t t = __riscv_vssub_vx_i16m1(in, 1, vl);
  t = __riscv_vsadd_vx_i16m1(t, 1, vl);
  return __riscv_vmax_vv_i16m1(t, k3_neg16_m1(t, vl), vl);
}

#endif /* K3_Q15_RVV_H */

/*
 * 本文件是 libk3rt 里唯一允许出现向量指令的翻译单元。
 * 必须用 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc 编译。
 * 作者机器：HXTJThinkPad，2026-11-14。
 *
 * 每个会执行向量指令的函数，第一条语句是 k3rt_note_vector_used()。
 * 那个函数在 k3rt.c 里，只写线程局部变量，自己不是向量指令。
 * enter_a100 / enter_x100 只在绑核并且核对过当前 CPU 之后才调用 k3rt_rvv_vlenb。
 */
#define _GNU_SOURCE
#include "k3rt.h"

#include <riscv_vector.h>

#if !defined(__riscv_v)
#error "k3rt_rvv.c must be compiled with a -march that includes V"
#endif

size_t k3rt_rvv_vlenb(void) {
  unsigned long vlenb = 0;
  k3rt_note_vector_used();
  __asm__ volatile("csrr %0, vlenb" : "=r"(vlenb));
  return (size_t)vlenb;
}

size_t k3rt_rvv_vsetvl_e8m1(size_t n) {
  size_t vl;
  k3rt_note_vector_used();
  vl = __riscv_vsetvl_e8m1(n);
  __asm__ volatile("" ::"r"(vl) : "memory");
  return vl;
}

#ifdef K3RT_TEST_HOOKS
/* 图样装在 v8 / v9。长度用当时的 vlenb，不写死 32 或 128。
 * 这两个函数会置向量记账。实验线程随后用 k3rt_test_raw_enter_a100 绕过它。
 * 不碰 /dev/tcm。
 */
enum { K3RT_VPAT = 128 };

static __thread unsigned char tls_p8[K3RT_VPAT];
static __thread unsigned char tls_p9[K3RT_VPAT];
static __thread size_t tls_pn;

__attribute__((optimize("no-tree-vectorize")))
static void pat_fill(unsigned char *p8, unsigned char *p9, size_t n) {
  size_t i;
  for (i = 0; i < n; i++) {
    p8[i] = (unsigned char)(0xA0u + (i & 15u));
    p9[i] = (unsigned char)(0x50u + (i & 15u));
  }
}

__attribute__((noinline, optimize("no-tree-vectorize")))
static int vreg_load(const unsigned char *p8, const unsigned char *p9, size_t n) {
  unsigned long vl = 0;
  __asm__ volatile("vsetvli %0, %1, e8, m1, tu, mu\n\t"
                   "vle8.v v8, (%2)\n\t"
                   "vle8.v v9, (%3)"
                   : "=&r"(vl)
                   : "r"(n), "r"(p8), "r"(p9)
                   : "memory", "v8", "v9");
  return vl == n ? 0 : -1;
}

__attribute__((noinline, optimize("no-tree-vectorize")))
static int vreg_store(unsigned char *p8, unsigned char *p9, size_t n) {
  unsigned long vl = 0;
  __asm__ volatile("vsetvli %0, %1, e8, m1, tu, mu\n\t"
                   "vse8.v v8, (%2)\n\t"
                   "vse8.v v9, (%3)"
                   : "=&r"(vl)
                   : "r"(n), "r"(p8), "r"(p9)
                   : "memory", "v8", "v9");
  return vl == n ? 0 : -1;
}

int k3rt_test_vreg_fill(size_t *vlenb_out, int *readback_ok) {
  size_t vb;
  unsigned char g8[K3RT_VPAT];
  unsigned char g9[K3RT_VPAT];
  size_t i;
  int ok;
  k3rt_note_vector_used();
  vb = k3rt_rvv_vlenb();
  if (vlenb_out)
    *vlenb_out = vb;
  if (readback_ok)
    *readback_ok = 0;
  if (vb == 0 || vb > (size_t)K3RT_VPAT)
    return -1;
  pat_fill(tls_p8, tls_p9, vb);
  tls_pn = vb;
  if (vreg_load(tls_p8, tls_p9, vb) != 0)
    return -1;
  if (vreg_store(g8, g9, vb) != 0)
    return -1;
  ok = 1;
  for (i = 0; i < vb; i++) {
    if (g8[i] != tls_p8[i] || g9[i] != tls_p9[i])
      ok = 0;
  }
  if (readback_ok)
    *readback_ok = ok;
  return 0;
}

int k3rt_test_vreg_check(size_t before, size_t *vlenb_out, int *prefix_match,
                         int *extra_zero, unsigned char *got8, unsigned char *got9) {
  size_t vb;
  unsigned char g8[K3RT_VPAT];
  unsigned char g9[K3RT_VPAT];
  size_t nstore;
  size_t i;
  size_t k;
  int prefix;
  int extra;
  k3rt_note_vector_used();
  vb = k3rt_rvv_vlenb();
  if (vlenb_out)
    *vlenb_out = vb;
  if (prefix_match)
    *prefix_match = 0;
  if (extra_zero)
    *extra_zero = -1;
  if (vb == 0 || tls_pn == 0)
    return -1;
  nstore = vb < (size_t)K3RT_VPAT ? vb : (size_t)K3RT_VPAT;
  if (vreg_store(g8, g9, nstore) != 0)
    return -1;
  if (before > tls_pn)
    before = tls_pn;
  if (before > nstore)
    before = nstore;
  prefix = 1;
  for (i = 0; i < before; i++) {
    if (g8[i] != tls_p8[i] || g9[i] != tls_p9[i])
      prefix = 0;
  }
  if (prefix_match)
    *prefix_match = prefix;
  if (nstore > before) {
    extra = 1;
    for (i = before; i < nstore; i++) {
      if (g8[i] != 0 || g9[i] != 0)
        extra = 0;
    }
    if (extra_zero)
      *extra_zero = extra;
  }
  if (got8 && got9) {
    for (k = 0; k < 8; k++) {
      got8[k] = (k < nstore) ? g8[k] : 0;
      got9[k] = (k < nstore) ? g9[k] : 0;
    }
  }
  return 0;
}
#endif

/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * 原 nr_16qam_llr 在另一编译单元里，用 rv64gc 编，走 SIMDe 标量路径。
 * 不对齐指针只交给 RVV。已写，未在本机编译、未运行。
 */
#include "t3a_test_util.h"
#include "nr_compute_llr.h"
#include "nr_16qam_llr_rvv.h"

typedef struct {
  void *base[3];
  c16_t *rx;
  c16_t *mag;
  int16_t *llr;
  uint32_t nout;
} LlrBuf;

/* 参照缓冲按 64 字节对齐，原函数会按 m256 解引用。skew 只挪 RVV 那一侧。 */
static void *llr_mem(void **slot, size_t bytes, int skew_bytes)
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

static LlrBuf llr_alloc(uint32_t n, int skew_bytes)
{
  LlrBuf b;
  uint32_t nin = n ? n : 1u;
  memset(&b, 0, sizeof(b));
  b.nout = n * 4u + 8u;
  b.rx = (c16_t *)llr_mem(&b.base[0], (size_t)nin * sizeof(c16_t), skew_bytes);
  b.mag = (c16_t *)llr_mem(&b.base[1], (size_t)nin * sizeof(c16_t), skew_bytes);
  b.llr = (int16_t *)llr_mem(&b.base[2], (size_t)b.nout * sizeof(int16_t), skew_bytes);
  return b;
}

static void llr_free(LlrBuf *b)
{
  free(b->base[0]);
  free(b->base[1]);
  free(b->base[2]);
}

static int run_llr(int id, uint32_t n, int rx_pat, int mag_pat, uint32_t seed, int skew_bytes)
{
  LlrBuf ref = llr_alloc(n, 0);
  LlrBuf got = llr_alloc(n, skew_bytes);
  int rc = 0;
  t3a_fill_c16(ref.rx, n, rx_pat, seed);
  t3a_fill_c16(ref.mag, n, mag_pat, seed + 99u);
  t3a_fill_c16(got.rx, n, rx_pat, seed);
  t3a_fill_c16(got.mag, n, mag_pat, seed + 99u);
  nr_16qam_llr(ref.rx, ref.mag, ref.llr, n);
  nr_16qam_llr_rvv(got.rx, got.mag, got.llr, n);
  if (t3a_cmp_i16("llr.rx", id, (int16_t *)ref.rx, (int16_t *)got.rx, n * 2u) ||
      t3a_cmp_i16("llr.mag", id, (int16_t *)ref.mag, (int16_t *)got.mag, n * 2u) ||
      t3a_cmp_i16("llr.out", id, ref.llr, got.llr, ref.nout))
    rc = 1;
  if (!rc && skew_bytes) {
    if (!t3a_prefix_ok(got.rx) || !t3a_prefix_ok(got.mag) || !t3a_prefix_ok(got.llr)) {
      fprintf(stderr, "MISMATCH llr.prefix id=%d\n", id);
      rc = 1;
    }
  }
  llr_free(&ref);
  llr_free(&got);
  return rc;
}

__attribute__((noinline)) static void time_ref_llr(const c16_t *rx, const c16_t *mag, int16_t *llr, uint32_t n)
{
  nr_16qam_llr(rx, mag, llr, n);
  __asm__ __volatile__("" ::: "memory");
}

__attribute__((noinline)) static void time_rvv_llr(const c16_t *rx, const c16_t *mag, int16_t *llr, uint32_t n)
{
  nr_16qam_llr_rvv(rx, mag, llr, n);
  __asm__ __volatile__("" ::: "memory");
}

int main(void)
{
  static const uint32_t lengths[] = {0, 1, 2, 3, 4, 5, 7, 8, 9, 12, 15, 16, 17, 31, 32, 33, 127, 128, 636, 1272};
  int rc = 0;
  int ncase = 0;
  for (unsigned i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
    ncase++;
    if (run_llr(200 + (int)i, lengths[i], 0, 0, 0x160000u + i, 0))
      rc = 1;
  }
  ncase += 6;
  if (run_llr(1, 16, 1, 1, 1, 0) || run_llr(2, 16, 2, 2, 2, 0) || run_llr(3, 16, 3, 3, 3, 0) ||
      run_llr(4, 9, 3, 2, 4, 0) || run_llr(5, 7, 2, 3, 5, 0) || run_llr(6, 1272, 4, 0, 6, 0))
    rc = 1;
  /* 幅度两路不相等，确认没有把 mag.r 和 mag.i 当成同一个数。 */
  {
    LlrBuf ref = llr_alloc(8, 0);
    LlrBuf got = llr_alloc(8, 0);
    ncase++;
    for (uint32_t i = 0; i < 8; i++) {
      ref.rx[i].r = (int16_t)(i == 3 ? -32768 : 1000 + (int)i);
      ref.rx[i].i = (int16_t)(i == 4 ? -32768 : -50 - (int)i);
      ref.mag[i].r = (int16_t)(20000 - (int)i);
      ref.mag[i].i = (int16_t)(-1000 - (int)i * 10);
      got.rx[i] = ref.rx[i];
      got.mag[i] = ref.mag[i];
    }
    nr_16qam_llr(ref.rx, ref.mag, ref.llr, 8);
    nr_16qam_llr_rvv(got.rx, got.mag, got.llr, 8);
    if (t3a_cmp_i16("llr.unequal", 7, ref.llr, got.llr, ref.nout))
      rc = 1;
    llr_free(&ref);
    llr_free(&got);
  }
  ncase += 2;
  if (run_llr(1000, 17, 3, 9, 0x0A11u, 4) || run_llr(1001, 9, 3, 2, 0x0A12u, 2))
    rc = 1;

  printf("nr_16qam_llr cases=%d result=%s\n", ncase, rc ? "fail" : "ok");
  if (!rc) {
    const uint32_t n = 1272;
    LlrBuf buf = llr_alloc(n, 0);
    uint64_t ref_ns = 0;
    uint64_t rvv_ns = 0;
    t3a_fill_c16(buf.rx, n, 0, 0x1601u);
    t3a_fill_c16(buf.mag, n, 0, 0x1602u);
    T3A_TIME_NS(ref_ns, time_ref_llr(buf.rx, buf.mag, buf.llr, n));
    T3A_TIME_NS(rvv_ns, time_rvv_llr(buf.rx, buf.mag, buf.llr, n));
    t3a_consume(buf.llr, (size_t)n * 4u * sizeof(int16_t));
    t3a_report_time("nr_16qam_llr", "nb_re=1272", ref_ns, rvv_ns);
    llr_free(&buf);
  }
  fflush(stdout);
  return rc ? 1 : 0;
}

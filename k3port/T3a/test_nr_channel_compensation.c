/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * 原函数来自另一编译单元（rv64gc，SIMDe 标量路径）。本文件用 V 扩展编 RVV 版。
 * 不对齐的指针只交给 RVV；原函数对 m256 的解引用要求对齐，这里用对齐副本当参照。
 * 已写，未在本机编译、未运行。
 */
#include "t3a_test_util.h"
#include "nr_channel_compensation.h"
#include "nr_channel_compensation_rvv.h"

typedef struct {
  int id;
  uint32_t bl;
  uint32_t pdsch;
  int nrx;
  int nl;
  int mod;
  uint32_t symbol;
  uint32_t shift;
  int16_t cpe_r;
  int16_t cpe_i;
  int rho;
  int pattern;
  uint32_t seed;
} ChCase;

typedef struct {
  void *base[8];
  int nb;
  c16_t *rx;
  c16_t *ch;
  c16_t *ma;
  c16_t *mb;
  c16_t *mc;
  c16_t *comp;
  c16_t *rho;
  c16_t *rows[4];
} Side;

static c16_t *side_take(Side *s, uint32_t n, int skew_bytes)
{
  if (n == 0)
    n = 1;
  if (skew_bytes == 0) {
    void *p = t3a_alloc((size_t)n * sizeof(c16_t));
    s->base[s->nb++] = p;
    return (c16_t *)p;
  }
  uint8_t *raw = (uint8_t *)t3a_alloc((size_t)n * sizeof(c16_t) + 128);
  s->base[s->nb++] = raw;
  return (c16_t *)(raw + 64 + skew_bytes);
}

static void side_free(Side *s)
{
  for (int i = 0; i < s->nb; i++)
    free(s->base[i]);
}

static void call_channel(const ChCase *cs, uint32_t pdsch, Side *s, int rvv)
{
  c16_t cpe = {.r = cs->cpe_r, .i = cs->cpe_i};
  c16_t(*rho)[cs->nl][pdsch] = cs->rho ? (c16_t(*)[cs->nl][pdsch])s->rho : NULL;
  if (rvv) {
    nr_channel_compensation_rvv(cs->bl,
                               pdsch,
                               cs->nrx,
                               cs->nl,
                               (c16_t(*)[cs->bl])s->rx,
                               (c16_t(*)[cs->nrx][cs->bl])s->ch,
                               (c16_t(*)[pdsch])s->ma,
                               (c16_t(*)[pdsch])s->mb,
                               (c16_t(*)[pdsch])s->mc,
                               s->rows,
                               rho,
                               cpe,
                               cs->mod,
                               cs->symbol,
                               cs->shift);
  } else {
    nr_channel_compensation(cs->bl,
                            pdsch,
                            cs->nrx,
                            cs->nl,
                            (c16_t(*)[cs->bl])s->rx,
                            (c16_t(*)[cs->nrx][cs->bl])s->ch,
                            (c16_t(*)[pdsch])s->ma,
                            (c16_t(*)[pdsch])s->mb,
                            (c16_t(*)[pdsch])s->mc,
                            s->rows,
                            rho,
                            cpe,
                            cs->mod,
                            cs->symbol,
                            cs->shift);
  }
}

static int run_channel(const ChCase *cs, int skew_bytes)
{
  if (cs->nrx < 1 || cs->nrx > 4 || cs->nl < 1 || cs->nl > 4) {
    fprintf(stderr, "MISMATCH channel id=%d bad shape\n", cs->id);
    return 1;
  }
  uint32_t pdsch = cs->pdsch ? cs->pdsch : cs->bl;
  if (pdsch < cs->bl)
    pdsch = cs->bl;
  if (pdsch == 0)
    pdsch = 1;
  uint32_t stride = (cs->symbol + 1u) * cs->bl + 8u;
  uint32_t nrx_b = (uint32_t)cs->nrx * cs->bl;
  uint32_t nch = (uint32_t)cs->nl * nrx_b;
  uint32_t nmag = (uint32_t)cs->nl * pdsch;
  uint32_t ncomp = (uint32_t)cs->nl * stride;
  uint32_t nrho = (uint32_t)cs->nl * (uint32_t)cs->nl * pdsch;
  int rx_pat = cs->pattern == 9 ? 2 : cs->pattern;
  int ch_pat = cs->pattern == 9 ? 3 : cs->pattern;
  Side ref;
  Side got;
  int rc = 0;
  memset(&ref, 0, sizeof(ref));
  memset(&got, 0, sizeof(got));
  ref.rx = side_take(&ref, nrx_b, 0);
  ref.ch = side_take(&ref, nch, 0);
  ref.ma = side_take(&ref, nmag, 0);
  ref.mb = side_take(&ref, nmag, 0);
  ref.mc = side_take(&ref, nmag, 0);
  ref.comp = side_take(&ref, ncomp, 0);
  ref.rho = side_take(&ref, nrho, 0);
  got.rx = side_take(&got, nrx_b, skew_bytes);
  got.ch = side_take(&got, nch, skew_bytes);
  got.ma = side_take(&got, nmag, skew_bytes);
  got.mb = side_take(&got, nmag, skew_bytes);
  got.mc = side_take(&got, nmag, skew_bytes);
  got.comp = side_take(&got, ncomp, skew_bytes);
  got.rho = side_take(&got, nrho, skew_bytes);
  for (int i = 0; i < cs->nl; i++) {
    ref.rows[i] = ref.comp + (size_t)i * stride;
    got.rows[i] = got.comp + (size_t)i * stride;
  }
  t3a_fill_c16(ref.rx, nrx_b, rx_pat, cs->seed);
  t3a_fill_c16(ref.ch, nch, ch_pat, cs->seed + 17u);
  t3a_fill_c16(got.rx, nrx_b, rx_pat, cs->seed);
  t3a_fill_c16(got.ch, nch, ch_pat, cs->seed + 17u);
  call_channel(cs, pdsch, &ref, 0);
  call_channel(cs, pdsch, &got, 1);
  if (t3a_cmp_i16("ch.rx", cs->id, (int16_t *)ref.rx, (int16_t *)got.rx, nrx_b * 2u) ||
      t3a_cmp_i16("ch.ch", cs->id, (int16_t *)ref.ch, (int16_t *)got.ch, nch * 2u) ||
      t3a_cmp_i16("ch.comp", cs->id, (int16_t *)ref.comp, (int16_t *)got.comp, ncomp * 2u) ||
      t3a_cmp_i16("ch.maga", cs->id, (int16_t *)ref.ma, (int16_t *)got.ma, nmag * 2u) ||
      t3a_cmp_i16("ch.magb", cs->id, (int16_t *)ref.mb, (int16_t *)got.mb, nmag * 2u) ||
      t3a_cmp_i16("ch.magc", cs->id, (int16_t *)ref.mc, (int16_t *)got.mc, nmag * 2u) ||
      t3a_cmp_i16("ch.rho", cs->id, (int16_t *)ref.rho, (int16_t *)got.rho, nrho * 2u))
    rc = 1;
  if (!rc && skew_bytes) {
    c16_t *ptrs[] = {got.rx, got.ch, got.ma, got.mb, got.mc, got.comp, got.rho};
    for (unsigned i = 0; i < sizeof(ptrs) / sizeof(ptrs[0]); i++) {
      if (!t3a_prefix_ok(ptrs[i])) {
        fprintf(stderr, "MISMATCH ch.prefix id=%d buf=%u\n", cs->id, i);
        rc = 1;
        break;
      }
    }
  }
  side_free(&ref);
  side_free(&got);
  return rc;
}

__attribute__((noinline)) static void time_ref_ch(uint32_t bl,
                                                 int nrx,
                                                 int nl,
                                                 c16_t rx[][bl],
                                                 c16_t ch[][nrx][bl],
                                                 c16_t ma[][bl],
                                                 c16_t mb[][bl],
                                                 c16_t mc[][bl],
                                                 c16_t **rows,
                                                 c16_t (*rho)[nl][bl],
                                                 c16_t cpe,
                                                 int mod,
                                                 uint32_t shift)
{
  nr_channel_compensation(bl, bl, nrx, nl, rx, ch, ma, mb, mc, rows, rho, cpe, mod, 0, shift);
  __asm__ __volatile__("" ::: "memory");
}

__attribute__((noinline)) static void time_rvv_ch(uint32_t bl,
                                                 int nrx,
                                                 int nl,
                                                 c16_t rx[][bl],
                                                 c16_t ch[][nrx][bl],
                                                 c16_t ma[][bl],
                                                 c16_t mb[][bl],
                                                 c16_t mc[][bl],
                                                 c16_t **rows,
                                                 c16_t (*rho)[nl][bl],
                                                 c16_t cpe,
                                                 int mod,
                                                 uint32_t shift)
{
  nr_channel_compensation_rvv(bl, bl, nrx, nl, rx, ch, ma, mb, mc, rows, rho, cpe, mod, 0, shift);
  __asm__ __volatile__("" ::: "memory");
}

static void time_channel(void)
{
  const uint32_t bl = 1280;
  const int nrx = 1;
  const int nl = 1;
  c16_t *rx = (c16_t *)t3a_alloc((size_t)nrx * bl * sizeof(c16_t));
  c16_t *ch = (c16_t *)t3a_alloc((size_t)nl * nrx * bl * sizeof(c16_t));
  c16_t *ma = (c16_t *)t3a_alloc((size_t)nl * bl * sizeof(c16_t));
  c16_t *mb = (c16_t *)t3a_alloc((size_t)nl * bl * sizeof(c16_t));
  c16_t *mc = (c16_t *)t3a_alloc((size_t)nl * bl * sizeof(c16_t));
  c16_t *comp = (c16_t *)t3a_alloc((size_t)nl * bl * sizeof(c16_t));
  c16_t *rows[1] = {comp};
  c16_t cpe = {.r = 32767, .i = -1};
  uint64_t ref_ns = 0;
  uint64_t rvv_ns = 0;
  t3a_fill_c16(rx, nrx * bl, 0, 0x711E0001u);
  t3a_fill_c16(ch, nl * nrx * bl, 0, 0x711E0002u);
  T3A_TIME_NS(ref_ns,
              time_ref_ch(bl, nrx, nl, (c16_t(*)[bl])rx, (c16_t(*)[nrx][bl])ch, (c16_t(*)[bl])ma, (c16_t(*)[bl])mb,
                          (c16_t(*)[bl])mc, rows, NULL, cpe, 4, 4));
  T3A_TIME_NS(rvv_ns,
              time_rvv_ch(bl, nrx, nl, (c16_t(*)[bl])rx, (c16_t(*)[nrx][bl])ch, (c16_t(*)[bl])ma, (c16_t(*)[bl])mb,
                          (c16_t(*)[bl])mc, rows, NULL, cpe, 4, 4));
  t3a_consume(comp, (size_t)bl * sizeof(c16_t));
  t3a_report_time("nr_channel_compensation", "bl=1280,nrx=1,nl=1,mod=4,shift=4,rho=0,sym=0", ref_ns, rvv_ns);
  free(rx);
  free(ch);
  free(ma);
  free(mb);
  free(mc);
  free(comp);
}

int main(void)
{
  static const uint32_t lengths[] = {0, 1, 7, 8, 9, 15, 16, 17, 24, 31, 32, 33, 127, 128, 1272, 1280};
  static const ChCase specials[] = {
      {100, 1280, 0, 2, 2, 4, 2, 4, 23170, -23170, 1, 0, 0x51u},
      {101, 16, 0, 2, 1, 6, 0, 0, 1, -1, 0, 0, 0x52u},
      {102, 24, 0, 1, 2, 8, 0, 15, 32767, 0, 1, 4, 0x53u},
      {103, 16, 0, 1, 1, 2, 0, 15, 0, 1, 0, 0, 0x54u},
      {104, 16, 0, 1, 1, 3, 0, 15, 3, 4, 0, 0, 0x55u},
      {105, 16, 0, 1, 1, 5, 0, 15, 5, 6, 0, 0, 0x56u},
      {106, 16, 0, 1, 1, 7, 0, 15, 7, 8, 0, 0, 0x57u},
      {107, 16, 0, 1, 1, 9, 0, 15, 9, 10, 0, 0, 0x58u},
      {108, 16, 0, 1, 1, 4, 0, 31, -32768, -32768, 0, 3, 0x59u},
      {109, 16, 0, 1, 1, 8, 0, 32, -32768, -32768, 0, 3, 0x5Au},
      {110, 16, 0, 2, 2, 4, 0, 15, -32768, -32768, 1, 3, 0x5Bu},
      {111, 16, 0, 1, 1, 4, 0, 1, 32767, -32768, 0, 9, 0x5Cu},
      {112, 16, 40, 2, 2, 4, 2, 15, -3, 9, 1, 0, 0x5Du},
      {113, 32, 0, 1, 1, 4, 0, 15, -32768, 1, 0, 2, 0x5Eu},
  };
  int rc = 0;
  int n = 0;
  for (unsigned i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
    ChCase cs = {200 + (int)i, lengths[i], 0, 1, 1, 4, 0, 15, 23170, 0, 0, 0, 0xC0FFEE00u + i};
    n++;
    if (run_channel(&cs, 0))
      rc = 1;
  }
  for (unsigned i = 0; i < sizeof(specials) / sizeof(specials[0]); i++) {
    n++;
    if (run_channel(&specials[i], 0))
      rc = 1;
  }
  for (int i = 0; i < 12; i++) {
    ChCase cs;
    uint32_t s = 0xA100u + (uint32_t)i * 17u;
    cs.id = 300 + i;
    cs.bl = lengths[(unsigned)i % 16u];
    if (cs.bl > 128)
      cs.bl = 32 + (uint32_t)(i * 3);
    cs.pdsch = (i % 3 == 0) ? cs.bl + 8u : 0;
    cs.nrx = 1 + (i & 1);
    cs.nl = 1 + ((i >> 1) & 1);
    cs.mod = (int[]){2, 3, 4, 5, 6, 7, 8, 9}[i % 8];
    cs.symbol = (uint32_t)(i % 3);
    cs.shift = (uint32_t)((int[]){0, 1, 4, 15, 31, 32})[i % 6];
    cs.cpe_r = (int16_t)t3a_rng(&s);
    cs.cpe_i = (int16_t)t3a_rng(&s);
    cs.rho = cs.nl > 1;
    cs.pattern = i % 5;
    cs.seed = s;
    n++;
    if (run_channel(&cs, 0))
      rc = 1;
  }
  {
    ChCase cs = {1000, 17, 0, 2, 2, 4, 0, 15, -32768, 32767, 1, 9, 0x0A11u};
    n += 2;
    if (run_channel(&cs, 4) || run_channel(&cs, 2))
      rc = 1;
    cs.id = 1002;
    cs.bl = 9;
    cs.nrx = 1;
    cs.nl = 1;
    cs.rho = 0;
    n += 2;
    if (run_channel(&cs, 4) || run_channel(&cs, 2))
      rc = 1;
  }
  printf("nr_channel_compensation cases=%d result=%s\n", n, rc ? "fail" : "ok");
  if (!rc)
    time_channel();
  fflush(stdout);
  return rc ? 1 : 0;
}

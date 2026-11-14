/*
 * T4a self-test. Written 2026-11-14 on HXTJThinkPad. Not compiled, not run.
 *
 * The reference side is the byte-table algorithm transcribed from
 * openair1/PHY/CODING/crc_byte.c (OAI develop dfb296a), not a second copy
 * of the clmul path. Polynomials below are the literals at crc_byte.c
 * lines 23, 26, 28 and 31. Expected k3/q for 24A/24B are lines 83-84 and
 * 155-156. This file does not include OAI headers.
 */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "crc_clmul_rv.h"

/* crc_byte.c:23, :26, :28, :31. Independent of the macros in the header. */
#define REF_PI_24A 0x864cfb00u
#define REF_PI_24B 0x80006300u
#define REF_PI_24C 0xb2b11700u
#define REF_PI_16  0x10210000u

/* lte_crc24a_pclmulqdq k3, q at crc_byte.c:83-84. k1/k2 (lines 81-82) unused. */
#define REF_OAI_K64_24A 0xd9fe8c00u
#define REF_OAI_MU_24A  0xf845fe24u
/* lte_crc24b_pclmulqdq k3, q at crc_byte.c:155-156. */
#define REF_OAI_K64_24B 0x90042100u
#define REF_OAI_MU_24B  0xffff83ffu

enum { BUF_BYTES = 12672, MED_N = 21 };

static uint8_t buf[BUF_BYTES];
static uint32_t ref_t24a[256], ref_t24b[256], ref_t24c[256], ref_t16[256];
static char g_crc_msg[192];
static char g_const_msg[192];
static volatile uint32_t crc_sink;

/* crc_byte.c crcbit(), lines 46-63. */
static uint32_t ref_crcbit(unsigned char *inputptr, int octetlen, uint32_t poly)
{
  uint32_t i, crc = 0, c;

  while (octetlen-- > 0) {
    c = ((uint32_t)(*inputptr++)) << 24;
    for (i = 8; i != 0; i--) {
      if ((1U << 31) & (c ^ crc))
        crc = (crc << 1) ^ poly;
      else
        crc <<= 1;
      c <<= 1;
    }
  }
  return crc;
}

/* crc24a/b/c body, crc_byte.c lines 125-202, without the pclmul branch. */
static uint32_t ref_crc24(unsigned char *inptr, int bitlen, const uint32_t *table)
{
  int octetlen = bitlen / 8;
  int resbit = bitlen % 8;
  uint32_t crc = 0;

  while (octetlen-- > 0)
    crc = (crc << 8) ^ table[(*inptr++) ^ (crc >> 24)];
  if (resbit > 0)
    crc = (crc << resbit) ^ table[((*inptr) >> (8 - resbit)) ^ (crc >> (32 - resbit))];
  return crc;
}

/* crc16 body, crc_byte.c lines 205-220, including the operator spelling. */
static uint32_t ref_crc16(unsigned char *inptr, int bitlen)
{
  int octetlen = bitlen / 8;
  int resbit = bitlen % 8;
  uint32_t crc = 0;

  while (octetlen-- > 0)
    crc = (crc << 8) ^ (((uint32_t)ref_t16[(*inptr++) ^ (crc >> 24)]) << 16);
  if (resbit > 0)
    crc = (crc << resbit) ^ (((uint32_t)ref_t16[(*inptr) >> (8 - resbit) ^ (crc >> (32 - resbit))]) << 16);
  return crc;
}

static uint32_t ref_crc24a(unsigned char *p, int n) { return ref_crc24(p, n, ref_t24a); }
static uint32_t ref_crc24b(unsigned char *p, int n) { return ref_crc24(p, n, ref_t24b); }
static uint32_t ref_crc24c(unsigned char *p, int n) { return ref_crc24(p, n, ref_t24c); }

static void ref_init(void)
{
  int c;

  for (c = 0; c < 256; c++) {
    unsigned char b = (unsigned char)c;
    ref_t24a[c] = ref_crcbit(&b, 1, REF_PI_24A);
    ref_t24b[c] = ref_crcbit(&b, 1, REF_PI_24B);
    ref_t24c[c] = ref_crcbit(&b, 1, REF_PI_24C);
    ref_t16[c] = ref_crcbit(&b, 1, REF_PI_16) >> 16;
  }
}

static void note_const(const char *msg)
{
  if (g_const_msg[0] == '\0')
    snprintf(g_const_msg, sizeof g_const_msg, "%s", msg);
}

static void check_one_const(const char *name, const k3_crc_fold_t *f, uint32_t pi_lit,
                            int has_oai, uint32_t oai_k64, uint32_t oai_mu)
{
  int oai_k = 0, oai_m = 0;
  char msg[96];

  if (has_oai) {
    oai_k = (f->k64 == oai_k64);
    oai_m = (f->mu0 == oai_mu);
  }
  printf("CONST %s pi=%08x k64=%08x k64_shift=%08x mu0=%08x qhi=%u agree=%d identity=%d",
         name, f->pi, f->k64, f->k64_shift, f->mu0, f->quot_hi, f->methods_agree, f->identity_ok);
  if (has_oai)
    printf(" oai_k64=%d oai_mu0=%d", oai_k, oai_m);
  else
    printf(" oai=n/a");
  printf("\n");

  if (f->pi != pi_lit)
    note_const("pi literal disagrees with header");
  if (!f->methods_agree) {
    snprintf(msg, sizeof msg, "%s x^64 mod P shift and division disagree", name);
    note_const(msg);
  }
  if (f->quot_hi != 1) {
    snprintf(msg, sizeof msg, "%s floor(x^64/P) leading bit is not 1", name);
    note_const(msg);
  }
  if (!f->identity_ok) {
    snprintf(msg, sizeof msg, "%s clmul identity for mu0/k64 failed", name);
    note_const(msg);
  }
  if (has_oai && !oai_k) {
    snprintf(msg, sizeof msg, "%s generated k64 != crc_byte.c k3", name);
    note_const(msg);
  }
  if (has_oai && !oai_m) {
    snprintf(msg, sizeof msg, "%s generated mu0 != crc_byte.c q", name);
    note_const(msg);
  }
}

static int check_consts(const k3_crc_fold_t *f)
{
  int c;

  check_one_const("crc24a", &f[K3_F_24A], REF_PI_24A, 1, REF_OAI_K64_24A, REF_OAI_MU_24A);
  check_one_const("crc24b", &f[K3_F_24B], REF_PI_24B, 1, REF_OAI_K64_24B, REF_OAI_MU_24B);
  check_one_const("crc24c", &f[K3_F_24C], REF_PI_24C, 0, 0, 0);
  check_one_const("crc16", &f[K3_F_16], REF_PI_16, 0, 0, 0);

  if (K3_CRC_PI_24A != REF_PI_24A || K3_CRC_PI_24B != REF_PI_24B ||
      K3_CRC_PI_24C != REF_PI_24C || K3_CRC_PI_16 != REF_PI_16)
    note_const("header pi macro != test literal");

  for (c = 0; c < 256; c++) {
    if (f[K3_F_24A].tab[c] != ref_t24a[c]) {
      snprintf(g_crc_msg, sizeof g_crc_msg, "crc24a table != ref crcbit c=%d hdr=%08x ref=%08x",
               c, f[K3_F_24A].tab[c], ref_t24a[c]);
      return 1;
    }
    if (f[K3_F_24B].tab[c] != ref_t24b[c]) {
      snprintf(g_crc_msg, sizeof g_crc_msg, "crc24b table != ref crcbit c=%d hdr=%08x ref=%08x",
               c, f[K3_F_24B].tab[c], ref_t24b[c]);
      return 1;
    }
    if (f[K3_F_24C].tab[c] != ref_t24c[c]) {
      snprintf(g_crc_msg, sizeof g_crc_msg, "crc24c table != ref crcbit c=%d hdr=%08x ref=%08x",
               c, f[K3_F_24C].tab[c], ref_t24c[c]);
      return 1;
    }
    if (f[K3_F_16].tab[c] != (ref_t16[c] << 16) || (f[K3_F_16].tab[c] & 0xffffu) != 0) {
      snprintf(g_crc_msg, sizeof g_crc_msg,
               "crc16 table != (crcbit>>16)<<16 at c=%d hdr=%08x", c, f[K3_F_16].tab[c]);
      return 1;
    }
  }
  return 0;
}

typedef uint32_t (*crc_fn)(unsigned char *, int);

static int in_range(const uint8_t *p, int bitlen)
{
  int need = bitlen / 8 + ((bitlen % 8) ? 1 : 0);
  if (bitlen <= 0)
    return 1;
  return p >= buf && (p + need) <= (buf + BUF_BYTES);
}

static int cmp_at(const char *name, crc_fn ref, crc_fn neu, uint8_t *p, int bitlen, int off)
{
  uint32_t a, b;

  if (g_crc_msg[0] != '\0')
    return 1;
  if (!in_range(p, bitlen)) {
    snprintf(g_crc_msg, sizeof g_crc_msg, "buffer overrun %s bitlen=%d off=%d", name, bitlen, off);
    return 1;
  }
  a = ref((unsigned char *)p, bitlen);
  b = neu((unsigned char *)p, bitlen);
  if (a != b) {
    snprintf(g_crc_msg, sizeof g_crc_msg, "%s bitlen=%d off=%d ref=%08x clmul=%08x",
             name, bitlen, off, a, b);
    return 1;
  }
  return 0;
}

static void fill_random(uint64_t seed)
{
  int i;
  uint64_t x = seed ? seed : 0x123456789abcdefULL;

  for (i = 0; i < BUF_BYTES; i++) {
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    buf[i] = (uint8_t)(x >> 56);
  }
}

static int sweep_one(const char *name, crc_fn ref, crc_fn neu)
{
  static const int large[] = {
    8448 - 7, 8448 - 1, 8448, 8448 + 1, 8448 + 3, 8448 + 7,
    100392 - 7, 100392 - 1, 100392, 100392 + 1, 100392 + 3, 100392 + 8
  };
  static const int offs[] = {1, 2, 3, 7};
  int n, k, o;

  if (cmp_at(name, ref, neu, NULL, 0, 0))
    return 1;
  for (n = 0; n <= 4096; n++) {
    if (cmp_at(name, ref, neu, buf, n, 0))
      return 1;
  }
  for (k = 0; k < (int)(sizeof large / sizeof large[0]); k++) {
    if (cmp_at(name, ref, neu, buf, large[k], 0))
      return 1;
  }
  for (o = 0; o < 4; o++) {
    for (n = 0; n <= 512; n++) {
      if (cmp_at(name, ref, neu, buf + offs[o], n, offs[o]))
        return 1;
    }
    for (n = 576; n <= 4096; n += 64) {
      if (cmp_at(name, ref, neu, buf + offs[o], n, offs[o]))
        return 1;
    }
    for (k = 0; k < (int)(sizeof large / sizeof large[0]); k++) {
      if (cmp_at(name, ref, neu, buf + offs[o], large[k], offs[o]))
        return 1;
    }
  }
  return 0;
}

static int sweep_patterns(const char *name, crc_fn ref, crc_fn neu)
{
  static const int lens[] = {
    0, 1, 2, 7, 8, 9, 15, 16, 17, 31, 32, 63, 64, 65, 127, 128, 255, 256, 4096,
    8448, 8449, 100392, 100393
  };
  int i;

  memset(buf, 0, BUF_BYTES);
  for (i = 0; i < (int)(sizeof lens / sizeof lens[0]); i++) {
    if (cmp_at(name, ref, neu, buf, lens[i], 0))
      return 1;
  }
  memset(buf, 0xff, BUF_BYTES);
  for (i = 0; i < (int)(sizeof lens / sizeof lens[0]); i++) {
    if (cmp_at(name, ref, neu, buf, lens[i], 0))
      return 1;
  }
  if (cmp_at(name, ref, neu, buf + 1, 64, 1))
    return 1;
  if (cmp_at(name, ref, neu, buf + 1, 65, 1))
    return 1;
  if (cmp_at(name, ref, neu, buf + 1, 100392, 1))
    return 1;
  memset(buf, 0, BUF_BYTES);
  buf[0] = 0x80;
  for (i = 0; i < (int)(sizeof lens / sizeof lens[0]); i++) {
    if (cmp_at(name, ref, neu, buf, lens[i], 0))
      return 1;
  }
  return 0;
}

static uint64_t nsec_now(void)
{
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return 0;
  return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint64_t median_ns(crc_fn fn, int nbytes, int reps)
{
  uint64_t samples[MED_N];
  int s, i, j;

  for (s = 0; s < MED_N; s++) {
    uint64_t t0, t1;
    t0 = nsec_now();
    for (i = 0; i < reps; i++)
      crc_sink = fn((unsigned char *)buf, nbytes * 8);
    t1 = nsec_now();
    samples[s] = (t1 > t0) ? (t1 - t0) : 0;
  }
  for (i = 1; i < MED_N; i++) {
    uint64_t x = samples[i];
    j = i;
    while (j > 0 && samples[j - 1] > x) {
      samples[j] = samples[j - 1];
      j--;
    }
    samples[j] = x;
  }
  return samples[MED_N / 2] / (uint64_t)reps;
}

static void print_times(const char *cpu)
{
  static const struct {
    const char *name;
    crc_fn ref;
    crc_fn neu;
  } k[4] = {
    {"crc24a", ref_crc24a, crc24a_clmul},
    {"crc24b", ref_crc24b, crc24b_clmul},
    {"crc24c", ref_crc24c, crc24c_clmul},
    {"crc16", ref_crc16, crc16_clmul}
  };
  static const int sizes[] = {1024, 8192};
  static const int reps[] = {400, 80};
  int i, s;

  fill_random(0xC3C01114C3C01114ULL);
  for (i = 0; i < 4; i++) {
    for (s = 0; s < 2; s++) {
      uint64_t a = median_ns(k[i].ref, sizes[s], reps[s]);
      uint64_t b = median_ns(k[i].neu, sizes[s], reps[s]);
      printf("TIME cpu=%s %s bytes=%d lut_ns=%llu clmul_ns=%llu\n",
             cpu, k[i].name, sizes[s],
             (unsigned long long)a, (unsigned long long)b);
    }
  }
}

int main(void)
{
  const k3_crc_fold_t *folds;
  const char *cpu = getenv("T4A_CPU");

  if (cpu == NULL || cpu[0] == '\0')
    cpu = "unspecified";

  ref_init();
  k3_crc_clmul_init();
  folds = k3_crc_folds();
  (void)check_consts(folds);

  if (g_crc_msg[0] == '\0')
    fill_random(0xA5A5F00D1234ULL);
  if (g_crc_msg[0] == '\0')
    sweep_one("crc24a", ref_crc24a, crc24a_clmul);
  if (g_crc_msg[0] == '\0')
    sweep_one("crc24b", ref_crc24b, crc24b_clmul);
  if (g_crc_msg[0] == '\0')
    sweep_one("crc24c", ref_crc24c, crc24c_clmul);
  if (g_crc_msg[0] == '\0')
    sweep_one("crc16", ref_crc16, crc16_clmul);
  if (g_crc_msg[0] == '\0')
    sweep_patterns("crc24a", ref_crc24a, crc24a_clmul);
  if (g_crc_msg[0] == '\0')
    sweep_patterns("crc24b", ref_crc24b, crc24b_clmul);
  if (g_crc_msg[0] == '\0')
    sweep_patterns("crc24c", ref_crc24c, crc24c_clmul);
  if (g_crc_msg[0] == '\0')
    sweep_patterns("crc16", ref_crc16, crc16_clmul);

  printf("FALLBACK blocks=%llu\n", (unsigned long long)k3_crc_barrett_fallback_blocks);

  if (g_crc_msg[0] == '\0' && k3_crc_barrett_fallback_blocks == 0)
    print_times(cpu);

  if (g_crc_msg[0] != '\0') {
    printf("SELFTEST T4a FAIL: %s\n", g_crc_msg);
    return 1;
  }
  if (k3_crc_barrett_fallback_blocks != 0) {
    printf("SELFTEST T4a FAIL: barrett fallback blocks=%llu\n",
           (unsigned long long)k3_crc_barrett_fallback_blocks);
    return 1;
  }
  if (g_const_msg[0] != '\0') {
    printf("SELFTEST T4a FAIL: %s\n", g_const_msg);
    return 1;
  }
  printf("SELFTEST T4a PASS\n");
  return 0;
}

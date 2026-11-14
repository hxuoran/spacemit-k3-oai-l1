/*
 * 同时 dlopen libdfts.so 与 libdfts_spacemit.so。
 * 硬判据只有：RVV 转换与纯 C 转换逐位相同；本库原地/不对齐与对齐结果逐位相同；
 * 本库 scale_flag 0/1/255 逐位相同；参考库 scale_flag 0 与 1 逐位相同。
 * 与参考库的 max_abs / mse / snr_db 只打印，不设通过门限。
 *
 * 写在 HXTJThinkPad（2026-11-14）。本机未编译、未运行。
 *
 * libdfts.so 是 MODULE，未定义符号靠加载它的进程提供。这里补上
 * exit_function / g_log / T 追踪器用到的符号，并用 -rdynamic 导出。
 * 成功路径不调用 LOG；T_stdout 置 0，使 LOG_E 里的 `if (T_stdout)` 不碰 g_log。
 */

#define _POSIX_C_SOURCE 200112L

#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int T_stdout = 0;
void *T_cache = 0;
volatile int *T_freelist_head = 0;
int *T_active = 0;
void *g_log = 0;

void logRecord_mt(const char *file, const char *func, int line, int comp, int level, const char *fmt, ...)
{
  (void)file;
  (void)func;
  (void)line;
  (void)comp;
  (void)level;
  (void)fmt;
}

void logRecord_lttng(const char *file, const char *func, int line, int comp, int level, const char *fmt, ...)
{
  (void)file;
  (void)func;
  (void)line;
  (void)comp;
  (void)level;
  (void)fmt;
}

void exit_function(const char *file, const char *function, int line, const char *s, int assert_flag)
{
  fprintf(stderr, "exit_function %s %s:%d %s assert=%d\n", file ? file : "?", function ? function : "?", line,
          s ? s : "", assert_flag);
  fflush(stderr);
  _exit(1);
}

typedef void (*impl_fn)(uint8_t, int16_t *, int16_t *, unsigned char);
typedef void (*i16_to_f32_fn)(const int16_t *, float *, size_t);
typedef void (*f32_to_i16_fn)(const float *, int16_t *, size_t, float);
typedef int (*nsize_fn)(void);
typedef int (*size_of_fn)(unsigned);

static int g_fail;
static uint32_t g_rng = 0x261114u;

static void hard(const char *msg)
{
  fprintf(stdout, "HARDFAIL %s\n", msg);
  fflush(stdout);
  g_fail++;
}

static uint32_t rng(void)
{
  uint32_t x = g_rng;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  g_rng = x ? x : 0x261114u;
  return g_rng;
}

static void *xalign(size_t bytes)
{
  void *p = NULL;
  if (posix_memalign(&p, 64, bytes) != 0 || !p) {
    fprintf(stderr, "posix_memalign %zu failed\n", bytes);
    exit(1);
  }
  return p;
}

static uint64_t nsec_now(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static uint64_t median_u64(uint64_t *a, int n)
{
  for (int i = 1; i < n; i++) {
    uint64_t v = a[i];
    int j = i;
    while (j > 0 && a[j - 1] > v) {
      a[j] = a[j - 1];
      j--;
    }
    a[j] = v;
  }
  return a[n / 2];
}

static int nreps(int n)
{
  if (n <= 1024)
    return 51;
  if (n <= 4096)
    return 21;
  if (n <= 16384)
    return 11;
  return 7;
}

static void fill_i16(int16_t *p, int ncomplex, int kind)
{
  int ns = ncomplex * 2;
  for (int i = 0; i < ns; i++) {
    if (kind == 2) {
      p[i] = (int16_t)(rng() & 0xffffu);
    } else {
      int amp = (kind == 0) ? 16 : 4096;
      int span = amp * 2 + 1;
      p[i] = (int16_t)((int)(rng() % (uint32_t)span) - amp);
    }
  }
}

static void stats_line(int idx, int n, const char *dir, const char *amp, const int16_t *ref, const int16_t *neu)
{
  int ns = n * 2;
  int max_abs = 0;
  double err_e = 0.0;
  double ref_e = 0.0;
  for (int i = 0; i < ns; i++) {
    int d = (int)neu[i] - (int)ref[i];
    int ad = d < 0 ? -d : d;
    if (ad > max_abs)
      max_abs = ad;
    err_e += (double)d * (double)d;
    ref_e += (double)ref[i] * (double)ref[i];
  }
  double mse = err_e / (double)ns;
  printf("ERR idx=%d n=%d dir=%s amp=%s max_abs=%d mse=%.6f ", idx, n, dir, amp, max_abs, mse);
  if (err_e == 0.0)
    printf("snr_db=inf\n");
  else if (ref_e == 0.0)
    printf("snr_db=-inf\n");
  else
    printf("snr_db=%.4f\n", 10.0 * log10(ref_e / err_e));
  fflush(stdout);
}

static int mem_eq(const void *a, const void *b, size_t n)
{
  return memcmp(a, b, n) == 0;
}

static void check_convert(i16_to_f32_fn to_f_rvv, i16_to_f32_fn to_f_c, f32_to_i16_fn to_i_rvv, f32_to_i16_fn to_i_c)
{
  size_t cap = 65536;
  int16_t *src = xalign(cap * sizeof(int16_t));
  float *fa = xalign(cap * sizeof(float));
  float *fb = xalign(cap * sizeof(float));
  int16_t *ia = xalign(cap * sizeof(int16_t));
  int16_t *ib = xalign(cap * sizeof(int16_t));
  unsigned char *raw_i = xalign(cap * sizeof(int16_t) + 64);
  unsigned char *raw_f = xalign(cap * sizeof(float) + 64);
  int printed = 0;
  int mism = 0;

  for (int v = -32768; v <= 32767; v++)
    src[v + 32768] = (int16_t)v;
  to_f_rvv(src, fa, cap);
  to_f_c(src, fb, cap);
  if (!mem_eq(fa, fb, cap * sizeof(float)))
    hard("i16_to_f32 full int16 domain mismatch");

  /* 长度 0：不写。按字节看，不依赖端序。 */
  memset(ia, 0x5a, 16);
  memset(ib, 0x5a, 16);
  memset(fa, 0x5a, 16);
  memset(fb, 0x5a, 16);
  to_i_rvv((float *)ia, (int16_t *)fb, 0, 1.0f);
  to_i_c((float *)ib, (int16_t *)fa, 0, 1.0f);
  to_f_rvv((int16_t *)ia, (float *)fb, 0);
  to_f_c((int16_t *)ib, (float *)fa, 0);
  if (memcmp(ia, "\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a", 16) != 0 ||
      memcmp(ib, "\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a", 16) != 0 ||
      memcmp(fa, "\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a", 16) != 0 ||
      memcmp(fb, "\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a", 16) != 0)
    hard("n=0 conversion wrote memory");

  float scales[4];
  scales[0] = 1.0f;
  scales[1] = 0.5f;
  scales[2] = (float)(1.0 / sqrt(2048.0));
  scales[3] = -0.125f;

  size_t lens[] = {1, 3, 7, 8, 15, 16, 17, 31, 32, 33, 63, 64, 65, 127, 128, 255, 256, 257, 1000, 1023, 1024, 4095, 4096};
  int nlens = (int)(sizeof lens / sizeof lens[0]);

  for (int si = 0; si < 4; si++) {
    float scale = scales[si];
    int k = -40000;
    while (k <= 40000) {
      size_t nf = 0;
      while (k <= 40000 && nf + 2 <= cap) {
        fa[nf++] = (float)k;
        fa[nf++] = (float)k + 0.5f;
        k++;
      }
      memcpy(fb, fa, nf * sizeof(float));
      to_i_rvv(fa, ia, nf, scale);
      to_i_c(fb, ib, nf, scale);
      for (size_t i = 0; i < nf; i++) {
        if (ia[i] != ib[i]) {
          mism++;
          if (printed < 8) {
            uint32_t bits;
            memcpy(&bits, &fa[i], 4);
            printf("DETAIL f32_to_i16 i=%zu bits=%08x scale=%g rvv=%d c=%d\n", i, bits, (double)scale, ia[i], ib[i]);
            printed++;
          }
        }
      }
    }
    float specials[] = {0.f,     -0.f,    0.5f,   -0.5f,  1.5f,   -1.5f, 2.5f, -2.5f, 32767.5f, -32767.5f,
                        32768.f, -32768.f, 1e-40f, -1e-40f, 1e20f, -1e20f, INFINITY, -INFINITY, NAN};
    size_t nf = 0;
    for (size_t s = 0; s < sizeof specials / sizeof specials[0]; s++)
      fa[nf++] = specials[s];
    for (int r = 0; r < 4096; r++) {
      uint32_t bits = rng();
      float fr;
      memcpy(&fr, &bits, sizeof fr);
      fa[nf++] = fr;
    }
    memcpy(fb, fa, nf * sizeof(float));
    to_i_rvv(fa, ia, nf, scale);
    to_i_c(fb, ib, nf, scale);
    for (size_t i = 0; i < nf; i++) {
      if (ia[i] != ib[i]) {
        mism++;
        if (printed < 8) {
          uint32_t bits;
          memcpy(&bits, &fa[i], 4);
          printf("DETAIL f32_to_i16 special i=%zu bits=%08x scale=%g rvv=%d c=%d\n", i, bits, (double)scale, ia[i],
                 ib[i]);
          printed++;
        }
      }
    }
  }
  if (mism)
    hard("f32_to_i16 scalar grid mismatch");

  int off_bad = 0;
  int offs[] = {1, 2, 3, 7};
  for (int oi = 0; oi < 4; oi++) {
    int off = offs[oi];
    for (int li = 0; li < nlens; li++) {
      size_t n = lens[li];
      for (size_t i = 0; i < n; i++)
        src[i] = (int16_t)(rng() & 0xffffu);
      to_f_rvv(src, fa, n);
      to_f_c(src, fb, n);
      if (!mem_eq(fa, fb, n * sizeof(float)))
        off_bad++;
      /* 两边都偏开：奇地址走纯 C 回退，偶地址里 float 仍可能不是 4 字节对齐。 */
      memcpy(raw_i + off, src, n * sizeof(int16_t));
      to_f_rvv((const int16_t *)(raw_i + off), (float *)(raw_f + off), n);
      to_f_c((const int16_t *)(raw_i + off), fb, n);
      if (!mem_eq(raw_f + off, fb, n * sizeof(float)))
        off_bad++;
      /* int16 只偏 2 字节（元素对齐），float 缓冲保持 4 字节对齐，走 RVV 加载。 */
      if (off == 2) {
        memcpy(raw_i + 2, src, n * sizeof(int16_t));
        to_f_rvv((const int16_t *)(raw_i + 2), fa, n);
        to_f_c((const int16_t *)(raw_i + 2), fb, n);
        if (!mem_eq(fa, fb, n * sizeof(float)))
          off_bad++;
      }

      for (size_t i = 0; i < n; i++) {
        uint32_t bits = rng();
        memcpy(fa + i, &bits, 4);
      }
      memcpy(raw_f + off, fa, n * sizeof(float));
      to_i_rvv(fa, ia, n, scales[2]);
      to_i_c((const float *)(raw_f + off), ib, n, scales[2]);
      if (!mem_eq(ia, ib, n * sizeof(int16_t)))
        off_bad++;
      to_i_rvv((const float *)(raw_f + off), (int16_t *)(raw_i + off), n, scales[2]);
      if (!mem_eq(raw_i + off, ia, n * sizeof(int16_t)))
        off_bad++;
      if (off == 2) {
        to_i_rvv(fa, (int16_t *)(raw_i + 2), n, scales[2]);
        to_i_c(fa, ib, n, scales[2]);
        if (!mem_eq(raw_i + 2, ib, n * sizeof(int16_t)))
          off_bad++;
      }
    }
  }
  if (off_bad)
    hard("conversion unaligned or tail mismatch");
  else if (!mism)
    printf("CONVERT PASS domain=65536 grid_and_specials lens=%d offs=1,2,3,7\n", nlens);

  free(src);
  free(fa);
  free(fb);
  free(ia);
  free(ib);
  free(raw_i);
  free(raw_f);
  fflush(stdout);
}

static void *need_sym(void *handle, const char *name)
{
  dlerror();
  void *p = dlsym(handle, name);
  const char *e = dlerror();
  if (e || !p) {
    fprintf(stderr, "dlsym %s: %s\n", name, e ? e : "null");
    exit(1);
  }
  return p;
}

int main(int argc, char **argv)
{
  const char *ref_path = argc > 1 ? argv[1] : "/opt/oai/openairinterface5g/cmake_targets/ran_build/build/libdfts.so";
  const char *new_path = argc > 2 ? argv[2] : "/opt/oai/k3_port/T2a/libdfts_spacemit.so";
  setvbuf(stdout, NULL, _IOLBF, 0);
  printf("seed=0x%08x ref=%s new=%s\n", 0x261114u, ref_path, new_path);
  printf("note numeric max_abs/mse/snr_db are reported only; no pass threshold\n");

  void *href = dlopen(ref_path, RTLD_NOW | RTLD_LOCAL);
  if (!href) {
    fprintf(stderr, "dlopen ref: %s\n", dlerror());
    printf("HARDFAIL dlopen reference\n");
    return 1;
  }
  void *hnew = dlopen(new_path, RTLD_NOW | RTLD_LOCAL);
  if (!hnew) {
    fprintf(stderr, "dlopen new: %s\n", dlerror());
    printf("HARDFAIL dlopen libdfts_spacemit\n");
    return 1;
  }

  impl_fn ref_dft = (impl_fn)need_sym(href, "dft_implementation");
  impl_fn ref_idft = (impl_fn)need_sym(href, "idft_implementation");
  impl_fn new_dft = (impl_fn)need_sym(hnew, "dft_implementation");
  impl_fn new_idft = (impl_fn)need_sym(hnew, "idft_implementation");
  i16_to_f32_fn to_f_rvv = (i16_to_f32_fn)need_sym(hnew, "dfts_spacemit_i16_to_f32_rvv");
  i16_to_f32_fn to_f_c = (i16_to_f32_fn)need_sym(hnew, "dfts_spacemit_i16_to_f32_c");
  f32_to_i16_fn to_i_rvv = (f32_to_i16_fn)need_sym(hnew, "dfts_spacemit_f32_to_i16_rvv");
  f32_to_i16_fn to_i_c = (f32_to_i16_fn)need_sym(hnew, "dfts_spacemit_f32_to_i16_c");
  nsize_fn nsize = (nsize_fn)need_sym(hnew, "dfts_spacemit_nsize");
  size_of_fn size_of = (size_of_fn)need_sym(hnew, "dfts_spacemit_size_of");

  if (nsize() != 73)
    hard("nsize != 73");
  if (size_of(0) != 12 || size_of(7) != 64 || size_of(37) != 1024 || size_of(50) != 2048 || size_of(61) != 4096 ||
      size_of(72) != 98304)
    hard("size table landmarks");

  check_convert(to_f_rvv, to_f_c, to_i_rvv, to_i_c);
  if (g_fail) {
    printf("HARDFAIL_COUNT %d\n", g_fail);
    return 1;
  }

  const int max_n = 98304;
  size_t nbytes_max = (size_t)max_n * sizeof(int16_t) * 2u;
  int16_t *in = xalign(nbytes_max);
  int16_t *out_ref = xalign(nbytes_max + 64);
  int16_t *out_new = xalign(nbytes_max + 64);
  int16_t *scratch = xalign(nbytes_max + 64);
  int16_t *scratch2 = xalign(nbytes_max + 64);
  unsigned char *arena = xalign(nbytes_max + 128);
  uint64_t *samples = xalign(64 * sizeof(uint64_t));

  const char *amps[] = {"small", "typical", "full"};
  impl_fn refs[2] = {ref_dft, ref_idft};
  impl_fn news[2] = {new_dft, new_idft};
  const char *dirs[2] = {"dft", "idft"};

  int nsz = nsize();
  for (int idx = 0; idx < nsz; idx++) {
    int n = size_of((unsigned)idx);
    if (n <= 0 || n > max_n) {
      hard("bad size");
      break;
    }
    size_t nbytes = (size_t)n * sizeof(int16_t) * 2u;
    for (int d = 0; d < 2; d++) {
      fill_i16(in, n, 1);
      refs[d](idx, in, out_ref, 0);
      refs[d](idx, in, scratch, 1);
      int ref_flag_diff = !mem_eq(out_ref, scratch, nbytes);
      news[d](idx, in, out_new, 0);
      news[d](idx, in, scratch, 1);
      news[d](idx, in, scratch2, 255);
      int new_flag_diff = !mem_eq(out_new, scratch, nbytes) || !mem_eq(out_new, scratch2, nbytes);
      printf("FLAGCHECK idx=%d n=%d dir=%s ref_0_vs_1=%d new_0_vs_1_vs_255=%d\n", idx, n, dirs[d], ref_flag_diff,
             new_flag_diff);
      if (ref_flag_diff)
        hard("reference scale_flag 0 and 1 differ");
      if (new_flag_diff)
        hard("new scale_flag changes output");

      unsigned char *tail = (unsigned char *)out_new + nbytes;
      memset(tail, 0xa5, 32);
      news[d](idx, in, out_new, 1);
      refs[d](idx, in, out_ref, 1);
      int tail_bad = 0;
      for (int t = 0; t < 32; t++)
        if (tail[t] != 0xa5)
          tail_bad = 1;
      if (tail_bad)
        hard("new implementation wrote past N");
      stats_line(idx, n, dirs[d], amps[1], out_ref, out_new);

      for (int kind = 0; kind < 3; kind += 2) {
        fill_i16(in, n, kind);
        refs[d](idx, in, out_ref, 1);
        news[d](idx, in, out_new, 1);
        stats_line(idx, n, dirs[d], amps[kind], out_ref, out_new);
      }

      fill_i16(in, n, 1);
      int reps = nreps(n);
      int warm = 3;
      for (int w = 0; w < warm; w++)
        refs[d](idx, in, out_ref, 1);
      for (int r = 0; r < reps; r++) {
        uint64_t t0 = nsec_now();
        refs[d](idx, in, out_ref, 1);
        samples[r] = nsec_now() - t0;
      }
      uint64_t ref_ns = median_u64(samples, reps);
      for (int w = 0; w < warm; w++)
        news[d](idx, in, out_new, 1);
      for (int r = 0; r < reps; r++) {
        uint64_t t0 = nsec_now();
        news[d](idx, in, out_new, 1);
        samples[r] = nsec_now() - t0;
      }
      uint64_t new_ns = median_u64(samples, reps);
      printf("TIME idx=%d n=%d dir=%s reps=%d warmup=%d ref_ns=%llu new_ns=%llu\n", idx, n, dirs[d], reps, warm,
             (unsigned long long)ref_ns, (unsigned long long)new_ns);

      /* scratch2 留着对齐的就地外结果。scratch 专供原地调用，不能和它对成同一块。 */
      news[d](idx, in, scratch2, 1);
      memcpy(scratch, in, nbytes);
      news[d](idx, scratch, scratch, 1);
      int inplace_bad = !mem_eq(scratch, scratch2, nbytes);

      int unalign_bad = 0;
      int offs[] = {1, 2, 7};
      for (int oi = 0; oi < 3; oi++) {
        int off = offs[oi];
        memcpy(arena + off, in, nbytes);
        memset(scratch, 0x5a, nbytes);
        news[d](idx, (int16_t *)(arena + off), scratch, 1);
        if (!mem_eq(scratch, scratch2, nbytes))
          unalign_bad++;
        memset(arena, 0x5a, nbytes + (size_t)off + 8);
        news[d](idx, in, (int16_t *)(arena + off), 1);
        if (!mem_eq(arena + off, scratch2, nbytes))
          unalign_bad++;
      }
      printf("ALIAS idx=%d n=%d dir=%s inplace_mismatch=%d unalign_mismatch=%d\n", idx, n, dirs[d], inplace_bad,
             unalign_bad);
      if (inplace_bad)
        hard("inplace mismatch vs out-of-place");
      if (unalign_bad)
        hard("unaligned pointer mismatch");
      fflush(stdout);
    }
  }

  free(in);
  free(out_ref);
  free(out_new);
  free(scratch);
  free(scratch2);
  free(arena);
  free(samples);
  dlclose(hnew);
  dlclose(href);
  printf("HARDFAIL_COUNT %d\n", g_fail);
  return g_fail ? 1 : 0;
}

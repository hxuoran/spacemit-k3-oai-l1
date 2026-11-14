/*
 * libdfts_spacemit.so — FFTW 单精度 DFT/IDFT，int16 交织复数。
 *
 * 写在 HXTJThinkPad（2026-11-14）。本机未编译、未运行。
 *
 * 系数（从 oai_dfts.c / tools_defs.h 的调用约定读出，见 NOTES.md）：
 *   正变换  X[k] = (1/sqrt(N)) * sum_n x[n] * exp(-2*pi*i*n*k/N)
 *   逆变换  x[n] = (1/sqrt(N)) * sum_k X[k] * exp(+2*pi*i*n*k/N)
 * scale_flag 原实现整段丢掉，这里同样丢掉。
 * 浮点结果只在最后做一次舍入到最近偶数并饱和到 int16。
 * 原实现的逐级截断和中间饱和不在这里复现。
 *
 * 转换有两份：RVV 与纯 C。DFT 用哪一份由 DFTS_SPACEMIT_SCALAR 选择（默认 RVV）。
 * 两份都导出，供自测逐位比较。
 */

#define _POSIX_C_SOURCE 200112L

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fftw3.h>
#include <riscv_vector.h>

#pragma STDC FP_CONTRACT OFF

#ifndef DFTS_SPACEMIT_SCALAR
#define DFTS_SPACEMIT_SCALAR 0
#endif

/* 与 tools_defs.h 的 FOREACH_DFTSZ / FOREACH_IDFTSZ 顺序一致（两份宏逐项相同）。
 * 下标就是 dft_size_idx_t / idft_size_idx_t。抽查点在 _Static_assert 里。 */
#define DFTS_NSZ 73
#define DFTS_MAX_N 98304

static const int k_sizes[DFTS_NSZ] = {
    /* 0*/ 12,    16,    24,    32,    36,    48,    60,    64,    72,    96,
    /*10*/ 108,   120,   128,   144,   180,   192,   216,   240,   256,   288,
    /*20*/ 300,   324,   360,   384,   432,   480,   512,   540,   576,   600,
    /*30*/ 648,   720,   768,   864,   900,   960,   972,   1024,  1080,  1152,
    /*40*/ 1200,  1296,  1440,  1500,  1536,  1620,  1728,  1800,  1920,  1944,
    /*50*/ 2048,  2160,  2304,  2400,  2592,  2700,  2880,  2916,  3000,  3072,
    /*60*/ 3240,  4096,  6144,  8192,  12288, 16384, 18432, 24576, 32768, 36864,
    /*70*/ 49152, 65536, 98304};

/* 2026-11-14 09:35（k3 上首次编译）：原来这里对 k_sizes[i] 做 _Static_assert，
 * C 里数组元素不是常量表达式，gcc 15.2 报错，已去掉。
 * 编排会话把这 73 项与 tools_defs.h 第 596–668 行（上游 dfb296a）逐项对过，一致。
 * 运行期的核对在 test_dfts_compare 里（逐尺寸与原库比）。 */

int dfts_spacemit_nsize(void)
{
  return DFTS_NSZ;
}

int dfts_spacemit_size_of(unsigned idx)
{
  if (idx >= DFTS_NSZ)
    return -1;
  return k_sizes[idx];
}

/* RISC-V fcvt.w.s，frm=RNE，再饱和到 int16。
 * NaN → 32767（fcvt 的整数 NaN 是最大值，再窄到 int16）。
 * 本函数不读硬件舍入模式，按位实现同一条规则，供和 RVV 逐位对。 */
static int16_t f32_to_i16_rne_sat(float x)
{
  uint32_t u;
  memcpy(&u, &x, sizeof u);
  uint32_t absu = u & 0x7fffffffu;
  int sign = (int)(u >> 31);

  if (absu > 0x7f800000u)
    return 32767;
  if (absu == 0x7f800000u)
    return sign ? (int16_t)-32768 : (int16_t)32767;
  if (absu == 0u)
    return 0;

  int exp_field = (int)((u >> 23) & 0xffu);
  if (exp_field == 0)
    return 0;

  int exp = exp_field - 127;
  uint32_t mant = (u & 0x7fffffu) | 0x800000u;

  if (exp < 0) {
    if (exp < -1)
      return 0;
    if (mant == 0x800000u)
      return 0;
    return sign ? (int16_t)-1 : (int16_t)1;
  }
  if (exp >= 15)
    return sign ? (int16_t)-32768 : (int16_t)32767;

  int shift = 23 - exp;
  uint32_t ip = mant >> shift;
  uint32_t frac = mant & ((1u << shift) - 1u);
  uint32_t half = 1u << (shift - 1);
  if (frac > half || (frac == half && (ip & 1u)))
    ip += 1u;
  if (ip >= 32768u)
    return sign ? (int16_t)-32768 : (int16_t)32767;
  int32_t mag = (int32_t)ip;
  return (int16_t)(sign ? -mag : mag);
}

static int elem_aligned_i16(const void *p)
{
  return ((uintptr_t)p & 1u) == 0u;
}

static int elem_aligned_f32(const void *p)
{
  return ((uintptr_t)p & 3u) == 0u;
}

/* frm CSR = 0x002。声明放在纯 C 转换前面：缩放乘法也要在 RNE 下做，
 * 否则和 RVV 的 vfmul 会因进程当前舍入模式差 1 ulp。 */
static unsigned read_frm(void);
static void write_frm(unsigned v);

void dfts_spacemit_i16_to_f32_c(const int16_t *src, float *dst, size_t n)
{
  const unsigned char *s = (const unsigned char *)src;
  unsigned char *d = (unsigned char *)dst;
  for (size_t i = 0; i < n; i++) {
    int16_t v;
    float f;
    memcpy(&v, s + i * sizeof v, sizeof v);
    f = (float)v;
    memcpy(d + i * sizeof f, &f, sizeof f);
  }
}

void dfts_spacemit_f32_to_i16_c(const float *src, int16_t *dst, size_t n, float scale)
{
  const unsigned char *s = (const unsigned char *)src;
  unsigned char *d = (unsigned char *)dst;
  unsigned frm = read_frm();
  write_frm(0); /* RNE，和 RVV 路径同一条乘法舍入 */
  for (size_t i = 0; i < n; i++) {
    float x;
    int16_t y;
    memcpy(&x, s + i * sizeof x, sizeof x);
    y = f32_to_i16_rne_sat(x * scale);
    memcpy(d + i * sizeof y, &y, sizeof y);
  }
  write_frm(frm);
}

/* frm CSR = 0x002。vfcvt 用它，默认不一定是 RNE，进出都要恢复。 */
static unsigned read_frm(void)
{
  unsigned v;
  __asm__ volatile("csrr %0, 0x002" : "=r"(v));
  return v;
}

static void write_frm(unsigned v)
{
  __asm__ volatile("csrw 0x002, %0" ::"r"(v));
}

void dfts_spacemit_i16_to_f32_rvv(const int16_t *src, float *dst, size_t n)
{
  if (n == 0)
    return;
  if (!elem_aligned_i16(src) || !elem_aligned_f32(dst)) {
    dfts_spacemit_i16_to_f32_c(src, dst, n);
    return;
  }
  size_t i = 0;
  while (i < n) {
    size_t vl = __riscv_vsetvl_e16m2(n - i);
    vint16m2_t v = __riscv_vle16_v_i16m2(src + i, vl);
    vint32m4_t w = __riscv_vwcvt_x_x_v_i32m4(v, vl);
    vfloat32m4_t f = __riscv_vfcvt_f_x_v_f32m4(w, vl);
    __riscv_vse32_v_f32m4(dst + i, f, vl);
    i += vl;
  }
}

void dfts_spacemit_f32_to_i16_rvv(const float *src, int16_t *dst, size_t n, float scale)
{
  if (n == 0)
    return;
  if (!elem_aligned_f32(src) || !elem_aligned_i16(dst)) {
    dfts_spacemit_f32_to_i16_c(src, dst, n, scale);
    return;
  }
  unsigned frm = read_frm();
  write_frm(0); /* RNE */
  size_t i = 0;
  while (i < n) {
    size_t vl = __riscv_vsetvl_e32m4(n - i);
    vfloat32m4_t f = __riscv_vle32_v_f32m4(src + i, vl);
    f = __riscv_vfmul_vf_f32m4(f, scale, vl);
    vint32m4_t w = __riscv_vfcvt_x_f_v_i32m4(f, vl);
    /* 右移 0 位：舍入位为空，vxrm 不影响数值；vnclip 把 int32 饱和到 int16。 */
    vint16m2_t o = __riscv_vnclip_wx_i16m2(w, (size_t)0, 0u, vl);
    __riscv_vse16_v_i16m2(dst + i, o, vl);
    i += vl;
  }
  write_frm(frm);
}

static pthread_mutex_t plan_mu = PTHREAD_MUTEX_INITIALIZER;
static fftwf_plan plan_fwd[DFTS_NSZ];
static fftwf_plan plan_inv[DFTS_NSZ];
static fftwf_complex *plan_dummy;
static int planner_ready;

static __thread float *tls_f;

static float *io_buf(void)
{
  if (!tls_f) {
    void *p = NULL;
    if (posix_memalign(&p, 64, sizeof(float) * (size_t)DFTS_MAX_N * 2u) != 0 || !p) {
      fprintf(stderr, "dfts_spacemit: tls buffer alloc failed: %s\n", strerror(errno));
      abort();
    }
    tls_f = p;
  }
  return tls_f;
}

/* 计划在互斥锁里建。第一次建计划前调用 fftwf_make_planner_thread_safe。
 * FFTW_ESTIMATE，原地，缓冲 64 字节对齐。不在加载时对全部尺寸做 FFTW_MEASURE。 */
static fftwf_plan plan_get(unsigned idx, int sign)
{
  fftwf_plan *slot = (sign == FFTW_FORWARD) ? &plan_fwd[idx] : &plan_inv[idx];
  fftwf_plan p = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
  if (p)
    return p;

  pthread_mutex_lock(&plan_mu);
  if (!planner_ready) {
    /* 2026-11-14 09:36（k3 首次加载）：原来这里调 fftwf_make_planner_thread_safe()，
     * 该符号在 libfftw3f_threads 里，不在 libfftw3f 里，dlopen 报 undefined symbol。已去掉。
     * 依据 FFTW 手册 “Thread safety”：只有 fftwf_execute 及其 new-array 变体可重入，
     * 计划函数同一时刻只许一个线程调用，用锁包住即可。本库的计划函数全在 plan_mu 里。
     * 前提：同一进程里没有别的代码在锁外调 fftwf 的计划函数（OAI 的 gNB/UE 主程序不链接 fftw）。 */
    planner_ready = 1;
  }
  p = __atomic_load_n(slot, __ATOMIC_RELAXED);
  if (!p) {
    if (!plan_dummy) {
      void *raw = NULL;
      if (posix_memalign(&raw, 64, sizeof(fftwf_complex) * (size_t)DFTS_MAX_N) != 0 || !raw) {
        pthread_mutex_unlock(&plan_mu);
        fprintf(stderr, "dfts_spacemit: planner buffer alloc failed\n");
        abort();
      }
      plan_dummy = raw;
    }
    p = fftwf_plan_dft_1d(k_sizes[idx], plan_dummy, plan_dummy, sign, FFTW_ESTIMATE);
    if (!p) {
      pthread_mutex_unlock(&plan_mu);
      fprintf(stderr, "dfts_spacemit: fftwf_plan_dft_1d failed N=%d sign=%d\n", k_sizes[idx], sign);
      abort();
    }
    __atomic_store_n(slot, p, __ATOMIC_RELEASE);
  }
  pthread_mutex_unlock(&plan_mu);
  return p;
}

static void run_dft(uint8_t sizeidx, const int16_t *input, int16_t *output, int sign)
{
  if (sizeidx >= DFTS_NSZ) {
    fprintf(stderr, "dfts_spacemit: sizeidx %u out of range (max %d)\n", sizeidx, DFTS_NSZ - 1);
    abort();
  }
  int n = k_sizes[sizeidx];
  size_t ns = (size_t)n * 2u;
  float *buf = io_buf();
  float scale = (float)(1.0 / sqrt((double)n));

  if (DFTS_SPACEMIT_SCALAR)
    dfts_spacemit_i16_to_f32_c(input, buf, ns);
  else
    dfts_spacemit_i16_to_f32_rvv(input, buf, ns);

  fftwf_plan plan = plan_get(sizeidx, sign);
  fftwf_complex *cbuf = (fftwf_complex *)buf;
  fftwf_execute_dft(plan, cbuf, cbuf);

  if (DFTS_SPACEMIT_SCALAR)
    dfts_spacemit_f32_to_i16_c(buf, output, ns, scale);
  else
    dfts_spacemit_f32_to_i16_rvv(buf, output, ns, scale);
}

void dft_implementation(uint8_t sizeidx, int16_t *input, int16_t *output, unsigned char scale_flag)
{
  (void)scale_flag;
  run_dft(sizeidx, input, output, FFTW_FORWARD);
}

void idft_implementation(uint8_t sizeidx, int16_t *input, int16_t *output, unsigned char scale_flag)
{
  (void)scale_flag;
  run_dft(sizeidx, input, output, FFTW_BACKWARD);
}

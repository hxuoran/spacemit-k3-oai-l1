/*
 * RVV roofline probe for SpacemiT K3 (X100 VLEN=256 / A100 VLEN=1024).
 *   gcc -O3 -march=rv64gcv_zvl256b -o /tmp/roofline_rvv_bench roofline_rvv_bench.c
 *   /tmp/roofline_rvv_bench          # A100 via HMP
 *   /tmp/roofline_rvv_bench x100
 */
#define _GNU_SOURCE
#include <riscv_vector.h>
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static inline uint64_t nsec_now(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static int bind_a100(int only_cpu)
{
  char buf[32];
  int n = snprintf(buf, sizeof(buf), "%d", (int)getpid());
  int fd = open("/proc/set_ai_thread", O_WRONLY);
  if (fd < 0)
    return -1;
  if (write(fd, buf, (size_t)n) < 0) {
    close(fd);
    return -1;
  }
  close(fd);
  cpu_set_t set;
  CPU_ZERO(&set);
  if (only_cpu >= 8 && only_cpu < 16) {
    CPU_SET(only_cpu, &set);
  } else {
    for (int c = 8; c < 16; c++)
      CPU_SET(c, &set);
  }
  return sched_setaffinity(0, sizeof(set), &set);
}

static uint64_t vlen_bits(void)
{
  uint64_t vlenb;
  __asm__ volatile("csrr %0, vlenb" : "=r"(vlenb));
  return vlenb * 8;
}

static void *xalign(size_t n, size_t align)
{
  void *p = NULL;
  if (posix_memalign(&p, align, n) != 0)
    return NULL;
  return p;
}

/* Register-only FP32 FMA, LMUL=1. */
static void bench_fma_reg(uint64_t iters, float *sink_out, double *ns, double *gflops)
{
  size_t vl = __riscv_vsetvlmax_e32m1();
  vfloat32m1_t va = __riscv_vfmv_v_f_f32m1(1.0f, vl);
  vfloat32m1_t vb = __riscv_vfmv_v_f_f32m1(1.0f, vl);
  vfloat32m1_t vc = __riscv_vfmv_v_f_f32m1(1.0f, vl);

  uint64_t t0 = nsec_now();
  for (uint64_t i = 0; i < iters; i++) {
    vc = __riscv_vfmacc_vv_f32m1(vc, va, vb, vl);
    vc = __riscv_vfmacc_vv_f32m1(vc, va, vb, vl);
    vc = __riscv_vfmacc_vv_f32m1(vc, va, vb, vl);
    vc = __riscv_vfmacc_vv_f32m1(vc, va, vb, vl);
    vc = __riscv_vfmacc_vv_f32m1(vc, va, vb, vl);
    vc = __riscv_vfmacc_vv_f32m1(vc, va, vb, vl);
    vc = __riscv_vfmacc_vv_f32m1(vc, va, vb, vl);
    vc = __riscv_vfmacc_vv_f32m1(vc, va, vb, vl);
  }
  uint64_t t1 = nsec_now();

  *sink_out = __riscv_vfmv_f_s_f32m1_f32(vc);
  *ns = (double)(t1 - t0);
  double flops = (double)iters * 8.0 * (double)vl * 2.0;
  *gflops = flops / (*ns * 1e-9) / 1e9;
}

/* Streaming AXPY y = a*x + y ; traffic 12 B / 2 FLOP */
static void bench_axpy(float *x, float *y, size_t n, float a, uint64_t reps, double *ns,
                       double *gflops, double *gbs)
{
  uint64_t t0 = nsec_now();
  for (uint64_t r = 0; r < reps; r++) {
    size_t i = 0;
    while (i < n) {
      size_t vl = __riscv_vsetvl_e32m8(n - i);
      vfloat32m8_t vx = __riscv_vle32_v_f32m8(x + i, vl);
      vfloat32m8_t vy = __riscv_vle32_v_f32m8(y + i, vl);
      vy = __riscv_vfmacc_vf_f32m8(vy, a, vx, vl);
      __riscv_vse32_v_f32m8(y + i, vy, vl);
      i += vl;
    }
  }
  uint64_t t1 = nsec_now();
  *ns = (double)(t1 - t0);
  double flops = (double)reps * (double)n * 2.0;
  double bytes = (double)reps * (double)n * 12.0;
  *gflops = flops / (*ns * 1e-9) / 1e9;
  *gbs = bytes / (*ns * 1e-9) / 1e9;
}

static void bench_memcpy_rvv(uint8_t *dst, const uint8_t *src, size_t nbytes, uint64_t reps,
                             double *ns, double *gbs)
{
  uint64_t t0 = nsec_now();
  for (uint64_t r = 0; r < reps; r++) {
    size_t i = 0;
    while (i < nbytes) {
      size_t vl = __riscv_vsetvl_e8m8(nbytes - i);
      vuint8m8_t v = __riscv_vle8_v_u8m8(src + i, vl);
      __riscv_vse8_v_u8m8(dst + i, v, vl);
      i += vl;
    }
  }
  uint64_t t1 = nsec_now();
  *ns = (double)(t1 - t0);
  double bytes = (double)reps * (double)nbytes * 2.0;
  *gbs = bytes / (*ns * 1e-9) / 1e9;
}

/* Same AXPY walk but 8 FMAs per loaded element → higher AI over cache hits */
static void bench_axpy_x8(float *x, float *y, size_t n, float a, uint64_t reps, double *ns,
                          double *gflops, double *gbs)
{
  uint64_t t0 = nsec_now();
  for (uint64_t r = 0; r < reps; r++) {
    size_t i = 0;
    while (i < n) {
      size_t vl = __riscv_vsetvl_e32m8(n - i);
      vfloat32m8_t vx = __riscv_vle32_v_f32m8(x + i, vl);
      vfloat32m8_t vy = __riscv_vle32_v_f32m8(y + i, vl);
      vy = __riscv_vfmacc_vf_f32m8(vy, a, vx, vl);
      vy = __riscv_vfmacc_vf_f32m8(vy, a, vx, vl);
      vy = __riscv_vfmacc_vf_f32m8(vy, a, vx, vl);
      vy = __riscv_vfmacc_vf_f32m8(vy, a, vx, vl);
      vy = __riscv_vfmacc_vf_f32m8(vy, a, vx, vl);
      vy = __riscv_vfmacc_vf_f32m8(vy, a, vx, vl);
      vy = __riscv_vfmacc_vf_f32m8(vy, a, vx, vl);
      vy = __riscv_vfmacc_vf_f32m8(vy, a, vx, vl);
      __riscv_vse32_v_f32m8(y + i, vy, vl);
      i += vl;
    }
  }
  uint64_t t1 = nsec_now();
  *ns = (double)(t1 - t0);
  double flops = (double)reps * (double)n * 16.0;
  double bytes = (double)reps * (double)n * 12.0;
  *gflops = flops / (*ns * 1e-9) / 1e9;
  *gbs = bytes / (*ns * 1e-9) / 1e9;
}

int main(int argc, char **argv)
{
  int want_a100 = 1;
  int a100_cpu = -1; /* -1 => all 8-15 */
  if (argc > 1 && strcmp(argv[1], "x100") == 0)
    want_a100 = 0;
  else if (argc > 1 && strcmp(argv[1], "1") == 0)
    a100_cpu = 8;
  else if (argc > 1 && strncmp(argv[1], "cpu", 3) == 0)
    a100_cpu = atoi(argv[1] + 3);

  printf("start want_a100=%d a100_cpu=%d\n", want_a100, a100_cpu);
  fflush(stdout);

  if (want_a100) {
    if (bind_a100(a100_cpu) != 0) {
      perror("bind_a100");
      return 1;
    }
  } else {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(0, &set);
    sched_setaffinity(0, sizeof(set), &set);
  }

  cpu_set_t cur;
  CPU_ZERO(&cur);
  sched_getaffinity(0, sizeof(cur), &cur);
  printf("affinity:");
  for (int c = 0; c < 16; c++)
    if (CPU_ISSET(c, &cur))
      printf(" %d", c);
  printf("\nVLEN=%llu\n", (unsigned long long)vlen_bits());
  fflush(stdout);

  float sink = 0.f;
  double ns, gflops, gbs;

  bench_fma_reg(2000, &sink, &ns, &gflops);
  uint64_t iters = 300000;
  bench_fma_reg(iters, &sink, &ns, &gflops);
  size_t vl = __riscv_vsetvlmax_e32m1();
  double freq_hz_guess = want_a100 ? 1.8e9 : 2.2e9;
  double cyc_per = (ns * 1e-9 * freq_hz_guess) / ((double)iters * 8.0);
  printf("\n[reg_fma_fp32_m1] sink=%g vl=%zu\n", sink, vl);
  printf("  gflops=%.2f  approx_cyc/vfmacc=%.2f (freq_guess=%.2fGHz)\n", gflops, cyc_per,
         freq_hz_guess / 1e9);

  const size_t n_big = (64u << 20) / sizeof(float);
  float *x = xalign(n_big * sizeof(float), 128);
  float *y = xalign(n_big * sizeof(float), 128);
  uint8_t *d = xalign(64u << 20, 128);
  uint8_t *s = xalign(64u << 20, 128);
  if (!x || !y || !d || !s) {
    perror("alloc");
    return 1;
  }
  for (size_t i = 0; i < n_big; i++) {
    x[i] = 1.f;
    y[i] = 1.f;
  }
  memset(s, 1, 64u << 20);

  bench_axpy(x, y, n_big, 1.0001f, 1, &ns, &gflops, &gbs);
  bench_axpy(x, y, n_big, 1.0001f, 4, &ns, &gflops, &gbs);
  printf("\n[axpy_stream_fp32] n=%zu (~64MiB elems, 4 reps)\n", n_big);
  printf("  gflops=%.2f  gbs=%.2f  AI=0.167\n", gflops, gbs);
  printf("  DRAM51_cap=%.2f GFLOP/s\n", 51.0 * (2.0 / 12.0));

  bench_memcpy_rvv(d, s, 64u << 20, 1, &ns, &gbs);
  bench_memcpy_rvv(d, s, 64u << 20, 6, &ns, &gbs);
  printf("\n[memcpy_rvv] 64MiB x6  gbs=%.2f (R+W)\n", gbs);

  const size_t n_l1 = 4096;
  float *xl = xalign(n_l1 * sizeof(float), 128);
  float *yl = xalign(n_l1 * sizeof(float), 128);
  for (size_t i = 0; i < n_l1; i++) {
    xl[i] = 1.f;
    yl[i] = 1.f;
  }
  bench_axpy_x8(xl, yl, n_l1, 1.0001f, 2000, &ns, &gflops, &gbs);
  bench_axpy_x8(xl, yl, n_l1, 1.0001f, 400000, &ns, &gflops, &gbs);
  printf("\n[l1_axpy_x8fma] n=%zu (~16KiB)\n", n_l1);
  printf("  gflops=%.2f  nominal_gbs=%.2f\n", gflops, gbs);

  double reg = 0, stream = 0;
  /* re-print helper using last stream/reg from above variables still in scope:
   * regenerate quick ratio from last measured values stored in locals — keep last */
  printf("\n=== wall check ===\n");
  printf("If memcpy/axpy GB/s is near DRAM peak (~30-51) AND\n");
  printf("stream GFLOP/s << reg GFLOP/s, bandwidth wall is binding.\n");

  free(x);
  free(y);
  free(d);
  free(s);
  free(xl);
  free(yl);
  (void)reg;
  (void)stream;
  (void)errno;
  return 0;
}

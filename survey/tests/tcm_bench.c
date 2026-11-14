// K3 TCM (/dev/tcm, 8 x 384 KiB on-chip SRAM) vs ordinary cached memory, RVV e8m4 copies.
// Question: can the LDPC message buffers (316*384 = 121344 B each for BG1 Z=384) live in
// TCM so that A100 stops losing on memory movement (cn2bn / bn2cn)?
// build: gcc -O3 -march=rv64gcv_zvl256b tcm_bench.c -o tcm_bench
#define _GNU_SOURCE
#include <fcntl.h>
#include <riscv_vector.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define TCM_SIZE 0x300000
#define TCM_BLK 0x60000
#define TCM_NBLK 8

static double now(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec * 1e-9;
}

static void cp(int8_t *d, const int8_t *s, size_t n)
{
  while (n) {
    size_t vl = __riscv_vsetvl_e8m4(n);
    __riscv_vse8_v_i8m4(d, __riscv_vle8_v_i8m4(s, vl), vl);
    d += vl;
    s += vl;
    n -= vl;
  }
}

static uint8_t rd(const int8_t *s, size_t n)
{
  size_t vlmax = __riscv_vsetvlmax_e8m4();
  vint8m4_t acc = __riscv_vmv_v_x_i8m4(0, vlmax);
  while (n >= vlmax) {
    acc = __riscv_vxor_vv_i8m4(acc, __riscv_vle8_v_i8m4(s, vlmax), vlmax);
    s += vlmax;
    n -= vlmax;
  }
  vint8m1_t r = __riscv_vredxor_vs_i8m4_i8m1(acc, __riscv_vmv_v_x_i8m1(0, __riscv_vsetvlmax_e8m1()), vlmax);
  return (uint8_t)__riscv_vmv_x_s_i8m1_i8(r);
}

static double bench_cp(int8_t *d, const int8_t *s, size_t n)
{
  for (int i = 0; i < 8; i++)
    cp(d, s, n);
  long reps = 0;
  double t0 = now(), t1;
  do {
    for (int i = 0; i < 16; i++)
      cp(d, s, n);
    reps += 16;
    t1 = now();
  } while (t1 - t0 < 0.12);
  return (double)n * reps / (t1 - t0) / 1e9;
}

static volatile uint8_t sink;
static double bench_rd(const int8_t *s, size_t n)
{
  for (int i = 0; i < 8; i++)
    sink ^= rd(s, n);
  long reps = 0;
  double t0 = now(), t1;
  do {
    for (int i = 0; i < 16; i++)
      sink ^= rd(s, n);
    reps += 16;
    t1 = now();
  } while (t1 - t0 < 0.12);
  return (double)n * reps / (t1 - t0) / 1e9;
}

int main(void)
{
  static const size_t sizes[] = {16384, 121344};
  int cpu = sched_getcpu();
  printf("cpu=%d vlenb=%zu e8m4_vlmax=%zu\n", cpu, __riscv_vsetvlmax_e8m1(), __riscv_vsetvlmax_e8m4());

  int8_t *ha, *hb;
  if (posix_memalign((void **)&ha, 4096, 2 * 131072) || posix_memalign((void **)&hb, 4096, 2 * 131072))
    return 1;
  for (size_t i = 0; i < 2 * 131072; i++) {
    ha[i] = (int8_t)(i * 7 + 3);
    hb[i] = 0;
  }

  for (unsigned k = 0; k < 2; k++) {
    size_t n = sizes[k];
    printf("[heap] n=%6zu  copy heap->heap %.2f GB/s   read %.2f GB/s\n", n, bench_cp(hb, ha, n), bench_rd(ha, n));
  }

  // TCM is A100-only. On an X100 core (VLEN=256) the same mapping is NOT the TCM:
  // measured on k3 2026-11-14, writes read back wrong at 0.01 GB/s. Never touch it from X100.
  if (__riscv_vsetvlmax_e8m1() < 128) {
    printf("not an A100 core (vlenb=%zu): skipping /dev/tcm\n", __riscv_vsetvlmax_e8m1());
    return 0;
  }

  int fd = open("/dev/tcm", O_RDWR);
  if (fd < 0) {
    perror("open /dev/tcm");
    return 0;
  }
  int8_t *tcm = mmap(NULL, TCM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (tcm == MAP_FAILED) {
    perror("mmap /dev/tcm");
    return 0;
  }
  for (int b = 0; b < TCM_NBLK; b++) {
    int8_t *t0 = tcm + (size_t)b * TCM_BLK;
    for (unsigned k = 0; k < 2; k++) {
      size_t n = sizes[k];
      int8_t *t1 = t0 + 131072; // second buffer inside the same 384 KiB block
      double h2t = bench_cp(t0, ha, n);
      int ok = memcmp(t0, ha, n) == 0;
      double t2t = bench_cp(t1, t0, n);
      ok &= memcmp(t1, ha, n) == 0;
      double t2h = bench_cp(hb, t1, n);
      ok &= memcmp(hb, ha, n) == 0;
      double r = bench_rd(t0, n);
      printf("[tcm blk%d] n=%6zu  heap->tcm %.2f  tcm->tcm %.2f  tcm->heap %.2f  read %.2f GB/s  data_ok=%d\n",
             b, n, h2t, t2t, t2h, r, ok);
    }
  }
  munmap(tcm, TCM_SIZE);
  close(fd);
  return 0;
}

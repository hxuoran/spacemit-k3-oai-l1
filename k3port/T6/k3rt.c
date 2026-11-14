/*
 * libk3rt 主体。必须用 -march=rv64gc 编译，不能带 V，不能和 k3rt_rvv.c 做 LTO。
 * 作者机器：HXTJThinkPad，2026-11-14。已写，未编译，未运行。
 *
 * 进入 A100 之前，本文件不能执行向量指令，也不能调用可能走 RVV ifunc 的
 * memcpy / memset / strlen / snprintf。登记路径只用 syscall() 和手写的字节循环。
 * 第一条向量指令是绑核成功之后对 k3rt_rvv_vlenb() 的调用，那个函数在 k3rt_rvv.c。
 */
#define _GNU_SOURCE
#include "k3rt.h"

#if defined(__riscv_v)
#error "k3rt.c must be compiled without the V extension (-march=rv64gc)"
#endif

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#if !defined(SYS_gettid) || !defined(SYS_openat) || !defined(SYS_write) || \
    !defined(SYS_close) || !defined(SYS_sched_setaffinity) ||              \
    !defined(SYS_sched_getaffinity) || !defined(SYS_getcpu)
#error "required SYS_* macro missing; do not invent syscall numbers"
#endif

/* glibc 的 cpu_set_t 是 1024 位 = 128 字节。k3 上 a100_exec.py 调用的 taskset
 * 用的就是这个宽度，并且成功把进程放到了 cpu 8–15。这里沿用 128，不另造宽度。
 */
enum { K3RT_CPUSET_BYTES = 128 };

/* TCM 布局，只抄已经在 k3 上用过的数字，没有 ioctl：
 *   survey/tests/tcm_bench.c  TCM_SIZE 0x300000、TCM_BLK 0x60000、TCM_NBLK 8
 *   同文件 open("/dev/tcm", O_RDWR) 与
 *   mmap(NULL, TCM_SIZE, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0)
 *   survey/k3_probe2_20261114.txt：
 *   "tcm 0.tcm: direct mmap phys 0x0 size 0x300000 block_size 0x60000 block_num 8"
 * 核对：任务卡与 STRATEGY_261114 2.2。cpu 8 的快块是 0 和 1，cpu 12 的快块是 4 和 5，
 * 所以核对 p（cpu 8+2p 与 9+2p）使用块 2p 与 2p+1，窗口 2*0x60000 = 0xC0000。
 */
enum {
  K3RT_TCM_MAP_SIZE = 0x300000,
  K3RT_TCM_BLOCK_SIZE = 0x60000,
  K3RT_TCM_BLOCK_NUM = 8,
  K3RT_TCM_PAIR_SIZE = 0xC0000,
  K3RT_TCM_GRANULE = 64,
  K3RT_TCM_NGRANULE = 12288,
  K3RT_TCM_BITWORDS = 192,
  K3RT_TCM_MAX_REC = 256
};

_Static_assert(K3RT_TCM_BLOCK_SIZE * K3RT_TCM_BLOCK_NUM == K3RT_TCM_MAP_SIZE,
               "tcm map size");
_Static_assert(K3RT_TCM_BLOCK_SIZE * 2 == K3RT_TCM_PAIR_SIZE, "tcm pair size");
_Static_assert(K3RT_TCM_NGRANULE == K3RT_TCM_PAIR_SIZE / K3RT_TCM_GRANULE,
               "tcm granules");
_Static_assert(K3RT_TCM_BITWORDS * 64 == K3RT_TCM_NGRANULE, "tcm bitmap");

enum { K3RT_Q = 64, K3RT_MAX_THREADS = 16 };

static const char k_ai_path[] = "/proc/set_ai_thread";
static const char k_tcm_path[] = "/dev/tcm";

static __thread int tls_cluster;
static __thread int tls_errno_saved;
/* 本线程经本库执行过向量操作。只在本文件里读写，k3rt_rvv.c 通过
 * k3rt_note_vector_used() 来置位。置位本身是普通存储，不是向量指令。
 */
static __thread int tls_vector_used;

static unsigned long long g_tcm_open_calls;
static unsigned long long g_tcm_mmap_calls;
static unsigned long long g_tcm_reject_calls;
static unsigned long long g_ai_write_calls;
static unsigned long long g_a100_enter_ok;

static int g_tcm_fd = -1;
static int g_map_state; /* 0 未尝试，1 成功，-1 失败且不再试 */
static unsigned char *g_map;
static pthread_mutex_t g_map_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_pair_mu[4] = {
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER};

struct tcm_rec {
  uint32_t granule;
  uint32_t ng;
  int live;
};

static struct tcm_rec g_rec[4][K3RT_TCM_MAX_REC];
static uint64_t g_bits[4][K3RT_TCM_BITWORDS];
static int g_live[4];
static long g_owner[4];

struct k3rt_task {
  k3rt_task_fn fn;
  void *arg;
};

struct k3rt_worker {
  pthread_t thread;
  struct k3rt_pool *pool;
  uint32_t cpu_spec;
  int cluster;
  int enter_rc;
  int ready;
  int started;
};

struct k3rt_pool {
  int cluster;
  int mode;
  int nthreads;
  int stop;
  int mu_ok;
  int cond_ok;
  struct k3rt_worker *workers;
  struct k3rt_task q[K3RT_Q];
  unsigned head;
  unsigned tail;
  unsigned count;
  unsigned submitted;
  unsigned completed;
  unsigned submitted_seen;
  unsigned completed_seen;
  pthread_mutex_t mu;
  pthread_cond_t has_task;
  pthread_cond_t has_space;
  pthread_cond_t progressed;
};

static int fail_err(int err, int ern) {
  tls_errno_saved = ern;
  return err;
}

static long rv_sys(long nr, long a0, long a1, long a2, long a3, long a4, long a5) {
  long r = syscall(nr, a0, a1, a2, a3, a4, a5);
  if (r == -1) {
    tls_errno_saved = errno;
    return -1;
  }
  tls_errno_saved = 0;
  return r;
}

/* 与 spacemit_hmp.c 的 getenv("SPACEMIT_NO_HMP") 同一规则，但不调用 getenv，
 * 避免 libc 的 strlen。首字符为空或 '0' 时不跳过。
 */
static int env_no_hmp(void) {
  extern char **environ;
  static const char key[] = "SPACEMIT_NO_HMP=";
  char **env = environ;
  unsigned klen = 0;
  if (!env)
    return 0;
  while (key[klen] != 0)
    klen++;
  for (; *env; env++) {
    const char *s = *env;
    unsigned i = 0;
    while (i < klen && s[i] == key[i])
      i++;
    if (i != klen)
      continue;
    if (s[i] == 0 || s[i] == '0')
      return 0;
    return 1;
  }
  return 0;
}

static int format_u(char *dst, unsigned long v) {
  char tmp[20];
  int n = 0;
  int i;
  if (v == 0) {
    dst[0] = '0';
    return 1;
  }
  while (v > 0 && n < (int)sizeof(tmp)) {
    tmp[n++] = (char)('0' + (v % 10ul));
    v /= 10ul;
  }
  for (i = 0; i < n; i++)
    dst[i] = tmp[n - 1 - i];
  return n;
}

__attribute__((optimize("no-tree-loop-distribute-patterns")))
static void mask_clear(unsigned char *m) {
  int i;
  for (i = 0; i < K3RT_CPUSET_BYTES; i++)
    m[i] = 0;
}

/* 小端 cpu 掩码：bit cpu 落在字节 cpu/8 的 (cpu%8) 位。与 glibc __CPU_SET 一致。
 * 不用 CPU_ZERO / CPU_SET，那些宏是 __builtin_memset。
 */
static void mask_set(unsigned char *m, int cpu) {
  m[cpu / 8] = (unsigned char)(m[cpu / 8] | (unsigned char)(1u << (cpu % 8)));
}

/* 任务卡里的“是不是 K3”是这个文件在不在，不是能不能写。
 * 用 stat，不用 open。写入是否成功由 enter_a100 的 openat 单独判断。
 */
static int proc_ai_exists(void) {
  struct stat st;
  return stat(k_ai_path, &st) == 0;
}

/* 写调用线程的 gettid()，十进制、不带换行，与 spacemit_hmp.c 的格式相同。
 * 2026-11-14 09:43，k3 内核 6.18.3：新建 pthread 写自己的 TID 后可以进 cpu 8–15。
 * 不要改成别的编号。
 */
static int write_ai_tid(void) {
  long tid = rv_sys(SYS_gettid, 0, 0, 0, 0, 0, 0);
  char buf[20];
  int n;
  long fd;
  long wr;
  int werr;
  if (tid <= 0)
    return K3RT_ERR_SYS;
  n = format_u(buf, (unsigned long)tid);
  fd = rv_sys(SYS_openat, (long)AT_FDCWD, (long)(uintptr_t)k_ai_path,
              (long)O_WRONLY, 0, 0, 0);
  if (fd < 0) {
    if (tls_errno_saved == ENOENT)
      return K3RT_ERR_UNSUPPORTED;
    return K3RT_ERR_SYS;
  }
  __atomic_fetch_add(&g_ai_write_calls, 1, __ATOMIC_RELAXED);
  wr = rv_sys(SYS_write, fd, (long)(uintptr_t)buf, (long)n, 0, 0, 0);
  werr = tls_errno_saved;
  rv_sys(SYS_close, fd, 0, 0, 0, 0, 0);
  if (wr < 0) {
    tls_errno_saved = werr;
    return K3RT_ERR_SYS;
  }
  if (wr != (long)n)
    return fail_err(K3RT_ERR_SYS, EIO);
  return K3RT_OK;
}

static int affinity_get(unsigned char *m) {
  long r;
  mask_clear(m);
  r = rv_sys(SYS_sched_getaffinity, 0, (long)K3RT_CPUSET_BYTES,
             (long)(uintptr_t)m, 0, 0, 0);
  if (r < 0)
    return K3RT_ERR_SYS;
  return K3RT_OK;
}

static int affinity_set(const unsigned char *m) {
  long r = rv_sys(SYS_sched_setaffinity, 0, (long)K3RT_CPUSET_BYTES,
                  (long)(uintptr_t)m, 0, 0, 0);
  if (r < 0)
    return K3RT_ERR_SYS;
  return K3RT_OK;
}

static int parse_cpus(uint32_t spec, int *cpus, int *n_out, int lo, int hi) {
  int n = 0;
  int c;
  if (spec & K3RT_CPU_MASK_FLAG) {
    uint32_t m = spec & 0xFFFFu;
    if ((spec & ~0x1FFFFu) != 0u)
      return K3RT_ERR_INVAL;
    for (c = 0; c < 16; c++) {
      if ((m & (1u << c)) == 0u)
        continue;
      if (c < lo || c > hi)
        return K3RT_ERR_INVAL;
      cpus[n++] = c;
    }
    if (n == 0)
      return K3RT_ERR_INVAL;
    *n_out = n;
    return K3RT_OK;
  }
  if (spec > 15u)
    return K3RT_ERR_INVAL;
  if ((int)spec < lo || (int)spec > hi)
    return K3RT_ERR_INVAL;
  cpus[0] = (int)spec;
  *n_out = 1;
  return K3RT_OK;
}

static int cpu_in_list(const int *cpus, int n, int cpu) {
  int i;
  for (i = 0; i < n; i++) {
    if (cpus[i] == cpu)
      return 1;
  }
  return 0;
}

int k3rt_last_errno(void) { return tls_errno_saved; }

int k3rt_thread_cluster(void) { return tls_cluster; }

int k3rt_current_cpu(void) {
  unsigned int cpu = 0;
  unsigned int node = 0;
  long r = rv_sys(SYS_getcpu, (long)(uintptr_t)&cpu, (long)(uintptr_t)&node, 0,
                  0, 0, 0);
  if (r < 0)
    return -1;
  return (int)cpu;
}

const char *k3rt_strerror(int err) {
  switch (err) {
  case K3RT_OK:
    return "成功";
  case K3RT_ERR_INVAL:
    return "参数无效";
  case K3RT_ERR_UNSUPPORTED:
    return "不是 K3 或没有 /proc/set_ai_thread";
  case K3RT_ERR_SYS:
    return "系统调用失败";
  case K3RT_ERR_AFFINITY:
    return "绑核失败";
  case K3RT_ERR_VECTOR_ALREADY:
    return "向量单元已经启用，A100 登记被拒绝";
  case K3RT_ERR_CPU_CHECK:
    return "绑核后当前 CPU 不在目标集合";
  case K3RT_ERR_VLEN:
    return "vlenb 与目标核类不符";
  case K3RT_ERR_TCM_NOT_A100:
    return "只有已进入 A100 的线程才能使用 TCM";
  case K3RT_ERR_TCM_MAP:
    return "TCM 映射失败";
  case K3RT_ERR_NOMEM:
    return "TCM 空间不足";
  case K3RT_ERR_NO_HMP:
    return "SPACEMIT_NO_HMP 禁止进入 A100";
  case K3RT_ERR_POOL:
    return "线程池启动失败";
  case K3RT_ERR_TCM_BUSY:
    return "该核对的 TCM 已有使用者";
  case K3RT_ERR_STATE:
    return "线程状态不允许这次迁移";
  case K3RT_ERR_VECTOR_USED:
    return "本线程已通过 libk3rt 使用过向量指令，拒绝进入 A100";
  default:
    return "未知 k3rt 错误";
  }
}

void k3rt_note_vector_used(void) { tls_vector_used = 1; }

__attribute__((noinline))
int k3rt_thread_enter_a100(uint32_t cpu_or_mask) {
  int cpus[16];
  int ncpus = 0;
  int pr;
  int cpu_now;
  int already;
  unsigned char neu[K3RT_CPUSET_BYTES];
  unsigned char old[K3RT_CPUSET_BYTES];
  int i;
  int cpu2;
  size_t vb;

  /* 库自己知道的向量使用。k3 6.18.3（2026-11-14）不会因为线程已经执行过
   * 向量指令而拒绝登记，所以必须在写 proc 和改亲和性之前自己返回。
   * 挡不住调用方在库外用过的向量指令。
   */
  if (tls_vector_used)
    return fail_err(K3RT_ERR_VECTOR_USED, EALREADY);

  pr = parse_cpus(cpu_or_mask, cpus, &ncpus, 8, 15);
  if (pr != K3RT_OK)
    return fail_err(pr, EINVAL);

  cpu_now = k3rt_current_cpu();
  if (cpu_now < 0)
    return K3RT_ERR_SYS;
  already = (cpu_now >= 8 && cpu_now <= 15);

  /* 已经在 A100 上就不要再写 /proc/set_ai_thread。2026-11-14 09:43 的实测里，
   * 第一次成功登记也会打印 “vector has been enabled already!!!”，这条消息
   * 不代表失败。第二次写入没有测过，仍然不写。
   */
  if (!already) {
    if (env_no_hmp())
      return fail_err(K3RT_ERR_NO_HMP, EAGAIN);
    pr = write_ai_tid();
    if (pr != K3RT_OK)
      return pr;
  }

  mask_clear(neu);
  for (i = 0; i < ncpus; i++)
    mask_set(neu, cpus[i]);
  if (affinity_get(old) != K3RT_OK)
    return K3RT_ERR_SYS;
  if (affinity_set(neu) != K3RT_OK) {
    if (!already && tls_errno_saved == EINVAL)
      return K3RT_ERR_VECTOR_ALREADY;
    return K3RT_ERR_AFFINITY;
  }

  cpu2 = k3rt_current_cpu();
  if (cpu2 < 8 || cpu2 > 15 || !cpu_in_list(cpus, ncpus, cpu2)) {
    /* 还没有读 vlenb，向量单元不应被本函数打开，可以回到原来的亲和性。 */
    if (!already)
      affinity_set(old);
    return K3RT_ERR_CPU_CHECK;
  }

  /* 此调用之前，本函数没有向量指令。k3rt_rvv_vlenb 是第一条。 */
  __asm__ volatile("" ::: "memory");
  vb = k3rt_rvv_vlenb();
  if (vb != (size_t)K3RT_VLENB_A100)
    return K3RT_ERR_VLEN;
  tls_cluster = K3RT_CLUSTER_A100;
  __atomic_fetch_add(&g_a100_enter_ok, 1, __ATOMIC_RELAXED);
  return K3RT_OK;
}

__attribute__((noinline))
int k3rt_thread_enter_x100(uint32_t cpu_or_mask) {
  int cpus[16];
  int ncpus = 0;
  int pr;
  int cpu_now;
  unsigned char neu[K3RT_CPUSET_BYTES];
  int i;
  int cpu2;
  size_t vb;

  /* 不是 K3 时不要绑核，也不要读 vlenb（没有 V 时 csrr 会 SIGILL）。 */
  if (!proc_ai_exists())
    return K3RT_ERR_UNSUPPORTED;

  pr = parse_cpus(cpu_or_mask, cpus, &ncpus, 0, 7);
  if (pr != K3RT_OK)
    return fail_err(pr, EINVAL);

  cpu_now = k3rt_current_cpu();
  if (cpu_now < 0)
    return K3RT_ERR_SYS;
  /* 已经在 A100 上跑过向量指令再迁回 X100 会损坏向量上下文
   * （NOTES_261111_feasibility.md 第 6 节）。拒绝，不迁移。
   */
  if (cpu_now >= 8 || tls_cluster == K3RT_CLUSTER_A100)
    return K3RT_ERR_STATE;

  mask_clear(neu);
  for (i = 0; i < ncpus; i++)
    mask_set(neu, cpus[i]);
  if (affinity_set(neu) != K3RT_OK)
    return K3RT_ERR_AFFINITY;

  cpu2 = k3rt_current_cpu();
  if (cpu2 < 0 || cpu2 > 7 || !cpu_in_list(cpus, ncpus, cpu2))
    return K3RT_ERR_CPU_CHECK;

  __asm__ volatile("" ::: "memory");
  vb = k3rt_rvv_vlenb();
  if (vb != (size_t)K3RT_VLENB_X100)
    return K3RT_ERR_VLEN;
  tls_cluster = K3RT_CLUSTER_X100;
  return K3RT_OK;
}

static int hwcap_has_v(void) {
  unsigned long hw = getauxval(AT_HWCAP);
  /* Linux RISC-V ABI：V 在 AT_HWCAP 的 ('V'-'A') 位。不是 K3 的 ioctl。 */
  return (hw & (1ul << ('V' - 'A'))) != 0ul;
}

static int parse_online(const char *s, int *out, int cap) {
  int n = 0;
  const char *p = s;
  while (*p && n < cap) {
    int a = 0;
    int b = 0;
    int c;
    if (*p < '0' || *p > '9') {
      p++;
      continue;
    }
    while (*p >= '0' && *p <= '9') {
      a = a * 10 + (*p - '0');
      p++;
    }
    b = a;
    if (*p == '-') {
      p++;
      b = 0;
      while (*p >= '0' && *p <= '9') {
        b = b * 10 + (*p - '0');
        p++;
      }
    }
    if (b < a)
      b = a;
    for (c = a; c <= b && n < cap; c++)
      out[n++] = c;
    if (*p == ',')
      p++;
  }
  return n;
}

__attribute__((optimize("no-tree-loop-distribute-patterns")))
static void bytes_clear(void *p, size_t n) {
  unsigned char *b = (unsigned char *)p;
  size_t i;
  for (i = 0; i < n; i++)
    b[i] = 0;
}

int k3rt_probe(k3rt_info_t *out, int read_vlenb) {
  char buf[256];
  int fd;
  int nread = 0;
  struct stat st;
  int i;
  if (!out)
    return K3RT_ERR_INVAL;
  bytes_clear(out, sizeof(*out));
  out->current_cpu = -1;
  out->is_k3 = proc_ai_exists();
  out->no_hmp_env = env_no_hmp();
  out->current_cpu = k3rt_current_cpu();

  /* 对 /dev/tcm 只做 stat。不要在这里 open。 */
  if (stat(k_tcm_path, &st) == 0)
    out->tcm_node = S_ISCHR(st.st_mode) ? 1 : -1;
  else if (errno == ENOENT)
    out->tcm_node = 0;
  else
    out->tcm_node = -1;

  fd = open("/sys/devices/system/cpu/online", O_RDONLY);
  if (fd >= 0) {
    while (nread < (int)sizeof(buf) - 1) {
      ssize_t r = read(fd, buf + nread, sizeof(buf) - 1 - (size_t)nread);
      if (r == 0)
        break;
      if (r < 0) {
        nread = 0;
        break;
      }
      nread += (int)r;
    }
    close(fd);
    buf[nread] = 0;
    if (nread > 0)
      out->nonline = parse_online(buf, out->online, 64);
  }
  if (out->is_k3) {
    for (i = 0; i < out->nonline; i++) {
      int c = out->online[i];
      if (c >= 0 && c <= 7 && out->nx100 < 16)
        out->x100[out->nx100++] = c;
      else if (c >= 8 && c <= 15 && out->na100 < 16)
        out->a100[out->na100++] = c;
    }
  }
  if (read_vlenb && hwcap_has_v()) {
    out->vlenb = k3rt_rvv_vlenb();
    out->vlenb_valid = 1;
  }
  return K3RT_OK;
}

/* ---------- TCM ---------- */

static void reject_tcm(void) {
  __atomic_fetch_add(&g_tcm_reject_calls, 1, __ATOMIC_RELAXED);
}

static int tcm_caller(int *cpu_out, int *pair_out) {
  int cpu;
  if (tls_cluster != K3RT_CLUSTER_A100) {
    reject_tcm();
    return K3RT_ERR_TCM_NOT_A100;
  }
  cpu = k3rt_current_cpu();
  if (cpu < 8 || cpu > 15) {
    reject_tcm();
    return K3RT_ERR_TCM_NOT_A100;
  }
  *cpu_out = cpu;
  *pair_out = (cpu - 8) / 2;
  return K3RT_OK;
}

static int is_pow2(size_t a) { return a != 0 && (a & (a - 1)) == 0; }

static int bit_get(const uint64_t *bits, int i) {
  return (int)((bits[i >> 6] >> (i & 63)) & 1ull);
}

static void bit_put(uint64_t *bits, int i, int v) {
  uint64_t mask = 1ull << (i & 63);
  if (v)
    bits[i >> 6] |= mask;
  else
    bits[i >> 6] &= ~mask;
}

static int find_run(const uint64_t *bits, int need, int align_g, int *start_out) {
  int i;
  if (need <= 0 || align_g <= 0 || need > K3RT_TCM_NGRANULE)
    return -1;
  for (i = 0; i + need <= K3RT_TCM_NGRANULE; i += align_g) {
    int j;
    int ok = 1;
    for (j = 0; j < need; j++) {
      if (bit_get(bits, i + j)) {
        ok = 0;
        break;
      }
    }
    if (ok) {
      *start_out = i;
      return 0;
    }
  }
  return -1;
}

static int find_rec(int pair) {
  int i;
  for (i = 0; i < K3RT_TCM_MAX_REC; i++) {
    if (!g_rec[pair][i].live)
      return i;
  }
  return -1;
}

/* 映射只有这一种，没有 ioctl，也没有“只映射一个核对”的偏移。
 * 出处是 survey/tests/tcm_bench.c 的 open + mmap，以及
 * survey/k3_probe2_20261114.txt 的
 * "direct mmap phys 0x0 size 0x300000 block_size 0x60000 block_num 8 via /dev/tcm"。
 * 2026-11-14 09:43 自测在 k3 上对这块映射做了标量读写，读回正确。
 * 不要改长度、偏移或增加 ioctl。调用者能拿到的只有本核对那 0xC0000 字节，
 * 其余块不读不写。
 */
static int tcm_ensure_map(void) {
  int fd;
  void *p;
  pthread_mutex_lock(&g_map_mu);
  if (g_map_state < 0) {
    pthread_mutex_unlock(&g_map_mu);
    return K3RT_ERR_TCM_MAP;
  }
  if (g_map_state > 0) {
    pthread_mutex_unlock(&g_map_mu);
    return K3RT_OK;
  }
  __atomic_fetch_add(&g_tcm_open_calls, 1, __ATOMIC_RELAXED);
  fd = open(k_tcm_path, O_RDWR);
  if (fd < 0) {
    g_map_state = -1;
    tls_errno_saved = errno;
    pthread_mutex_unlock(&g_map_mu);
    return K3RT_ERR_TCM_MAP;
  }
  __atomic_fetch_add(&g_tcm_mmap_calls, 1, __ATOMIC_RELAXED);
  p = mmap(NULL, (size_t)K3RT_TCM_MAP_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED,
           fd, 0);
  if (p == MAP_FAILED) {
    tls_errno_saved = errno;
    close(fd);
    g_tcm_fd = -1;
    g_map_state = -1;
    pthread_mutex_unlock(&g_map_mu);
    return K3RT_ERR_TCM_MAP;
  }
  g_tcm_fd = fd;
  if (g_tcm_fd < 0) {
    pthread_mutex_unlock(&g_map_mu);
    return K3RT_ERR_TCM_MAP;
  }
  g_map = (unsigned char *)p;
  g_map_state = 1;
  pthread_mutex_unlock(&g_map_mu);
  return K3RT_OK;
}

int k3rt_tcm_alloc(size_t size, size_t align, void **out_ptr) {
  int cpu = 0;
  int pair = 0;
  int crc;
  long tid;
  int busy;
  size_t align_b;
  size_t need_b;
  int need;
  int align_g;
  int rec;
  int start = 0;
  int i;
  unsigned char *map;
  if (!out_ptr)
    return K3RT_ERR_INVAL;
  *out_ptr = NULL;

  /* 先拒绝非 A100。这个返回在 open / mmap / 加锁之前。 */
  crc = tcm_caller(&cpu, &pair);
  if (crc != K3RT_OK)
    return crc;
  (void)cpu;
  if (size == 0 || !is_pow2(align))
    return K3RT_ERR_INVAL;
  if (align > (size_t)K3RT_TCM_PAIR_SIZE || size > (size_t)K3RT_TCM_PAIR_SIZE)
    return K3RT_ERR_NOMEM;

  tid = rv_sys(SYS_gettid, 0, 0, 0, 0, 0, 0);
  if (tid <= 0)
    return K3RT_ERR_SYS;

  pthread_mutex_lock(&g_pair_mu[pair]);
  busy = (g_owner[pair] != 0 && g_owner[pair] != tid);
  pthread_mutex_unlock(&g_pair_mu[pair]);
  if (busy)
    return K3RT_ERR_TCM_BUSY;

  crc = tcm_ensure_map();
  if (crc != K3RT_OK)
    return crc;
  map = g_map;
  if (!map)
    return K3RT_ERR_TCM_MAP;

  align_b = align < (size_t)K3RT_TCM_GRANULE ? (size_t)K3RT_TCM_GRANULE : align;
  need_b = (size + (size_t)K3RT_TCM_GRANULE - 1u) &
           ~((size_t)K3RT_TCM_GRANULE - 1u);
  if (need_b < size || need_b > (size_t)K3RT_TCM_PAIR_SIZE)
    return K3RT_ERR_NOMEM;
  need = (int)(need_b / (size_t)K3RT_TCM_GRANULE);
  align_g = (int)(align_b / (size_t)K3RT_TCM_GRANULE);

  pthread_mutex_lock(&g_pair_mu[pair]);
  if (g_owner[pair] != 0 && g_owner[pair] != tid) {
    pthread_mutex_unlock(&g_pair_mu[pair]);
    return K3RT_ERR_TCM_BUSY;
  }
  rec = find_rec(pair);
  if (rec < 0 || find_run(g_bits[pair], need, align_g, &start) != 0) {
    pthread_mutex_unlock(&g_pair_mu[pair]);
    return K3RT_ERR_NOMEM;
  }
  for (i = 0; i < need; i++)
    bit_put(g_bits[pair], start + i, 1);
  g_rec[pair][rec].granule = (uint32_t)start;
  g_rec[pair][rec].ng = (uint32_t)need;
  g_rec[pair][rec].live = 1;
  g_live[pair]++;
  g_owner[pair] = tid;
  pthread_mutex_unlock(&g_pair_mu[pair]);

  *out_ptr = map + (size_t)pair * (size_t)K3RT_TCM_PAIR_SIZE +
             (size_t)start * (size_t)K3RT_TCM_GRANULE;
  return K3RT_OK;
}

int k3rt_tcm_free(void *ptr) {
  int cpu = 0;
  int pair = 0;
  int crc;
  long tid;
  unsigned char *map;
  uintptr_t base;
  uintptr_t p;
  uint32_t off;
  uint32_t granule;
  int i;
  int found = -1;

  crc = tcm_caller(&cpu, &pair);
  if (crc != K3RT_OK)
    return crc;
  (void)cpu;
  if (!ptr)
    return K3RT_OK;

  pthread_mutex_lock(&g_map_mu);
  map = g_map;
  pthread_mutex_unlock(&g_map_mu);
  if (!map)
    return K3RT_ERR_INVAL;

  base = (uintptr_t)map + (uintptr_t)pair * (uintptr_t)K3RT_TCM_PAIR_SIZE;
  p = (uintptr_t)ptr;
  if (p < base || p >= base + (uintptr_t)K3RT_TCM_PAIR_SIZE)
    return K3RT_ERR_INVAL;
  off = (uint32_t)(p - base);
  if ((off % (uint32_t)K3RT_TCM_GRANULE) != 0u)
    return K3RT_ERR_INVAL;
  granule = off / (uint32_t)K3RT_TCM_GRANULE;

  tid = rv_sys(SYS_gettid, 0, 0, 0, 0, 0, 0);
  if (tid <= 0)
    return K3RT_ERR_SYS;

  pthread_mutex_lock(&g_pair_mu[pair]);
  if (g_owner[pair] != tid) {
    pthread_mutex_unlock(&g_pair_mu[pair]);
    return K3RT_ERR_INVAL;
  }
  for (i = 0; i < K3RT_TCM_MAX_REC; i++) {
    if (g_rec[pair][i].live && g_rec[pair][i].granule == granule) {
      found = i;
      break;
    }
  }
  if (found < 0) {
    pthread_mutex_unlock(&g_pair_mu[pair]);
    return K3RT_ERR_INVAL;
  }
  for (i = 0; i < (int)g_rec[pair][found].ng; i++)
    bit_put(g_bits[pair], (int)g_rec[pair][found].granule + i, 0);
  g_rec[pair][found].live = 0;
  g_rec[pair][found].ng = 0;
  if (g_live[pair] > 0)
    g_live[pair]--;
  if (g_live[pair] == 0)
    g_owner[pair] = 0;
  pthread_mutex_unlock(&g_pair_mu[pair]);
  return K3RT_OK;
}

#ifdef K3RT_TEST_HOOKS
unsigned long long k3rt_test_tcm_open_calls(void) {
  return __atomic_load_n(&g_tcm_open_calls, __ATOMIC_ACQUIRE);
}

unsigned long long k3rt_test_tcm_mmap_calls(void) {
  return __atomic_load_n(&g_tcm_mmap_calls, __ATOMIC_ACQUIRE);
}

unsigned long long k3rt_test_tcm_reject_calls(void) {
  return __atomic_load_n(&g_tcm_reject_calls, __ATOMIC_ACQUIRE);
}

unsigned long long k3rt_test_ai_write_calls(void) {
  return __atomic_load_n(&g_ai_write_calls, __ATOMIC_ACQUIRE);
}

unsigned long long k3rt_test_a100_enter_ok(void) {
  return __atomic_load_n(&g_a100_enter_ok, __ATOMIC_ACQUIRE);
}

/* 测试观测用。不检查 tls_vector_used，不读 vlenb，不设置 tls_cluster，
 * 因此这个线程之后仍不能分配 TCM。不在这里执行任何向量指令。
 */
int k3rt_test_raw_enter_a100(uint32_t cpu_or_mask) {
  int cpus[16];
  int ncpus = 0;
  int pr;
  int cpu_now;
  int already;
  unsigned char neu[K3RT_CPUSET_BYTES];
  int i;
  int cpu2;

  pr = parse_cpus(cpu_or_mask, cpus, &ncpus, 8, 15);
  if (pr != K3RT_OK)
    return fail_err(pr, EINVAL);
  cpu_now = k3rt_current_cpu();
  if (cpu_now < 0)
    return K3RT_ERR_SYS;
  already = (cpu_now >= 8 && cpu_now <= 15);
  if (!already) {
    if (env_no_hmp())
      return fail_err(K3RT_ERR_NO_HMP, EAGAIN);
    pr = write_ai_tid();
    if (pr != K3RT_OK)
      return pr;
  }
  mask_clear(neu);
  for (i = 0; i < ncpus; i++)
    mask_set(neu, cpus[i]);
  if (affinity_set(neu) != K3RT_OK)
    return K3RT_ERR_AFFINITY;
  cpu2 = k3rt_current_cpu();
  if (cpu2 < 8 || cpu2 > 15 || !cpu_in_list(cpus, ncpus, cpu2))
    return K3RT_ERR_CPU_CHECK;
  return K3RT_OK;
}

int k3rt_test_tcm_ptr_pair(const void *ptr) {
  unsigned char *map = g_map;
  uintptr_t base;
  uintptr_t p;
  int pair;
  if (!map || !ptr)
    return -1;
  base = (uintptr_t)map;
  p = (uintptr_t)ptr;
  if (p < base || p >= base + (uintptr_t)K3RT_TCM_MAP_SIZE)
    return -1;
  pair = (int)((p - base) / (uintptr_t)K3RT_TCM_PAIR_SIZE);
  if (pair < 0 || pair > 3)
    return -1;
  return pair;
}
#endif

/* ---------- 线程池 ---------- */

static void enqueue_locked(struct k3rt_pool *p, k3rt_task_fn fn, void *arg) {
  struct k3rt_task *t = &p->q[p->tail % K3RT_Q];
  t->fn = fn;
  t->arg = arg;
  p->tail++;
  p->count++;
  p->submitted++;
  __atomic_store_n(&p->submitted_seen, p->submitted, __ATOMIC_RELEASE);
}

static void dequeue_locked(struct k3rt_pool *p, struct k3rt_task *out) {
  *out = p->q[p->head % K3RT_Q];
  p->head++;
  p->count--;
}

static int pop_task(struct k3rt_pool *p, struct k3rt_task *out) {
  if (p->mode == K3RT_WAIT_SPIN) {
    for (;;) {
      pthread_mutex_lock(&p->mu);
      if (p->count > 0) {
        dequeue_locked(p, out);
        pthread_mutex_unlock(&p->mu);
        return 1;
      }
      if (p->stop) {
        pthread_mutex_unlock(&p->mu);
        return 0;
      }
      pthread_mutex_unlock(&p->mu);
    }
  }
  pthread_mutex_lock(&p->mu);
  while (p->count == 0 && !p->stop)
    pthread_cond_wait(&p->has_task, &p->mu);
  if (p->count == 0) {
    pthread_mutex_unlock(&p->mu);
    return 0;
  }
  dequeue_locked(p, out);
  pthread_cond_signal(&p->has_space);
  pthread_mutex_unlock(&p->mu);
  return 1;
}

static void mark_done(struct k3rt_pool *p) {
  pthread_mutex_lock(&p->mu);
  p->completed++;
  __atomic_store_n(&p->completed_seen, p->completed, __ATOMIC_RELEASE);
  if (p->mode == K3RT_WAIT_COND)
    pthread_cond_signal(&p->progressed);
  pthread_mutex_unlock(&p->mu);
}

static void worker_loop(struct k3rt_pool *p) {
  for (;;) {
    struct k3rt_task task;
    if (!pop_task(p, &task))
      return;
    if (task.fn)
      task.fn(task.arg);
    mark_done(p);
  }
}

/* 2026-11-14 09:43，k3 内核 6.18.3：新建线程在进入用户函数之前，内核已经认为
 * 向量状态“启用”（dmesg 对每个成功的 enter_a100 都打印
 * “vector has been enabled already!!!”）。登记仍然成功，线程能到 cpu 8–15，
 * vlenb=128。原因没有分成“父线程继承”还是“glibc 启动代码”。
 * 不要为了消掉这条消息而在登记前先读 vlenb。
 */
static void *k3rt_worker(void *arg) {
  struct k3rt_worker *w = (struct k3rt_worker *)arg;
  int rc = (w->cluster == K3RT_CLUSTER_A100)
               ? k3rt_thread_enter_a100(w->cpu_spec)
               : k3rt_thread_enter_x100(w->cpu_spec);
  w->enter_rc = rc;
  __atomic_store_n(&w->ready, 1, __ATOMIC_RELEASE);
  if (rc != K3RT_OK)
    return NULL;
  worker_loop(w->pool);
  return NULL;
}

static void pool_stop_join(struct k3rt_pool *p) {
  int i;
  if (!p->mu_ok)
    return;
  pthread_mutex_lock(&p->mu);
  p->stop = 1;
  if (p->cond_ok) {
    pthread_cond_broadcast(&p->has_task);
    pthread_cond_broadcast(&p->has_space);
    pthread_cond_broadcast(&p->progressed);
  }
  pthread_mutex_unlock(&p->mu);
  for (i = 0; i < p->nthreads; i++) {
    if (p->workers && p->workers[i].started) {
      pthread_join(p->workers[i].thread, NULL);
      p->workers[i].started = 0;
    }
  }
}

static void pool_free(struct k3rt_pool *p) {
  if (!p)
    return;
  pool_stop_join(p);
  if (p->mu_ok)
    pthread_mutex_destroy(&p->mu);
  if (p->cond_ok) {
    pthread_cond_destroy(&p->has_task);
    pthread_cond_destroy(&p->has_space);
    pthread_cond_destroy(&p->progressed);
  }
  free(p->workers);
  free(p);
}

static int wait_ready(struct k3rt_worker *w) {
  struct timespec t0;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  for (;;) {
    struct timespec now;
    struct timespec sl;
    if (__atomic_load_n(&w->ready, __ATOMIC_ACQUIRE))
      return K3RT_OK;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec - t0.tv_sec > 5)
      return K3RT_ERR_POOL;
    sl.tv_sec = 0;
    sl.tv_nsec = 1000000L;
    nanosleep(&sl, NULL);
  }
}

int k3rt_pool_create(k3rt_pool_t **out, int cluster, const int *cpus, int ncpus,
                     int nthreads, int wait_mode) {
  struct k3rt_pool *p;
  int i;
  int lo;
  int hi;
  int rc;
  if (!out)
    return K3RT_ERR_INVAL;
  *out = NULL;
  if (!cpus || ncpus < 1 || ncpus > K3RT_MAX_THREADS || nthreads < 1 ||
      nthreads > K3RT_MAX_THREADS)
    return K3RT_ERR_INVAL;
  if (wait_mode != K3RT_WAIT_COND && wait_mode != K3RT_WAIT_SPIN)
    return K3RT_ERR_INVAL;
  if (cluster == K3RT_CLUSTER_X100) {
    lo = 0;
    hi = 7;
  } else if (cluster == K3RT_CLUSTER_A100) {
    lo = 8;
    hi = 15;
  } else {
    return K3RT_ERR_INVAL;
  }
  for (i = 0; i < ncpus; i++) {
    if (cpus[i] < lo || cpus[i] > hi)
      return K3RT_ERR_INVAL;
  }

  p = (struct k3rt_pool *)calloc(1, sizeof(*p));
  if (!p)
    return K3RT_ERR_NOMEM;
  p->cluster = cluster;
  p->mode = wait_mode;
  p->nthreads = nthreads;
  p->workers = (struct k3rt_worker *)calloc((size_t)nthreads, sizeof(*p->workers));
  if (!p->workers) {
    free(p);
    return K3RT_ERR_NOMEM;
  }
  if (pthread_mutex_init(&p->mu, NULL) != 0) {
    free(p->workers);
    free(p);
    return K3RT_ERR_SYS;
  }
  p->mu_ok = 1;
  if (pthread_cond_init(&p->has_task, NULL) != 0) {
    pool_free(p);
    return K3RT_ERR_SYS;
  }
  if (pthread_cond_init(&p->has_space, NULL) != 0) {
    pthread_cond_destroy(&p->has_task);
    pool_free(p);
    return K3RT_ERR_SYS;
  }
  if (pthread_cond_init(&p->progressed, NULL) != 0) {
    pthread_cond_destroy(&p->has_task);
    pthread_cond_destroy(&p->has_space);
    pool_free(p);
    return K3RT_ERR_SYS;
  }
  p->cond_ok = 1;

  for (i = 0; i < nthreads; i++) {
    p->workers[i].pool = p;
    p->workers[i].cluster = cluster;
    p->workers[i].cpu_spec = (uint32_t)cpus[i % ncpus];
    p->workers[i].enter_rc = K3RT_ERR_POOL;
    rc = pthread_create(&p->workers[i].thread, NULL, k3rt_worker,
                        &p->workers[i]);
    if (rc != 0) {
      tls_errno_saved = rc;
      pool_free(p);
      return K3RT_ERR_SYS;
    }
    p->workers[i].started = 1;
  }
  for (i = 0; i < nthreads; i++) {
    if (wait_ready(&p->workers[i]) != K3RT_OK) {
      pool_free(p);
      return K3RT_ERR_POOL;
    }
    if (p->workers[i].enter_rc != K3RT_OK) {
      rc = p->workers[i].enter_rc;
      pool_free(p);
      return rc;
    }
  }
  *out = p;
  return K3RT_OK;
}

int k3rt_pool_submit(k3rt_pool_t *pool, k3rt_task_fn fn, void *arg) {
  if (!pool || !fn)
    return K3RT_ERR_INVAL;
  if (pool->mode == K3RT_WAIT_SPIN) {
    for (;;) {
      pthread_mutex_lock(&pool->mu);
      if (pool->stop) {
        pthread_mutex_unlock(&pool->mu);
        return K3RT_ERR_STATE;
      }
      if (pool->count < K3RT_Q) {
        enqueue_locked(pool, fn, arg);
        pthread_mutex_unlock(&pool->mu);
        return K3RT_OK;
      }
      pthread_mutex_unlock(&pool->mu);
    }
  }
  pthread_mutex_lock(&pool->mu);
  while (pool->count >= K3RT_Q && !pool->stop)
    pthread_cond_wait(&pool->has_space, &pool->mu);
  if (pool->stop) {
    pthread_mutex_unlock(&pool->mu);
    return K3RT_ERR_STATE;
  }
  enqueue_locked(pool, fn, arg);
  pthread_cond_signal(&pool->has_task);
  pthread_mutex_unlock(&pool->mu);
  return K3RT_OK;
}

int k3rt_pool_wait(k3rt_pool_t *pool) {
  if (!pool)
    return K3RT_ERR_INVAL;
  if (pool->mode == K3RT_WAIT_SPIN) {
    while (__atomic_load_n(&pool->completed_seen, __ATOMIC_ACQUIRE) <
           __atomic_load_n(&pool->submitted_seen, __ATOMIC_ACQUIRE)) {
    }
    return K3RT_OK;
  }
  pthread_mutex_lock(&pool->mu);
  while (pool->completed < pool->submitted)
    pthread_cond_wait(&pool->progressed, &pool->mu);
  pthread_mutex_unlock(&pool->mu);
  return K3RT_OK;
}

int k3rt_pool_destroy(k3rt_pool_t *pool) {
  int rc;
  if (!pool)
    return K3RT_ERR_INVAL;
  rc = k3rt_pool_wait(pool);
  pool_free(pool);
  return rc;
}

/*
 * libk3rt 自测。本文件必须用 -march=rv64gc 编译，不能带 V。
 * 向量指令只出现在对 k3rt_rvv.c 的调用里。
 * 作者机器：HXTJThinkPad，2026-11-14。已写，未编译，未运行。
 *
 * 进程必须从 X100 启动（build_and_test.sh 用 taskset -c 4-7）。
 * 不要用 a100_exec.py 启动本程序：那会让主线程先到 A100，反向检查就失真。
 */
#define _GNU_SOURCE
#include "k3rt.h"

#if defined(__riscv_v)
#error "test_k3rt.c must be compiled without the V extension"
#endif

#include <pthread.h>
#include <sched.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <unistd.h>

static int g_fail;
static long g_main_tid;

static int flag_held;
static int flag_b_done;

static void expect(int cond, const char *name) {
  if (!cond) {
    fprintf(stderr, "FAIL: %s\n", name);
    g_fail = 1;
  } else {
    fprintf(stderr, "ok: %s\n", name);
  }
}

static int list_has(const int *a, int n, int cpu) {
  int i;
  for (i = 0; i < n; i++) {
    if (a[i] == cpu)
      return 1;
  }
  return 0;
}

static int start_join(void *(*fn)(void *), void *arg, const char *what) {
  pthread_t th;
  int rc = pthread_create(&th, NULL, fn, arg);
  if (rc != 0) {
    fprintf(stderr, "FAIL: pthread_create %s errno=%d\n", what, rc);
    g_fail = 1;
    return -1;
  }
  rc = pthread_join(th, NULL);
  if (rc != 0) {
    fprintf(stderr, "FAIL: pthread_join %s errno=%d\n", what, rc);
    g_fail = 1;
    return -1;
  }
  return 0;
}

struct enter_res {
  int rc;
  int cpu;
  int cluster;
  int errn;
  size_t vlenb;
  size_t vl_big;
  size_t vl_one;
  size_t vl_zero;
  size_t vl_odd;
};

static void *a100_enter_fn(void *arg) {
  struct enter_res *r = (struct enter_res *)arg;
  r->rc = k3rt_thread_enter_a100(8);
  if (r->rc != K3RT_OK) {
    r->errn = k3rt_last_errno();
    r->cpu = sched_getcpu();
    return NULL;
  }
  r->cpu = sched_getcpu();
  r->cluster = k3rt_thread_cluster();
  r->vlenb = k3rt_rvv_vlenb();
  r->vl_big = k3rt_rvv_vsetvl_e8m1(1000);
  r->vl_one = k3rt_rvv_vsetvl_e8m1(1);
  r->vl_zero = k3rt_rvv_vsetvl_e8m1(0);
  r->vl_odd = k3rt_rvv_vsetvl_e8m1(100);
  return NULL;
}

static void *x100_enter_fn(void *arg) {
  struct enter_res *r = (struct enter_res *)arg;
  r->rc = k3rt_thread_enter_x100(4);
  if (r->rc != K3RT_OK) {
    r->errn = k3rt_last_errno();
    r->cpu = sched_getcpu();
    return NULL;
  }
  r->cpu = sched_getcpu();
  r->cluster = k3rt_thread_cluster();
  r->vlenb = k3rt_rvv_vlenb();
  r->vl_big = k3rt_rvv_vsetvl_e8m1(1000);
  r->vl_one = k3rt_rvv_vsetvl_e8m1(1);
  r->vl_zero = k3rt_rvv_vsetvl_e8m1(0);
  r->vl_odd = k3rt_rvv_vsetvl_e8m1(100);
  return NULL;
}

struct neg_res {
  int rc;
  int cpu;
  int errn;
  size_t vl;
  unsigned long long writes_before;
  unsigned long long writes_after;
};

static void *neg_fn(void *arg) {
  struct neg_res *r = (struct neg_res *)arg;
  r->writes_before = k3rt_test_ai_write_calls();
  r->vl = k3rt_rvv_vsetvl_e8m1(1000);
  r->rc = k3rt_thread_enter_a100(8);
  r->writes_after = k3rt_test_ai_write_calls();
  r->cpu = sched_getcpu();
  r->errn = k3rt_last_errno();
  return NULL;
}

struct x100_tcm_res {
  int enter_rc;
  int alloc_rc;
  void *ptr;
};

static void *x100_tcm_fn(void *arg) {
  struct x100_tcm_res *r = (struct x100_tcm_res *)arg;
  r->enter_rc = k3rt_thread_enter_x100(4);
  if (r->enter_rc != K3RT_OK)
    return NULL;
  r->alloc_rc = k3rt_tcm_alloc(64, 64, &r->ptr);
  return NULL;
}

__attribute__((optimize("no-tree-loop-distribute-patterns")))
static void zero(void *p, size_t n) {
  unsigned char *b = (unsigned char *)p;
  size_t i;
  for (i = 0; i < n; i++)
    b[i] = 0;
}

static int fill_check(void *p, size_t n, unsigned seed) {
  volatile unsigned char *b = (volatile unsigned char *)p;
  size_t i;
  for (i = 0; i < n; i++)
    b[i] = (unsigned char)(seed + i);
  for (i = 0; i < n; i++) {
    if (b[i] != (unsigned char)(seed + i))
      return 0;
  }
  return 1;
}

static int read_check(void *p, size_t n, unsigned seed) {
  volatile unsigned char *b = (volatile unsigned char *)p;
  size_t i;
  for (i = 0; i < n; i++) {
    if (b[i] != (unsigned char)(seed + i))
      return 0;
  }
  return 1;
}

static int spot_check(void *p, size_t n) {
  volatile unsigned char *b = (volatile unsigned char *)p;
  if (n < 2)
    return 0;
  b[0] = 0xA5;
  b[n / 2] = 0x5A;
  b[n - 1] = 0x3C;
  return b[0] == 0xA5 && b[n / 2] == 0x5A && b[n - 1] == 0x3C;
}

struct tcm_job {
  int enter_rc;
  int fail;
  int pair;
};

static void *tcm_func_fn(void *arg) {
  struct tcm_job *r = (struct tcm_job *)arg;
  void *a = NULL;
  void *b = NULL;
  void *c = NULL;
  void *big = NULL;
  void *z = NULL;
  int rc;
  r->enter_rc = k3rt_thread_enter_a100(8);
  if (r->enter_rc != K3RT_OK)
    return NULL;

  rc = k3rt_tcm_alloc(0, 64, &z);
  if (rc != K3RT_ERR_INVAL || z != NULL) {
    fprintf(stderr, "FAIL: size 0 rc=%d ptr=%p\n", rc, z);
    r->fail = 1;
  }
  rc = k3rt_tcm_alloc(16, 3, &z);
  if (rc != K3RT_ERR_INVAL || z != NULL) {
    fprintf(stderr, "FAIL: align 3 rc=%d\n", rc);
    r->fail = 1;
  }
  rc = k3rt_tcm_alloc(800u * 1024u, 64, &z);
  if (rc != K3RT_ERR_NOMEM || z != NULL) {
    fprintf(stderr, "FAIL: too big rc=%d (%s)\n", rc, k3rt_strerror(rc));
    r->fail = 1;
  }
  if (k3rt_tcm_free(NULL) != K3RT_OK) {
    fprintf(stderr, "FAIL: free NULL\n");
    r->fail = 1;
  }

  rc = k3rt_tcm_alloc(1, 1, &a);
  if (rc != K3RT_OK || !a || !fill_check(a, 1, 1) || k3rt_test_tcm_ptr_pair(a) != 0) {
    fprintf(stderr, "FAIL: alloc 1 rc=%d pair=%d\n", rc, a ? k3rt_test_tcm_ptr_pair(a) : -1);
    r->fail = 1;
  }
  rc = k3rt_tcm_alloc(3, 1, &b);
  if (rc != K3RT_OK || !b || !fill_check(b, 3, 9) || k3rt_test_tcm_ptr_pair(b) != 0) {
    fprintf(stderr, "FAIL: alloc 3 rc=%d\n", rc);
    r->fail = 1;
  }
  if (a && b && !read_check(a, 1, 1)) {
    fprintf(stderr, "FAIL: neighbor a clobbered by alloc b\n");
    r->fail = 1;
  }
  if (a && k3rt_tcm_free(a) != K3RT_OK) {
    fprintf(stderr, "FAIL: free a\n");
    r->fail = 1;
  }
  if (a && k3rt_tcm_free(a) == K3RT_OK) {
    fprintf(stderr, "FAIL: double free was accepted\n");
    r->fail = 1;
  }
  rc = k3rt_tcm_alloc(128, 128, &c);
  if (rc != K3RT_OK || !c || !fill_check(c, 128, 20)) {
    fprintf(stderr, "FAIL: realloc 128 rc=%d\n", rc);
    r->fail = 1;
  }
  if (b && !read_check(b, 3, 9)) {
    fprintf(stderr, "FAIL: b clobbered after free a\n");
    r->fail = 1;
  }
  rc = k3rt_tcm_alloc(1001, 64, &a);
  if (rc != K3RT_OK || !a || !fill_check(a, 1001, 7)) {
    fprintf(stderr, "FAIL: alloc 1001 rc=%d\n", rc);
    r->fail = 1;
  }
  rc = k3rt_tcm_alloc(4096, 64, &z);
  if (rc != K3RT_OK || !z || !fill_check(z, 4096, 3)) {
    fprintf(stderr, "FAIL: alloc 4096 rc=%d\n", rc);
    r->fail = 1;
  }
  /* 316*384，tcm_bench.c 用过的一条 BG1 Z=384 消息缓冲长度。只抽查三字节。 */
  rc = k3rt_tcm_alloc(121344, 64, &big);
  if (rc != K3RT_OK || !big || !spot_check(big, 121344) ||
      k3rt_test_tcm_ptr_pair(big) != 0) {
    fprintf(stderr, "FAIL: alloc 121344 rc=%d pair=%d\n", rc,
            big ? k3rt_test_tcm_ptr_pair(big) : -1);
    r->fail = 1;
  }
  if (b)
    k3rt_tcm_free(b);
  if (c)
    k3rt_tcm_free(c);
  if (a)
    k3rt_tcm_free(a);
  if (z)
    k3rt_tcm_free(z);
  if (big)
    k3rt_tcm_free(big);
  r->pair = 0;
  return NULL;
}

struct busy_a {
  int enter_rc;
  int alloc_rc;
  void *ptr;
};

struct busy_b {
  int enter_rc;
  int alloc_rc;
  void *ptr;
};

static void *busy_a_fn(void *arg) {
  struct busy_a *r = (struct busy_a *)arg;
  r->enter_rc = k3rt_thread_enter_a100(8);
  if (r->enter_rc != K3RT_OK) {
    __atomic_store_n(&flag_held, 1, __ATOMIC_RELEASE);
    return NULL;
  }
  r->alloc_rc = k3rt_tcm_alloc(256, 64, &r->ptr);
  __atomic_store_n(&flag_held, 1, __ATOMIC_RELEASE);
  while (__atomic_load_n(&flag_b_done, __ATOMIC_ACQUIRE) == 0) {
  }
  if (r->alloc_rc == K3RT_OK)
    k3rt_tcm_free(r->ptr);
  return NULL;
}

static void *busy_b_fn(void *arg) {
  struct busy_b *r = (struct busy_b *)arg;
  while (__atomic_load_n(&flag_held, __ATOMIC_ACQUIRE) == 0) {
  }
  r->enter_rc = k3rt_thread_enter_a100(9);
  if (r->enter_rc != K3RT_OK) {
    __atomic_store_n(&flag_b_done, 1, __ATOMIC_RELEASE);
    return NULL;
  }
  r->alloc_rc = k3rt_tcm_alloc(256, 64, &r->ptr);
  if (r->ptr)
    k3rt_tcm_free(r->ptr);
  __atomic_store_n(&flag_b_done, 1, __ATOMIC_RELEASE);
  return NULL;
}

static void *tcm_pair2_fn(void *arg) {
  struct tcm_job *r = (struct tcm_job *)arg;
  void *p = NULL;
  int rc;
  r->enter_rc = k3rt_thread_enter_a100(12);
  if (r->enter_rc != K3RT_OK)
    return NULL;
  rc = k3rt_tcm_alloc(4096, 128, &p);
  r->pair = (rc == K3RT_OK && p) ? k3rt_test_tcm_ptr_pair(p) : -2;
  if (rc != K3RT_OK || !p || !fill_check(p, 4096, 11) || r->pair != 2)
    r->fail = 1;
  if (p)
    k3rt_tcm_free(p);
  return NULL;
}

struct slot {
  int cpu;
  long tid;
  size_t vlenb;
};

static void task_record(void *arg) {
  struct slot *s = (struct slot *)arg;
  s->cpu = sched_getcpu();
  s->tid = syscall(SYS_gettid);
  s->vlenb = k3rt_rvv_vlenb();
}

static void run_pool(const char *name, int cluster, const int *cpus, int ncpus,
                     int mode, size_t want_vlenb) {
  k3rt_pool_t *pool = NULL;
  struct slot slots[4];
  int i;
  int rc = k3rt_pool_create(&pool, cluster, cpus, ncpus, ncpus, mode);
  if (rc != K3RT_OK || !pool) {
    fprintf(stderr, "FAIL: %s create %s errno=%d\n", name, k3rt_strerror(rc),
            k3rt_last_errno());
    g_fail = 1;
    return;
  }
  for (i = 0; i < 4; i++) {
    slots[i].cpu = -1;
    slots[i].tid = 0;
    slots[i].vlenb = 0;
    rc = k3rt_pool_submit(pool, task_record, &slots[i]);
    if (rc != K3RT_OK) {
      fprintf(stderr, "FAIL: %s submit %s\n", name, k3rt_strerror(rc));
      g_fail = 1;
    }
  }
  rc = k3rt_pool_wait(pool);
  if (rc != K3RT_OK) {
    fprintf(stderr, "FAIL: %s wait %s\n", name, k3rt_strerror(rc));
    g_fail = 1;
  }
  for (i = 0; i < 4; i++) {
    int in = 0;
    int c;
    for (c = 0; c < ncpus; c++) {
      if (slots[i].cpu == cpus[c])
        in = 1;
    }
    if (!in || slots[i].tid == g_main_tid || slots[i].tid <= 0 ||
        slots[i].vlenb != want_vlenb) {
      fprintf(stderr, "FAIL: %s task%d cpu=%d tid=%ld vlenb=%zu\n", name, i,
              slots[i].cpu, slots[i].tid, slots[i].vlenb);
      g_fail = 1;
    } else {
      fprintf(stderr, "ok: %s task%d cpu=%d tid=%ld vlenb=%zu\n", name, i,
              slots[i].cpu, slots[i].tid, slots[i].vlenb);
    }
  }
  rc = k3rt_pool_destroy(pool);
  if (rc != K3RT_OK) {
    fprintf(stderr, "FAIL: %s destroy %s\n", name, k3rt_strerror(rc));
    g_fail = 1;
  }
}

static __thread sigjmp_buf exp_jmp;
static __thread volatile sig_atomic_t exp_sig;

static void exp_on_sig(int sig) {
  exp_sig = sig;
  siglongjmp(exp_jmp, 1);
}

struct exp_res {
  volatile int sig;
  volatile int fill_rc;
  volatile int fill_match;
  volatile int migrate_rc;
  volatile int cpu_before;
  volatile int cpu_after;
  volatile int prefix_match;
  volatile int extra_zero;
  volatile int check_rc;
  volatile int started;
  volatile size_t vlenb_before;
  volatile size_t vlenb_after;
  volatile unsigned long long writes_before;
  volatile unsigned long long writes_after;
  volatile unsigned long long open_before;
  volatile unsigned long long open_after;
  unsigned char g8[8];
  unsigned char g9[8];
};

static __thread struct sigaction exp_oill;
static __thread struct sigaction exp_osegv;
static __thread struct sigaction exp_obus;

static void exp_restore(void) {
  sigaction(SIGILL, &exp_oill, NULL);
  sigaction(SIGSEGV, &exp_osegv, NULL);
  sigaction(SIGBUS, &exp_obus, NULL);
}

/* 观测：带着 X100 上写好的 v8/v9 迁到 A100。不碰 /dev/tcm，不计 PASS/FAIL。
 * 旧的信号处理函数放在线程局部变量里，避免 siglongjmp 把栈上的副本冲掉。
 */
static void *exp_fn(void *arg) {
  struct exp_res *volatile r = arg;
  struct sigaction sa;
  size_t vb_before = 0;
  size_t vb_after = 0;
  int fill_match = 0;
  int prefix = -1;
  int extra = -1;
  zero(&sa, sizeof(sa));
  sa.sa_handler = exp_on_sig;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGILL, &sa, &exp_oill);
  sigaction(SIGSEGV, &sa, &exp_osegv);
  sigaction(SIGBUS, &sa, &exp_obus);
  r->started = 1;
  r->fill_rc = -1;
  r->fill_match = -1;
  r->migrate_rc = -1;
  r->check_rc = -1;
  r->prefix_match = -1;
  r->extra_zero = -1;
  r->cpu_after = -1;
  r->cpu_before = sched_getcpu();
  r->writes_before = k3rt_test_ai_write_calls();
  r->open_before = k3rt_test_tcm_open_calls();
  r->writes_after = r->writes_before;
  r->open_after = r->open_before;
  if (sigsetjmp(exp_jmp, 1) != 0) {
    r->sig = (int)exp_sig;
    r->cpu_after = sched_getcpu();
    r->writes_after = k3rt_test_ai_write_calls();
    r->open_after = k3rt_test_tcm_open_calls();
    exp_restore();
    return NULL;
  }
  r->fill_rc = k3rt_test_vreg_fill(&vb_before, &fill_match);
  r->vlenb_before = vb_before;
  r->fill_match = fill_match;
  if (r->fill_rc != 0 || r->fill_match != 1) {
    r->cpu_after = sched_getcpu();
    r->writes_after = k3rt_test_ai_write_calls();
    r->open_after = k3rt_test_tcm_open_calls();
    exp_restore();
    return NULL;
  }
  r->migrate_rc = k3rt_test_raw_enter_a100(8);
  r->cpu_after = sched_getcpu();
  r->check_rc =
      k3rt_test_vreg_check(vb_before, &vb_after, &prefix, &extra, r->g8, r->g9);
  r->vlenb_after = vb_after;
  r->prefix_match = prefix;
  r->extra_zero = extra;
  r->writes_after = k3rt_test_ai_write_calls();
  r->open_after = k3rt_test_tcm_open_calls();
  exp_restore();
  return NULL;
}

static void run_experiment(void) {
  struct exp_res exp;
  pthread_t th;
  int rc;
  unsigned long long n;
  int entered;
  zero(&exp, sizeof(exp));
  rc = pthread_create(&th, NULL, exp_fn, &exp);
  if (rc != 0) {
    fprintf(stdout, "EXPERIMENT pthread_create_failed rc=%d\n", rc);
  } else {
    pthread_join(th, NULL);
    fprintf(stdout,
            "EXPERIMENT sig=%d fill_rc=%d fill_match=%d vlenb_before=%zu "
            "vlenb_after=%zu migrate_rc=%d cpu_before=%d cpu_after=%d "
            "prefix_match=%d extra_zero=%d check_rc=%d writes_delta=%llu "
            "tcm_open_delta=%llu "
            "v8=%02x%02x%02x%02x%02x%02x%02x%02x "
            "v9=%02x%02x%02x%02x%02x%02x%02x%02x\n",
            exp.sig, exp.fill_rc, exp.fill_match, exp.vlenb_before, exp.vlenb_after,
            exp.migrate_rc, exp.cpu_before, exp.cpu_after, exp.prefix_match,
            exp.extra_zero, exp.check_rc,
            exp.writes_after - exp.writes_before, exp.open_after - exp.open_before,
            exp.g8[0], exp.g8[1], exp.g8[2], exp.g8[3], exp.g8[4], exp.g8[5],
            exp.g8[6], exp.g8[7], exp.g9[0], exp.g9[1], exp.g9[2], exp.g9[3],
            exp.g9[4], exp.g9[5], exp.g9[6], exp.g9[7]);
  }
  n = k3rt_test_a100_enter_ok();
  entered = (rc == 0 && exp.writes_after > exp.writes_before && exp.cpu_after >= 8 &&
             exp.cpu_after <= 15);
  if (entered)
    n++;
  fprintf(stdout, "A100_ENTER_OK %llu\n", n);
  fflush(stdout);
}

static void print_list(const char *name, const int *a, int n) {
  int i;
  fprintf(stderr, "%s:", name);
  for (i = 0; i < n; i++)
    fprintf(stderr, " %d", a[i]);
  fprintf(stderr, "\n");
}

int main(void) {
  struct utsname u;
  k3rt_info_t info;
  int cpu;
  void *dummy = (void *)1;
  unsigned long long open0;
  unsigned long long mmap0;
  unsigned long long rej0;
  struct enter_res a100;
  struct enter_res x100;
  struct neg_res neg;
  struct x100_tcm_res xt;
  struct tcm_job job;
  struct tcm_job pair2;
  struct busy_a ba;
  struct busy_b bb;
  pthread_t tha;
  pthread_t thb;
  int xcpus[] = {4, 5};
  int acpus[] = {8, 12};
  int scpus[] = {6, 7};
  k3rt_pool_t *bad = NULL;
  int rc;

  setvbuf(stderr, NULL, _IONBF, 0);
  setvbuf(stdout, NULL, _IONBF, 0);
  if (uname(&u) == 0) {
    fprintf(stderr, "node=%s sys=%s release=%s machine=%s\n", u.nodename,
            u.sysname, u.release, u.machine);
  }
  cpu = sched_getcpu();
  g_main_tid = syscall(SYS_gettid);
  fprintf(stderr, "main_cpu=%d main_tid=%ld\n", cpu, g_main_tid);
  if (cpu < 0 || cpu > 7) {
    fprintf(stderr, "FAIL: 主线程必须从 X100 启动（taskset -c 4-7），当前 cpu=%d\n",
            cpu);
    fprintf(stderr, "T6_CHECKS FAIL\n");
    return 1;
  }

  zero(&info, sizeof(info));
  rc = k3rt_probe(&info, 1);
  expect(rc == K3RT_OK, "probe");
  fprintf(stderr,
          "is_k3=%d tcm_node=%d no_hmp=%d cpu=%d vlenb_valid=%d vlenb=%zu "
          "nx100=%d na100=%d nonline=%d\n",
          info.is_k3, info.tcm_node, info.no_hmp_env, info.current_cpu,
          info.vlenb_valid, info.vlenb, info.nx100, info.na100, info.nonline);
  print_list("online", info.online, info.nonline);
  print_list("x100", info.x100, info.nx100);
  print_list("a100", info.a100, info.na100);
  expect(k3rt_test_tcm_open_calls() == 0, "probe did not open /dev/tcm");
  expect(k3rt_test_tcm_mmap_calls() == 0, "probe did not mmap /dev/tcm");
  if (!info.is_k3 || !list_has(info.x100, info.nx100, 4) ||
      !list_has(info.x100, info.nx100, 6) ||
      !list_has(info.a100, info.na100, 8) ||
      !list_has(info.a100, info.na100, 9) ||
      !list_has(info.a100, info.na100, 12)) {
    fprintf(stderr, "FAIL: 不是预期的 K3 CPU 列表，停止后续迁移\n");
    fprintf(stderr, "T6_CHECKS FAIL\n");
    return 1;
  }
  expect(info.vlenb_valid && info.vlenb == K3RT_VLENB_X100,
         "main on X100 sees vlenb 32");
  expect(k3rt_thread_cluster() == 0, "main cluster unset");

  open0 = k3rt_test_tcm_open_calls();
  mmap0 = k3rt_test_tcm_mmap_calls();
  rej0 = k3rt_test_tcm_reject_calls();
  rc = k3rt_tcm_alloc(64, 64, &dummy);
  expect(rc == K3RT_ERR_TCM_NOT_A100 && dummy == NULL, "main alloc rejected");
  expect(k3rt_test_tcm_open_calls() == open0, "main alloc did not open");
  expect(k3rt_test_tcm_mmap_calls() == mmap0, "main alloc did not mmap");
  expect(k3rt_test_tcm_reject_calls() == rej0 + 1, "main alloc counted reject");

  zero(&a100, sizeof(a100));
  start_join(a100_enter_fn, &a100, "a100-enter");
  fprintf(stderr, "a100 enter rc=%d (%s) errno=%d cpu=%d cluster=%d vlenb=%zu vl=%zu/%zu/%zu/%zu\n",
          a100.rc, k3rt_strerror(a100.rc), a100.errn, a100.cpu, a100.cluster,
          a100.vlenb, a100.vl_big, a100.vl_one, a100.vl_zero, a100.vl_odd);
  expect(a100.rc == K3RT_OK, "a100 enter");
  expect(a100.cpu == 8, "a100 cpu 8");
  expect(a100.cluster == K3RT_CLUSTER_A100, "a100 cluster");
  expect(a100.vlenb == K3RT_VLENB_A100, "a100 vlenb 128");
  expect(a100.vl_big == 128 && a100.vl_big * 8 == 1024, "a100 vsetvl 1024-bit");
  expect(a100.vl_one == 1, "a100 vsetvl 1");
  expect(a100.vl_zero == 0, "a100 vsetvl 0");
  expect(a100.vl_odd == 100, "a100 vsetvl 100");

  zero(&x100, sizeof(x100));
  start_join(x100_enter_fn, &x100, "x100-enter");
  fprintf(stderr, "x100 enter rc=%d (%s) errno=%d cpu=%d cluster=%d vlenb=%zu vl=%zu/%zu/%zu/%zu\n",
          x100.rc, k3rt_strerror(x100.rc), x100.errn, x100.cpu, x100.cluster,
          x100.vlenb, x100.vl_big, x100.vl_one, x100.vl_zero, x100.vl_odd);
  expect(x100.rc == K3RT_OK, "x100 enter");
  expect(x100.cpu == 4, "x100 cpu 4");
  expect(x100.cluster == K3RT_CLUSTER_X100, "x100 cluster");
  expect(x100.vlenb == K3RT_VLENB_X100, "x100 vlenb 32");
  expect(x100.vl_big == 32 && x100.vl_big * 8 == 256, "x100 vsetvl 256-bit");
  expect(x100.vl_one == 1, "x100 vsetvl 1");
  expect(x100.vl_zero == 0, "x100 vsetvl 0");
  expect(x100.vl_odd == 32, "x100 vsetvl 100 clamps to 32");

  zero(&neg, sizeof(neg));
  neg.cpu = -1;
  start_join(neg_fn, &neg, "negative");
  fprintf(stderr,
          "negative rc=%d (%s) errno=%d cpu=%d vl=%zu writes=%llu->%llu\n", neg.rc,
          k3rt_strerror(neg.rc), neg.errn, neg.cpu, neg.vl, neg.writes_before,
          neg.writes_after);
  expect(neg.vl == 32, "negative vsetvl ran on X100");
  expect(neg.rc == K3RT_ERR_VECTOR_USED, "negative enter returns error");
  expect(neg.cpu >= 0 && neg.cpu <= 7, "negative thread stayed on X100");
  expect(neg.writes_after == neg.writes_before,
         "negative did not write set_ai_thread");

  open0 = k3rt_test_tcm_open_calls();
  mmap0 = k3rt_test_tcm_mmap_calls();
  rej0 = k3rt_test_tcm_reject_calls();
  zero(&xt, sizeof(xt));
  start_join(x100_tcm_fn, &xt, "x100-tcm");
  fprintf(stderr, "x100 tcm enter=%d alloc=%d (%s) ptr=%p\n", xt.enter_rc,
          xt.alloc_rc, k3rt_strerror(xt.alloc_rc), xt.ptr);
  expect(xt.enter_rc == K3RT_OK, "x100 tcm thread entered");
  expect(xt.alloc_rc == K3RT_ERR_TCM_NOT_A100 && xt.ptr == NULL,
         "x100 tcm alloc rejected");
  expect(k3rt_test_tcm_open_calls() == open0, "x100 tcm did not open");
  expect(k3rt_test_tcm_mmap_calls() == mmap0, "x100 tcm did not mmap");
  expect(k3rt_test_tcm_reject_calls() == rej0 + 1, "x100 tcm counted reject");

  zero(&job, sizeof(job));
  start_join(tcm_func_fn, &job, "tcm-func");
  fprintf(stderr, "tcm func enter=%d (%s) fail=%d\n", job.enter_rc,
          k3rt_strerror(job.enter_rc), job.fail);
  expect(job.enter_rc == K3RT_OK && job.fail == 0, "a100 tcm readback");
  expect(k3rt_test_tcm_open_calls() == 1, "tcm opened once");
  expect(k3rt_test_tcm_mmap_calls() == 1, "tcm mapped once");

  __atomic_store_n(&flag_held, 0, __ATOMIC_RELAXED);
  __atomic_store_n(&flag_b_done, 0, __ATOMIC_RELAXED);
  zero(&ba, sizeof(ba));
  zero(&bb, sizeof(bb));
  open0 = k3rt_test_tcm_open_calls();
  {
    int ca = pthread_create(&tha, NULL, busy_a_fn, &ba);
    int cb = -1;
    if (ca == 0)
      cb = pthread_create(&thb, NULL, busy_b_fn, &bb);
    if (ca != 0 || cb != 0) {
      fprintf(stderr, "FAIL: busy pthread_create\n");
      g_fail = 1;
      __atomic_store_n(&flag_held, 1, __ATOMIC_RELEASE);
      __atomic_store_n(&flag_b_done, 1, __ATOMIC_RELEASE);
    }
    if (ca == 0)
      pthread_join(tha, NULL);
    if (cb == 0)
      pthread_join(thb, NULL);
  }
  fprintf(stderr, "busy A enter=%d alloc=%d B enter=%d alloc=%d (%s)\n",
          ba.enter_rc, ba.alloc_rc, bb.enter_rc, bb.alloc_rc,
          k3rt_strerror(bb.alloc_rc));
  expect(ba.enter_rc == K3RT_OK && ba.alloc_rc == K3RT_OK, "pair owner alloc");
  expect(bb.enter_rc == K3RT_OK, "sibling entered cpu 9");
  expect(bb.alloc_rc == K3RT_ERR_TCM_BUSY, "sibling TCM busy");
  expect(k3rt_test_tcm_open_calls() == open0, "sibling did not open");

  zero(&pair2, sizeof(pair2));
  start_join(tcm_pair2_fn, &pair2, "pair2");
  fprintf(stderr, "pair2 enter=%d fail=%d pair=%d\n", pair2.enter_rc, pair2.fail,
          pair2.pair);
  expect(pair2.enter_rc == K3RT_OK && pair2.fail == 0 && pair2.pair == 2,
         "cpu12 uses pair 2");
  expect(k3rt_test_tcm_open_calls() == 1, "second pair reused the mapping");

  bad = (k3rt_pool_t *)1;
  rc = k3rt_pool_create(&bad, K3RT_CLUSTER_A100, (int[]){3}, 1, 1, K3RT_WAIT_COND);
  expect(rc == K3RT_ERR_INVAL && bad == NULL, "A100 pool rejects cpu 3");
  bad = (k3rt_pool_t *)1;
  rc = k3rt_pool_create(&bad, K3RT_CLUSTER_X100, (int[]){8}, 1, 1, K3RT_WAIT_COND);
  expect(rc == K3RT_ERR_INVAL && bad == NULL, "X100 pool rejects cpu 8");
  bad = (k3rt_pool_t *)1;
  rc = k3rt_pool_create(&bad, K3RT_CLUSTER_X100, xcpus, 2, 0, K3RT_WAIT_COND);
  expect(rc == K3RT_ERR_INVAL && bad == NULL, "pool rejects 0 threads");

  run_pool("pool-x100-cond", K3RT_CLUSTER_X100, xcpus, 2, K3RT_WAIT_COND,
           K3RT_VLENB_X100);
  run_pool("pool-a100-cond", K3RT_CLUSTER_A100, acpus, 2, K3RT_WAIT_COND,
           K3RT_VLENB_A100);
  run_pool("pool-x100-spin", K3RT_CLUSTER_X100, scpus, 2, K3RT_WAIT_SPIN,
           K3RT_VLENB_X100);

  fprintf(stderr, "T6_CHECKS %s\n", g_fail ? "FAIL" : "PASS");
  run_experiment();
  return g_fail ? 1 : 0;
}

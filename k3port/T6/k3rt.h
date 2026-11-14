/*
 * libk3rt：SpacemiT K3 上把线程送进 X100 或 A100，并只在 A100 上分配本核对的 TCM。
 *
 * 作者机器：HXTJThinkPad，2026-11-14。本文件已写，未在任何机器上编译或运行。
 *
 * 编译约束（由 build_and_test.sh 执行，不要改）：
 *   k3rt.c      -march=rv64gc   （不能带 V，不能 -flto）
 *   k3rt_rvv.c  -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc
 *
 * 调用 k3rt_rvv_vlenb、k3rt_rvv_vsetvl_e8m1，或 k3rt_probe(out, read_vlenb=1)，
 * 都会在当前线程启用向量单元，并在线程局部变量里记一笔。
 * 记过之后，k3rt_thread_enter_a100 直接返回 K3RT_ERR_VECTOR_USED，
 * 不写 /proc/set_ai_thread，也不改亲和性。
 *
 * 库只看得见自己执行过的向量操作。调用方在库外用过向量指令时，库挡不住；
 * k3 内核 6.18.3（2026-11-14）也不挡。不要这样做。
 */
#ifndef K3RT_H
#define K3RT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
  K3RT_OK = 0,
  K3RT_ERR_INVAL = 1,
  K3RT_ERR_UNSUPPORTED = 2,
  K3RT_ERR_SYS = 3,
  K3RT_ERR_AFFINITY = 4,
  K3RT_ERR_VECTOR_ALREADY = 5,
  K3RT_ERR_CPU_CHECK = 6,
  K3RT_ERR_VLEN = 7,
  K3RT_ERR_TCM_NOT_A100 = 8,
  K3RT_ERR_TCM_MAP = 9,
  K3RT_ERR_NOMEM = 10,
  K3RT_ERR_NO_HMP = 11,
  K3RT_ERR_POOL = 12,
  K3RT_ERR_TCM_BUSY = 13,
  K3RT_ERR_STATE = 14,
  /* 本线程已经通过本库执行过向量操作。不是内核返回的错误。 */
  K3RT_ERR_VECTOR_USED = 15
};

/* cpu_or_mask：
 *   0..15                         单个 CPU 号
 *   K3RT_CPUS(m)                  m 的 bit c 表示 CPU c（只使用 bit 0..15）
 * 例：只绑 cpu 8 为 8；绑 cpu 8–11 为 K3RT_CPUS(0x0F00u)。
 * bit 16 是 API 标志，不是硬件寄存器，也不是 TCM 偏移。
 */
#define K3RT_CPU_MASK_FLAG 0x10000u
#define K3RT_CPUS(mask) (K3RT_CPU_MASK_FLAG | ((uint32_t)(mask) & 0xFFFFu))

enum {
  K3RT_CLUSTER_X100 = 1,
  K3RT_CLUSTER_A100 = 2
};

enum {
  K3RT_WAIT_COND = 0, /* 测试：条件变量，睡眠等待 */
  K3RT_WAIT_SPIN = 1  /* 实时：忙等，不睡眠 */
};

/* CSR vlenb 的字节数。X100 = 32（256 位），A100 = 128（1024 位）。 */
#define K3RT_VLENB_X100 32u
#define K3RT_VLENB_A100 128u

typedef struct k3rt_info {
  int is_k3;       /* stat(/proc/set_ai_thread) 成功。不 open。 */
  int tcm_node;    /* 1：stat(/dev/tcm) 为字符设备；0：没有这个节点；-1：stat 失败。不会 open。 */
  int no_hmp_env;  /* SPACEMIT_NO_HMP 被设成非空且首字符不是 '0' */
  int current_cpu; /* 失败时为 -1 */
  int online[64];
  int nonline;
  int x100[16];
  int nx100;
  int a100[16];
  int na100;
  size_t vlenb;    /* 仅 vlenb_valid==1 时有意义 */
  int vlenb_valid; /* 1 表示本次 probe 读了 vlenb，调用线程的向量单元已被启用 */
} k3rt_info_t;

int k3rt_probe(k3rt_info_t *out, int read_vlenb);
int k3rt_current_cpu(void);
const char *k3rt_strerror(int err);
int k3rt_last_errno(void);

/* 本线程还没通过本库用过向量指令时才能调用。
 * 成功返回时：当前 CPU 在请求的集合内且属于 A100，vlenb==128。
 * 库内已经用过向量指令：返回 K3RT_ERR_VECTOR_USED，不写 proc，不改亲和性。
 * 失败时不要继续把这个线程当目标核使用。
 *
 * k3rt_note_vector_used 是标量函数，供 k3rt_rvv.c 在向量指令之前调用。
 * 它本身不是向量指令。调用方不要用它来掩盖库外的向量指令。
 */
void k3rt_note_vector_used(void);
int k3rt_thread_enter_a100(uint32_t cpu_or_mask);
int k3rt_thread_enter_x100(uint32_t cpu_or_mask);
int k3rt_thread_cluster(void); /* 0、K3RT_CLUSTER_X100 或 K3RT_CLUSTER_A100 */

/* 下面两个函数在 k3rt_rvv.c 里，会启用当前线程的向量单元。 */
size_t k3rt_rvv_vlenb(void);
size_t k3rt_rvv_vsetvl_e8m1(size_t n);

typedef void (*k3rt_task_fn)(void *arg);
typedef struct k3rt_pool k3rt_pool_t;

int k3rt_pool_create(k3rt_pool_t **out, int cluster,
                     const int *cpus, int ncpus, int nthreads, int wait_mode);
int k3rt_pool_submit(k3rt_pool_t *pool, k3rt_task_fn fn, void *arg);
int k3rt_pool_wait(k3rt_pool_t *pool);
int k3rt_pool_destroy(k3rt_pool_t *pool);

/* 只有 k3rt_thread_enter_a100 成功过的线程可以调用。
 * 按调用线程当前 CPU 选择它所在核对的两个 TCM 块。
 * X100 或尚未进入 A100：返回 K3RT_ERR_TCM_NOT_A100，不 open、不 mmap、不读写 /dev/tcm。
 * align 必须是 2 的幂。实际粒度是 64 字节；比 64 小的对齐会得到 64 字节对齐的指针。
 * 同一核对同一时间只允许一个线程持有未释放的块。
 */
int k3rt_tcm_alloc(size_t size, size_t align, void **out_ptr);
int k3rt_tcm_free(void *ptr);

#ifdef K3RT_TEST_HOOKS
unsigned long long k3rt_test_tcm_open_calls(void);
unsigned long long k3rt_test_tcm_mmap_calls(void);
unsigned long long k3rt_test_tcm_reject_calls(void);
/* 指针落在哪个核对的窗口里。映射还不存在或指针不在窗口内时返回 -1。不解引用。 */
int k3rt_test_tcm_ptr_pair(const void *ptr);
/* write_ai_tid 里 SYS_write 被调用的次数。登记被库拒绝时不变。 */
unsigned long long k3rt_test_ai_write_calls(void);
/* k3rt_thread_enter_a100 成功返回的次数。不含下面的 raw 入口。 */
unsigned long long k3rt_test_a100_enter_ok(void);
/* 测试专用：不看向量记账，写 proc 并绑到 A100。不读 vlenb，不碰 /dev/tcm，
 * 也不把线程标成已进入 A100，因此随后的 TCM 分配仍会被拒绝。
 */
int k3rt_test_raw_enter_a100(uint32_t cpu_or_mask);
/* 在 k3rt_rvv.c。向 v8、v9 装入已知图样并回读。cap 由函数内部限制为 128。 */
int k3rt_test_vreg_fill(size_t *vlenb_out, int *readback_ok);
/* got8/got9 各至少 8 字节，写入读回的前 8 字节。prefix_match：1 一致，0 不一致。
 * extra_zero：超出 before 的字节是否全 0；没有超出时为 -1。
 */
int k3rt_test_vreg_check(size_t before, size_t *vlenb_out, int *prefix_match,
                         int *extra_zero, unsigned char *got8, unsigned char *got9);
#endif

#ifdef __cplusplus
}
#endif

#endif

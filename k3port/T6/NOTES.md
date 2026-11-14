# T6 `libk3rt`（离线）

- 作者机器：HXTJThinkPad，2026-11-14。试验板 `k3` 这次没连，本目录所有文件都是**已写、未编译、未运行**。
- 没有在 HXTJThinkPad 上调用 gcc，没有 ssh / scp，没有改 `survey/`、`oai-patch/`、`k3port/verify.sh`、`k3port/parse_meas.py`。
- 不改 OAI 源码，所以没有 `apply_T6.py`。接入方案只写在下面，没有实现。

## 文件

| 路径（HXTJThinkPad） | 状态 |
|---|---|
| `012-oran/_shared/spacemit-k3-oai-l1/k3port/T6/k3rt.h` | 已写，未编译 |
| `k3port/T6/k3rt.c` | 已写，未编译。必须 `-march=rv64gc`，不能带 V |
| `k3port/T6/k3rt_rvv.c` | 已写，未编译。库里唯一允许出现向量指令的文件 |
| `k3port/T6/test_k3rt.c` | 已写，未编译。主体 `-march=rv64gc` |
| `k3port/T6/build_and_test.sh` | 已写，未在 k3 上运行 |
| `k3port/T6/NOTES.md` | 本文件 |

上板后把整个 `T6/` 拷到 k3 的 `/opt/oai/k3_port/T6/`，在 k3 上执行：

```bash
bash /opt/oai/k3_port/T6/build_and_test.sh
```

脚本自己会 `taskset -c 4-7`。不要用 `a100_exec.py` 启动 `test_k3rt`：那个启动器先把进程放到 A100，主线程和“先执行向量指令再登记”的反向检查都会失真。结果写到 `/opt/oai/k3_port/results/T6_selftest_*.txt`（k3），最后一行是 `SELFTEST T6 PASS` 或 `SELFTEST T6 FAIL: …`。

## 行为（和现有写法的对应关系）

登记协议沿用已经在 k3 上用过的三处，不另造：

- `oai-patch/common/utils/spacemit_hmp.c`：`open("/proc/set_ai_thread")` + 十进制数字、不带换行，再 `sched_setaffinity(0, …)`。`SPACEMIT_NO_HMP` 非空且首字符不是 `0` 时不去 A100。
- `survey/tests/a100_exec.py`：父进程把 `os.getpid()` 写进 `/proc/set_ai_thread`，再 `taskset` 子进程。子进程继承标记。dmesg 里针对 python 自己的 `vector has been enabled already!!!` 不影响子进程（`STRATEGY_261114` 2.7）。
- `NOTES_261111_feasibility.md` 第 6 节和 9b：登记按**线程号**，必须在该线程第一条向量指令之前。`STRATEGY_261114` 第 1 层写的是同一句话。

因此本库对**调用线程**写 `gettid()`。主线程上 `gettid()==getpid()`，和上面两处已经跑过的数字相同。

**2026-11-14 09:43，k3，内核 6.18.3-generic，结果文件 `/opt/oai/k3_port/results/T6_selftest_*.txt` 当时最新一份。** 两条和原来假设不符的内核行为：

- 事实 A：`hmp_set_ai_thread: … vector has been enabled already!!!` 对每个成功登记的新线程都会出现。那次新增 8 条，对应 8 个调用了 `enter_a100` 的线程（包括用户函数第一条就是 `enter_a100` 的线程和线程池工人）。这些线程都到了 cpu 8–15，`vlenb=128`。这条消息不代表登记失败。新线程在进入用户函数之前，向量状态就已经是“启用”。是父线程继承，还是 glibc 的线程启动代码，这次没查出来。新建 pthread 写自己的 TID 可以进 A100。
- 事实 B：已经在 X100 上执行过向量指令的线程，再调 `enter_a100`，内核不拒绝。那次反向检查先在 cpu 4–7 上跑了 `vsetvl`（vl=32），然后 `enter_a100(8)` 返回 0，线程到了 cpu 8。`K3RT_ERR_VECTOR_ALREADY` 那条“内核用 EINVAL 挡住”的路径在这个内核上走不到。

库因此自己记账。线程只要经本库执行过向量操作（`enter_x100` 成功路径上读 `vlenb`、任何 `k3rt_rvv_*`、`k3rt_probe(..., 1)`），`k3rt_note_vector_used()` 就在线程局部变量里记一笔。之后 `enter_a100` 返回 `K3RT_ERR_VECTOR_USED`，不写 `/proc/set_ai_thread`，不改亲和性。记账函数在 `k3rt.c`（`-march=rv64gc`），只是一次普通存储；向量指令仍只在 `k3rt_rvv.c`。库挡不住“调用方在库之外用过向量指令”，内核也不挡。那是调用方的义务。

已经在 cpu 8–15 上的线程不再写 `/proc/set_ai_thread`，只把亲和性收紧到请求的集合并核对 `vlenb==128`。事实 A 说明第一次成功登记也会打印那条 dmesg；第二次写入没有测过，所以仍然不写。

`/dev/tcm` 只抄了下面这些，没有 ioctl，也没有“只映射一个核对”的偏移：

| 数字 / 调用 | 出处 |
|---|---|
| `open("/dev/tcm", O_RDWR)` | `survey/tests/tcm_bench.c` |
| `mmap(NULL, 0x300000, PROT_READ\|PROT_WRITE, MAP_SHARED, fd, 0)` | 同文件；内核行在 `survey/k3_probe2_20261114.txt`：`direct mmap phys 0x0 size 0x300000 block_size 0x60000 block_num 8 via /dev/tcm` |
| 8 块 × `0x60000` | 同两处。`tcm_bench.c` 用 `tcm + b * 0x60000` |
| 核对 p = cpu 8+2p 与 9+2p 拥有块 2p、2p+1（768 KiB） | 任务卡；和 `STRATEGY_261114` 2.2 对得上：cpu8 的快块是 0 和 1，cpu12 的快块是 4 和 5 |

分配器映射整段 3 MiB（只有这一种调用有出处），但只把本核对的 `0xC0000` 字节交给调用者，不读不写其余块。fd 在映射成功后保持打开，直到进程结束。`tcm_bench.c` 是 `munmap` 之后才 `close`，没有“映射还在时 close”的记录。

X100、或者还没有 `k3rt_thread_enter_a100` 成功过的线程调用 `k3rt_tcm_alloc` / `k3rt_tcm_free`：直接返回 `K3RT_ERR_TCM_NOT_A100`。这条路径不 `stat`、不 `open`、不 `mmap`。探测设备只在 `k3rt_probe` 里 `stat("/dev/tcm")`。测试编译加 `-DK3RT_TEST_HOOKS` 后可以读 open / mmap / reject 计数，自测用计数证明 X100 没有打开设备。

同一核对同时只允许一个线程持有未释放的块（`STRATEGY_261114` 第 1 层）。同一线程可以多次分配。全部释放后，核对的另一个线程可以再拿。粒度 64 字节，最多 256 次同时存活的分配，这是库自己的策略，不是从驱动读到的对齐要求。

## 进入 A100 之前为什么还没有向量指令

分四层，都写在 `build_and_test.sh` 里，本机没有跑过 objdump：

1. **翻译单元分开。** `k3rt.c` 和 `test_k3rt.c` 用 `-march=rv64gc`，源文件里有 `#error`，一旦带上 V 就编不过。`k3rt_rvv.c` 才 `#include <riscv_vector.h>`。不使用 `-flto`，避免把 `k3rt_rvv_vlenb` 内联进登记函数。链接加 `-Wl,-z,now`，动态链接器在主线程启动时做完重定位，工人线程第一次调用不再进解析器。
2. **登记函数自己不发向量指令。** `k3rt_thread_enter_a100` 在 `sched_setaffinity` 成功且 `SYS_getcpu` 落在 8–15 之前，只做手写十进制、`syscall(SYS_openat/write/close/gettid/sched_*)` 和字节循环清掩码。不用 `CPU_ZERO` / `CPU_SET`（那是 `__builtin_memset`），不用 `snprintf` / `memcpy` / `strlen` / `getenv`。`SPACEMIT_NO_HMP` 用手写比较 `environ`。编译还有 `-fno-tree-vectorize -fno-tree-loop-vectorize -fno-tree-loop-distribute-patterns -fno-builtin -fno-stack-protector`。脚本用 `objdump -d` 检查 `k3rt.o` 和 `test_k3rt.o`：出现向量助记符，或出现 `memcpy` / `memset` / `strlen` / `snprintf` 一类调用，就 `SELFTEST T6 FAIL`，测试程序不会跑。
3. **第一条向量指令的位置。** 绑核并且 CPU 核对通过之后，才调用 `k3rt_rvv_vlenb()`（`csrr vlenb`，在带 V 的文件里）。核对失败时先把亲和性改回去，不读 `vlenb`。`vlenb` 不是 128 就返回 `K3RT_ERR_VLEN`，不把线程标成已进入 A100，因此也不会去打开 TCM。读过 `vlenb` 之后不再迁回 X100（`NOTES_261111` 第 6 节：跨类迁移会损坏向量上下文）。
4. **测试程序把主线程和 RVV 分开。** 主线程可以 `k3rt_probe(..., 1)` 读自己的 `vlenb`（这一下会给主线程记账，它留在 X100，不再进 A100）。新建线程的用户函数第一条调用是 `k3rt_thread_enter_*`，或者在反向检查里是 `k3rt_rvv_vsetvl_e8m1`。反向检查现在验证库的记账：先经库在 X100 上执行向量操作，`enter_a100` 必须返回 `K3RT_ERR_VECTOR_USED`，线程仍在 cpu 0–7，并且 `k3rt_test_ai_write_calls()` 不变。

`a100_exec.py` 绕开这个问题的办法是另一条路：父进程登记后 `exec` 子进程，子进程的 `ld.so` 在已经位于 A100 时才跑。本库是进程内的 pthread，做不到那一步，所以上面用“标量翻译单元 + 登记完成前不调可能带 RVV ifunc 的 libc”来对齐 `spacemit_hmp.c` 的意图，并比它更少碰 `snprintf`。

`k3rt_probe(..., read_vlenb=1)` 会在**调用线程**上启用向量单元。要进 A100 的线程不要这样调用。CPU 列表探测本身不读 `vlenb`。

## 和 `spacemit_hmp` 的关系：替换，过渡期并存

长期用 `libk3rt` 换掉 `spacemit_hmp_bind_ai_thread`。`spacemit_hmp` 只处理主线程（`getpid()`），不建池，不分配 TCM，也不核对 `vlenb`。本卡不改 OAI，所以 `LDPCinit` 里的调用还在，两套暂时并存。

并存时，对当前 CPU 已经在 8–15 的线程不再写 `/proc/set_ai_thread`。新的工人线程仍然要写自己的 TID。若这个线程已经通过本库用过向量指令，`enter_a100` 直接返回 `K3RT_ERR_VECTOR_USED`。库外用过向量指令的线程，本库不会知道（事实 B）。

`SPACEMIT_NO_HMP=1` 两边一样：不去 A100。X100 的绑核不受这个变量影响。

## 以后怎么接进 OAI（只是方案）

依据 `PORTING_PLAN_261114.md` 2.4，不在这张卡里改 OAI。

- **A100，cpu 8–15，忙等池：** 只有手写宽向量的 LDPC 译码。建议 4 个工人，钉在 cpu 8、10、12、14，每对核一个译码器。每个工人 `k3rt_thread_enter_a100` 成功之后，用 `k3rt_tcm_alloc` 把四个消息缓冲和两个 LLR 缓冲放进自己那对核的 TCM（BG1 Z=384 大约 525 KiB，窗口 768 KiB，`PORTING_PLAN` T5）。这些线程上不要跑还没有手写 1024 位版本的 OAI 代码。
- **X100，cpu 4–7，实时用忙等、仿真用条件变量：** PHY 前端（FFT、信道估计、均衡、解调、编码）。
- **X100，cpu 0–3：** 主线程、L2/L3、控制、日志、还没移植的代码。不要在还可能迁去 A100 的线程上调用 `k3rt_rvv_vlenb` 或 `k3rt_probe(..., 1)`。
- 按 VLEN 选不同 LMUL 的核是下一步的事，这张卡没有做分发器。

## `TODO(k3-onboard)`

上一轮的三条都有了 k3 2026-11-14 09:43 的答案，代码里不再留这个标记：

1. 新建 pthread 写自己的 `gettid()` 可以进 A100。
2. 新线程进入用户函数之前，内核已经认为向量“启用”，dmesg 会打印，但登记成功，不妨碍进入 A100。原因没分成继承还是 glibc。
3. `tcm_bench.c` 那一组映射在这次自测里读回正确。仍然不要另造 ioctl 或偏移。

## 上板后第一件事

在 k3 上跑上面的 `build_and_test.sh`。先看最后一行，再看结果文件里的 `a100 enter`、`negative`、`x100 tcm` 和 `dmesg new lines`。编译或 objdump 检查失败时，测试程序不会启动。

自测覆盖：主线程探测；新线程进 A100 后 `vsetvl` 为 128（1024 位），长度 0、1、100、1000；新线程进 X100 后为 32（256 位）；先经库在 X100 上 `vsetvl` 再进 A100 必须得到 `K3RT_ERR_VECTOR_USED`、人还在 cpu 0–7、并且没有写 `/proc/set_ai_thread`；X100 分配 TCM 得到 `K3RT_ERR_TCM_NOT_A100` 且 open/mmap 计数不变；A100 分配、写入、读回、释放，以及 cpu9 在 cpu8 持有时得到 `K3RT_ERR_TCM_BUSY`；cpu12 的指针落在核对 2；条件变量池和忙等池的任务 CPU 与 `vlenb`。dmesg 里 `vector has been enabled already` 的新增条数只和 `A100_ENTER_OK` 对照，对不上打印 WARN，不判 FAIL。

测试程序最后有一段不计 PASS/FAIL 的观测：新线程在 X100 上把已知图样装进 v8、v9 并回读，然后用 `k3rt_test_raw_enter_a100` 绕过记账迁到 cpu 8，再读这些寄存器。输出以 `EXPERIMENT` 开头。这个线程不碰 `/dev/tcm`。出 SIGILL / SIGSEGV / SIGBUS 就记下信号并让该线程退出。

这不是和 SIMDe 原函数逐位对比的那种卡。运行时库没有对应的 OAI 原函数。浮点误差门限也不适用。

## 不确定的地方（风险从高到低）

1. **事实 A 的原因没查到。** 每个成功登记的新线程都会打印 `vector has been enabled already!!!`，但迁移成功。没有把“父线程在 `k3rt_probe(..., 1)` 里已经读过 `vlenb`，子线程继承这个状态”和“glibc 的 pthread 启动代码自己执行了向量指令”分开。不要为了消掉这条消息而在登记前先读 `vlenb`。
2. **带着 X100 向量寄存器迁到 A100 会怎样。** 事实 B 只说明内核让这种线程过去了，没有看寄存器里的值。自测末尾的 `EXPERIMENT` 是一次观测，不进 PASS/FAIL。它不碰 TCM。
3. **库外的向量指令。** 调用方不经过 `k3rt_rvv_*` / `enter_x100` / `probe(..., 1)` 就用了向量指令时，库的记账是 0，`enter_a100` 会照样写 proc 并改亲和性。内核也不拒绝（事实 B）。
4. **128 字节的亲和性掩码。** 与 glibc `cpu_set_t` 和 k3 上已经成功的 `taskset` 相同。若 `SYS_sched_setaffinity` 因 `nr_cpu_ids` 更大而 `EINVAL`，所有绑核都会失败。不要为了通过去改一个没量过的缓冲长度。
5. **TCM 的缓存属性没有用户态说明。** 标志与 `tcm_bench.c` 相同。2026-11-14 09:43 的标量读回是对的。若以后读回不对，先停，不要加没出处的 `mmap` 标志。
6. **64 字节粒度和“一核对一个使用者”** 是本库的策略。驱动没有写对齐要求。
7. **非 K3 上的退化** 靠“`stat` 不到 `/proc/set_ai_thread` 就不绑核、不读 `vlenb`”。没有在 HXTJThinkPad 上执行过。
8. **`vsetvl(0)` 在 09:43 那次是 0。** 这和 RVV 规范一致。以后若 intrinsic 变了，再改期望，不要提前放宽。

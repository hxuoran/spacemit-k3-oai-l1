# K3 在实时基站里该站哪个位置：策略与当日实测

- 日期：2026-11-14
- 会话机：`HXTJThinkPad`（只做编排，不跑计算）
- 试验板：`k3`（SpacemiT K3 Pico-ITX，Bianbu 4.0.4，内核 `6.18.3-generic`，USB NCM `192.168.77.1`）
- 本文所有“实测”数字都出自 `k3`，原始输出在同目录 `survey/`。别的机器的数只作量级参照，不并表。

## 0. 结论

**不要再让 K3 去和 GNR-D+VRB2、RTX 5090 Aerial 比 L1 吞吐。** 那条线上 K3 差一到两个数量级，LDPC 再优化也只是把差距缩小一些。我们做的 RVV LDPC（相对 SIMDe 约 4 倍）仍然有用，但它是一个必需件，不是卖点。

今天在板上测出来的四件事，才是这块板子真正的长处，而且正好对上 OpenLab 现在缺的东西：

1. **A100 那 8 个核天然就是一块实时隔离区。** 原厂非 RT 内核、没做任何隔离，A100 核的唤醒延迟最大 12–14 µs；同一时刻 X100 核是 203–229 µs。
2. **A100 的片上 TCM 是可用的，而且比缓存快。** 本核对的 TCM 块上拷贝 42 GB/s，普通内存 27.7 GB/s（1.5 倍）。我们之前 A100 输给 X100 的那部分正是内存搬运。
3. **X100 的向量密码很强。** 单核 AES-128-GCM 2.43 GB/s（约 19 Gbit/s），是不开扩展时的 35 倍。
4. **A100 跑通用代码很慢。** 发行版 FFTW 在 A100 上比 X100 慢 3.3 倍。A100 只在手写宽向量核上才有回报。
5. **（04:41 补）整条 PUSCH 链已在板上跑通，下一个瓶颈是 DFT，不是 LDPC。** 20 MHz 单层上行在 4 个 X100 核上 1071 µs（时隙 500 µs）；OAI 的 DFT 经 SIMDe 比同核 FFTW 慢 8–9 倍。跑通之前修了两个 riscv64 移植问题，其中一个会让所有传输块译错。见 2.6 节。

由此建议把 K3 放到四个位置，按优先级：

| 位置 | 做什么 | 为什么是 K3 | OpenLab 现状 |
|---|---|---|---|
| **A（主攻）** | 开放 RISC-V O-RU / Low-PHY 节点，7.2 split 的 RU 侧 | 低层 PHY 是定点流式计算；10GbE 带硬件时间戳；A100 是确定性核；整机 15–25 W（厂商口径，未测） | 10-31 的拓扑清单写明 RU 7.2 “planned, not deployed”，DU 的 8 个 E825-C 口全部无链路 |
| **B** | 5–20 MHz 一体化小站（整机 gNB） | RVA23 + RVV L1 的开放指令集小站；LDPC 已有 4 倍 | 没有 RISC-V 节点 |
| **C** | AI-RAN 边车 / dApp 推理节点（A100 + IME2 + TCM） | 与实验室 “AMX 边车路线 A” 同构，可做同模型每瓦对比 | AMX 边车已有 GEMM 数据，无第二种架构对照 |
| **D** | CU-UP / UPF / IPsec 安全网关（X100 向量密码） | 单核 19 Gbit/s AES-GCM，国密 SM4/SM3 也有硬件指令 | 无 |

“不落后于他们”的办法是不在同一条轴上追，而是做他们没有的那一块，并且接到他们的 DU 上。

## 1. 今天板上的状态（实测，k3，04:00 前后）

- 板子 03:55 左右重启过，`/opt/oai` 下的工作树停在 11-12 的状态：`libldpc_spacemit.so` 是 11-12 09:19 编的，只编了 `ldpctest`。
- **我在板上没有找到你 11-12 之后做的验证和 OAI 改动。** `/opt`、`/root`、`/home` 下比 11-12 11:00 新的文件只有 `.git/index` 和桌面会话日志；同步目录里也没有新文件。它们如果在别处，请告诉我位置。
- 系统完全是出厂形态：
  - 内核 `PREEMPT_DYNAMIC`，当前抢占模式 voluntary，`HZ=250`；
  - 没有 `isolcpus`，没有大页（`HugePages_Total=0`）；
  - 桌面在跑（sddm、labwc、lxqt）；
  - 没装 DPDK、UHD、linuxptp、rt-tests、numpy、onnxruntime 的 Python 包。
- 内核里该有的都已经编进去了：`VFIO`、`RISCV_IOMMU_SPACEMIT_K3`、`XDP_SOCKETS`、`HUGETLBFS`、`KVM`、`PTP_1588_CLOCK`、`NETWORK_PHY_TIMESTAMPING`。
- 硬件：
  - RTL8127 10GbE（驱动 `r8127 11.015.00-NAPI-PTP-RSS`，8 个 MSI-X 队列，报告支持硬件收发时间戳）；
  - 板载 GMAC（`st_gmac`，同样报告硬件时间戳），厂商另有一套 EtherCAT 实时网卡驱动 `dwmac-spacemit-ethqos-ethercat` 已在内核里；
  - `/dev/ptp0`、`/dev/ptp1`；
  - 三个 PCIe 根端口，`0000:00` 下面是空的；
  - `/dev/tcm`（3 MB，8 块 × 384 KiB）、`ai_dma`、`udma`；
  - 一个已挂接的 remoteproc `rcpu_rproc1`（实时小核）。
- Bianbu 的 apt 缓存里有现成的包（未安装）：`linux-image-6.18.3-rt`（候选 `6.18.3-1.0.10.4`）、`rt-tests`、`dpdk 25.11`、`uhd-host 4.9.0.1`、`linuxptp 4.4`、`spacemit-tcm`、`spacemit-runtime`、`spacemit-onnxruntime`、`llama.cpp-tools-spacemit`、`openblas-spacemit`、`eigen-spacemit`、`ddr-bw`。

原始输出：`survey/k3_survey_20261114.txt`、`survey/k3_probe2_20261114.txt`。

## 2. 今天的四组实测（k3，2026-11-14 04:06–04:08）

脚本与源码在 `survey/tests/`，原始输出在 `survey/k3_quick_20261114/`。测试核：X100 用 cpu4/cpu5，A100 用 cpu12/cpu13/cpu8。

### 2.1 唤醒延迟（`jitter.c`，SCHED_FIFO 90，周期 500 µs，每组 12 秒 24000 个样本）

| 场景 | 核 | 平均 | p99.9 | p99.99 | 最大 | 超过 100 µs 的次数 |
|---|---|---:|---:|---:|---:|---:|
| 空闲 | X100 cpu5 | 4.0 µs | 19.3 µs | 164.3 µs | 202.7 µs | 4 |
| 空闲 | A100 cpu13 | 7.3 µs | 10.5 µs | 11.4 µs | 12.0 µs | 0 |
| 有负载 | X100 cpu5 | 4.2 µs | 90.9 µs | 221.4 µs | 228.8 µs | 23 |
| 有负载 | A100 cpu13 | 7.4 µs | 9.2 µs | 9.5 µs | 13.7 µs | 0 |

- 负载是 4 个 X100 核跑满 SHA-256，再加 1.5 GB 文件写盘。
- A100 稳的原因：厂商 HMP 内核只允许登记过的 “AI 线程” 上 cpu8–15，普通任务进不来。`/proc/interrupts` 里 A100 每核的定时器中断只有约 80 次，X100 是两万多次。
- 局限：每组只有 12 秒，负载没有压到 A100 自己的簇上。要当结论用，需要在 RT 内核和原厂内核上各跑 1 小时以上，并在 A100 邻核上加负载。

### 2.2 TCM 对比普通内存（`tcm_bench.c`，RVV e8m4 拷贝，121344 字节 = BG1 Z=384 的一个消息缓冲）

| 核 | 位置 | 拷贝 | 读 |
|---|---|---:|---:|
| A100 cpu8 | 堆 → 堆 | 27.7 GB/s | 42.3 GB/s |
| A100 cpu8 | 本核对的 TCM 块（0、1）内部 | 41.9 GB/s | 53.7 GB/s |
| A100 cpu8 | 别的核对的 TCM 块（2–7） | 0.31 GB/s | 0.31 GB/s |
| A100 cpu12 | 本核对的 TCM 块（4、5）内部 | 41.9 GB/s | 53.7 GB/s |
| X100 cpu4 | 堆 → 堆 | 18.0 GB/s | 19.8 GB/s |
| X100 cpu4 | 任意 TCM 块 | 0.01 GB/s，**回读数据不对** | — |

- 块的归属：cpu8 对应块 0、1，cpu12 对应块 4、5。推断规律是第 p 对核（cpu 8+2p、9+2p）用块 2p、2p+1，只验证了 p=0 和 p=2。
- 访问别的核对的块慢 100 多倍，必须只用自己的。
- **X100 不能用 TCM**：写进去再读出来与源数据不一致。网上有文章说 X100 读 TCM 有 1.14 GB/s，在这块板上不成立。
- **这一项是我做得不稳妥的地方。** 驱动把物理地址 0 起的 3 MB 直接映射给用户态，这段地址在 X100 上并不是 TCM，我在 X100 上的那次写入落到了哪里不清楚。板子之后正常工作了约 13 分钟，04:21 USB 链路掉线（11-11、11-12 没做这项测试时也掉过）。恢复后查了上一次启动的内核日志，没有 oops 或 panic，只有 Type-C 控制器的重连记录，没有证据把掉线和这次写入联系起来；写入落在哪里仍然不清楚。`tcm_bench.c` 已改成在非 A100 核上不碰 TCM。已记入反思日志 R-20261114-01。
- 一个 A100 核对有 768 KiB。BG1 Z=384 一个码块的全部解码状态约 525 KiB（四个约 118 KiB 的消息缓冲加两个约 26 KiB 的 LLR 缓冲，按 316 条边 × 384 和 68 列 × 384 估算），放得下。

### 2.3 向量密码（OpenSSL 3.5.5，`openssl speed -evp`，单核，16384 字节块）

| 算法 | X100 | X100 关扩展（`OPENSSL_riscvcap=rv64gc`） | 倍数 | A100 |
|---|---:|---:|---:|---:|
| AES-128-GCM | 2428 MB/s | 70 MB/s | 34.5× | 1563 MB/s |
| AES-128-CTR | 2808 MB/s | 107 MB/s | 26.1× | 2084 MB/s |
| SHA-256 | 1557 MB/s | 149 MB/s | 10.4× | 423 MB/s |
| SM4-CTR | 375 MB/s | 79 MB/s | 4.8× | 74 MB/s |
| SM3 | 397 MB/s | 159 MB/s | 2.5× | 130 MB/s |
| ChaCha20-Poly1305 | 381 MB/s | 192 MB/s | 2.0× | 114 MB/s |

- 密码这件事该交给 X100。A100 全线更慢，SM4 在 A100 上和不开扩展差不多。
- 1024 字节小包时 X100 的 AES-GCM 是 971 MB/s，AES-CTR 是 2416 MB/s。

### 2.4 发行版 FFT 基线（FFTW 3.3.10 单精度复数，`fftbench.c`）

| 点数 | X100 cpu4 | A100 cpu12 | 14 个符号在 X100 上的耗时 |
|---|---:|---:|---:|
| 1024（20 MHz @ 30 kHz） | 10.2 µs | 29.1 µs | 143 µs |
| 2048（40 MHz） | 22.5 µs | 72.0 µs | 315 µs |
| 4096（100 MHz） | 57.1 µs | 188.6 µs | 800 µs |

- 30 kHz 子载波间隔下一个时隙是 500 µs。20 MHz 和 40 MHz 用现成 FFTW、每天线一个核就够；100 MHz 单核放不下，要手写 RVV 定点 FFT 并且多核。
- 这是浮点库的基线，不是 OAI 自己的定点 DFT。OAI 的 DFT 在 RISC-V 上目前只能走 SIMDe，还没测。

### 2.5 之前已有的数据（k3，11-12）

- LDPC 解码 BG1 K'=8448 R=1/3：SIMDe@X100 约 2150 µs → RVV@X100 531 µs、RVV@A100 581 µs。见 `BENCH_X100_VS_A100_261112.md`。
- 寄存器内 FMA：A100 22.8 GFLOP/s，X100 8.27 GFLOP/s（2.76 倍）。见 `roofline_result_20261112.txt`。

把这些放在一起，A100 的画像很清楚：**寄存器里算得快、TCM 里搬得快、调度上最稳，通用代码最慢。** 用它的正确方式是手写宽向量核、数据放 TCM、线程钉死。

### 2.6 整条 PUSCH/PDSCH 链的时隙耗时（`nr_ulsim`、`nr_dlsim`，k3，04:39–04:41 补测）

条件：OAI `develop`（提交 `dfb296a`，合并 `integration_2026_w45`）加我们的补丁；X100 的 cpu4–7（`taskset`），原厂非 RT 内核，桌面在跑，没做隔离；30 kHz 子载波，时隙 500 µs；MCS 16、1 层、1 发 1 收、AWGN 25 dB；每点 100 个时隙，**全部 BLER 为 0、一轮 HARQ 通过**。LDPC 之外的 PHY 仍是 x86 SIMD 经 SIMDe 翻译。原始输出在 `survey/k3_results_20261114/`。

**先说两个必须修的移植问题**（否则仿真器跑不起来或全部译错，详见 6 节路线 B）：

1. `libdfts.so` 在 riscv64 上是空模块，启动即报 `undefined symbol: dft_implementation`。
2. 分段编码器的比特打包依赖 x86 MMX 语义 `_mm_srli_pi32(x, 32) == 0`。SIMDe 在 riscv64 上不保证这一点（`survey/tests/mmx_shift_test.c` 实测移 32 位等于不移），发射端每个码块都被写坏，所有传输块 CRC 失败。

上行，gNB 接收，单线程（`-C` 默认 0）：

| 带宽（PRB） | LDPC 库 | 接收总耗时 | 其中前端（信道估计 / 符号处理） | 其中译码总计 | 每码块 × 码块数 |
|---|---|---|---|---|---|
| 20 MHz（51） | SIMDe | 3384 µs | 565（171 / 379） | 2818 | 870 × 3 |
| 20 MHz（51） | RVV | **1507 µs** | 568（172 / 379） | 938 | 243 × 3 |
| 40 MHz（106） | SIMDe | 6781 µs | 1175（372 / 773） | 5604 | 1035 × 5 |
| 40 MHz（106） | RVV | **3010 µs** | 1171（369 / 775） | 1837 | 282 × 5 |
| 100 MHz（273） | SIMDe | 17543 µs | 3018（941 / 1998） | 14521 | 1115 × 12 |
| 100 MHz（273） | RVV | **7563 µs** | 3014（935 / 2000） | 4545 | 284 × 12 |

上行，RVV LDPC，4 线程线程池（`-C 4`，同样 4 个 X100 核）：

| 带宽 | 接收总耗时（均值 / 中位数） | 前端 | 译码总计 | 每码块 |
|---|---|---|---|---|
| 20 MHz | 1071 / 1177 µs（851–1287，双峰） | 418 | 651 | 337 |
| 40 MHz | 1933 / 1940 µs | 795 | 1135 | 444 |
| 100 MHz | 3985 / 3944 µs | 1900 | 2080 | 386 |

下行（`nr_dlsim`，默认 LDPC 库，单线程）：

| 带宽 | gNB 发送 `PHY proc tx`（不含 OFDM 调制） | 其中 DLSCH 编码 / 预编码 | UE 侧每符号 DFT（`RX_DFT_STATS`） | 同核 FFTW（2.4 节） |
|---|---|---|---|---|
| 40 MHz（106） | 573 µs（中位数 561） | 370 / 134 | 205.6 µs（2048 点） | 22.5 µs |
| 100 MHz（273） | 1321 µs（中位数 1309） | 826 / 340 | 463.2 µs（4096 点） | 57.1 µs |

读这些数：

- **更正（05:00）：上面的“接收总耗时”不含 OFDM 解调。** 40 MHz 每符号 DFT 205.6 µs，14 个符号是 2878 µs，而 `RX PUSCH time` 总共才 1171 µs，装不下；解调是在这个计时器之外做的。真实的上行耗时比表里大得多，40 MHz 单线程约 3010 + 2878 ≈ 5.9 ms。下面凡是拿表里的数和 500 µs 时隙比的地方，都偏乐观。
- **整棵 OAI 是按基线 `rv64gc` 编的**（`-O2`，没有 `-march`；`plan_probe.txt`），除我们的 LDPC 库外没有向量指令。`perf` 采样里 `libdfts.so` 占 `nr_ulsim` 进程的 45.3%、`nr_dlsim` 的 34.5%（`perf_ul106_rvv.txt`、`perf_dl106.txt`）。移植计划见 `PORTING_PLAN_261114.md`。
- **RVV LDPC 在整链上的收益是 2.25–2.32 倍**（每码块 3.6–3.9 倍），三档带宽一致。
- **换上 RVV LDPC 之后，LDPC 已经不是唯一的瓶颈。** 20 MHz 单线程里前端 568 µs 自己就超过一个 500 µs 时隙，而这部分完全是 SIMDe 翻译的代码。
- **OAI 的 DFT 经 SIMDe 比同一颗核上的 FFTW 慢 8–9 倍**（2048 点 9.1 倍，4096 点 8.1 倍）。`RX_DFT_STATS` 可能含 FFT 之外的少量周边操作，所以这是上限估计；1024 点没有直接测。这是今天最值钱的一个发现：换掉 DFT 后端一处，上下行的 OFDM 调制解调都受益，路线 A 和 B 都要用。
- **阶段 0 的判据“20 MHz 单层 PUSCH 在 4 个 X100 核内放进时隙预算”按严格读法没过**：4 线程 1071 µs，约 2.1 个时隙。TDD 下上行时隙只占一部分，流水线也允许跨时隙，实际能不能实时要用 `nr-softmodem` 在 rfsim 下看，这个测试回答不了。
- 4 线程时每码块耗时反而变长（243 → 337 µs），四个核抢同一簇的 4 MB L2 或内存带宽是可能的原因，没有验证。
- 另有一处没弄明白：修好之前（全部译错）的每码块耗时比修好之后还短。那批数无效，没有引用，但原因没查。

### 2.7 同样的整链在 A100（VLEN 1024）上：能证明什么，不能证明什么（k3，04:47–04:50 补测）

条件同 2.6 节，单线程，只是换到 A100 的 cpu8–11，经 `survey/tests/a100_exec.py` 启动。启动方式单独验证过（`diag_vl_check.txt`）：子进程在 cpu9 上、`vlenb=128`；不登记直接 `taskset -c 8-11` 会被内核拒绝。dmesg 里的 `vector has been enabled already!!!` 针对的是 Python 进程自身，不影响子进程。八组全部 BLER 为 0。

| 项目 | 带宽 | X100（VLEN 256） | A100（VLEN 1024） | A100 / X100 |
|---|---|---|---|---|
| 每码块译码，SIMDe（未移植） | 20 / 40 / 100 MHz | 870 / 1035 / 1115 µs | 3127 / 3745 / 4027 µs | 慢 3.6 倍 |
| 每码块译码，RVV（已移植） | 20 / 40 / 100 MHz | 243 / 282 / 284 µs | 297 / 309 / 303 µs | 慢 22% / 10% / 6% |
| **移植带来的加速比（每码块）** | 20 / 40 / 100 MHz | **3.6 / 3.7 / 3.9 倍** | **10.5 / 12.1 / 13.3 倍** | — |
| 上行接收总耗时，RVV LDPC | 20 / 40 / 100 MHz | 1507 / 3010 / 7563 µs | 8001 / 15270 / 41172 µs | 慢 5.1–5.4 倍 |
| 其中前端（未移植，SIMDe） | 20 / 40 / 100 MHz | 568 / 1171 / 3014 µs | 5173 / 9681 / 26957 µs | 慢 8–9 倍 |
| 每符号 DFT（未移植，SIMDe） | 2048 / 4096 点 | 205.6 / 463.2 µs | 1575.9 / 3355.4 µs | 慢 7.2–7.7 倍 |
| 下行发送（未移植） | 40 / 100 MHz | 573 / 1321 µs | 3199 / 7394 µs | 慢 5.6 倍 |

A100 上 20 MHz 的前端两次运行差了约 12%（4618 与 5173 µs），X100 上同一项只差 1% 以内；A100 的数字抖动更大。

**能证明的**：把 OAI 的核从 x86 SIMD 翻译改成原生 RVV，在 VLEN 1024 的核上得到的加速比（10.5–13.3 倍）远大于 VLEN 256 的核（3.6–3.9 倍）。11-12 的微基准里也有宽向量直接赢的核（硬判决打包 A100 1.9 µs 对 X100 3.4 µs）。

**不能证明的**：

- “VLEN 1024 的核绝对更快”。移植后的 LDPC 每码块 A100 仍比 X100 慢 6–22%。A100 的加速比更大，是因为它跑未移植代码的起点差 3.6 倍，而不是因为移植后的终点更好。
- “移植后整机更快”。只移植了 LDPC，其余代码在 A100 上慢 7–9 倍，所以整链 A100 比 X100 慢 5 倍多。
- “差别来自 VLEN”。A100 和 X100 除了向量宽度，主频、缓存、流水线都不同，这块板子没法把 VLEN 单独分离出来，赢了输了都不能只归因于 VLEN。

**离“A100 的 LDPC 快过 X100”还差 6–22%**。已知还没用上的是 TCM（2.2 节，本核对的块上拷贝快 1.5 倍）和分层译码。

## 3. 外部进展：别人做到哪了

我不确定你说的 “OAI 团队” 是 EURECOM 上游还是 OpenLab 里做 GNR-D/VRB2/Aerial 的那条线，两边都查了。

**上游 OAI（Duranta）**，据 [2026 夏季 Workshop 幻灯片](https://openairinterface.org/wp-content/uploads/2026/06/Summer-2026-OAI-Workshop-Duranta.pdf)：
- 已有：下行 1.4 Gbps、上行 400 Mbps；7.2 前传支持多 RU；AAL 和 CUDA 的 LDPC 在线加速；Aerial L1；64 个 UE。
- 2026 Q2 路线图有 “Basic Cat-A OAI O-RU (simulated radio)”，Q4 有 Cat-B 7.2，2027 Q1 有数字波束赋形。仓库目录里有 `fronthaul/`（原生 OAI 7.2x 前传实现）和 O-RU 的可执行入口。
- CI 只覆盖 x86 和 ARM v8/v9，**没有 RISC-V**。我搜不到上游任何 RISC-V 或 RVV 的合并请求。这只是网页搜索的结果：从 HXTJThinkPad 经 7892 代理连 `gitlab.eurecom.fr` 失败，没能直接列出上游分支。
- SIMD 优化在往 ARM 走：LDPC 解交织和速率匹配有 AVX512/NEON 版（[MR !3825](https://gitlab.eurecom.fr/oai/openairinterface5g/-/merge_requests/3825)），DFT 有 AVX2 和 NEON/SVE2 的定点实现。

**OpenLab 自己的线**，据 `05-operations/ORAN_PLATFORM_BRIEF_GPT_20261105.md` 和 `ORAN_TOPOLOGY_INVENTORY_20261031.md`：
- GNR-D 上 OAI CU/DU + VRB2 LDPC，FlexRIC，RTX 5090 上 Aerial cuPHY 的离线基准已经跑通。
- 还没有的：RU（7.2 未部署）、Aerial 前传、多小区 GPU 基准、S-Plane（ZL30732 探测失败，PTP/SyncE 未启用）。

**RISC-V 上的基站，别人的情况：**
- [srsRAN 移植到 K1（8 核 X60）](https://www.linkedin.com/posts/juan-garrido-gallardo-348872187_risc-v-summit-poster-activity-7475520685633695744-CLQa)，PREEMPT_RT，守住了 1 ms 时隙；从 1 个 UE 加到 5 个时标量热点成为瓶颈，结论是必须向量化。这是 RISC-V Summit Europe 2026 的海报。
- [ASAP 2026 的一篇](https://2026.asap-conf.org/wp-content/uploads/2026/09/B-2-Zexu-Tan.pdf)用标准 RVV 做 2×2 和 4×4 的 MIMO MMSE 均衡，结论是能满足 LTE 和 5G FR1 的实时要求，同时指出两种 RVV 核之间有 2.5 倍差距，微架构起决定作用。
- 没有查到任何人在 K3 上跑 OAI 或做 RVV 的 LDPC。这一点上我们目前是领先的。

**K3 生态：**
- 厂商在 LPC 2026 的报告确认：上游内核只用 8 个 X100，16 核和 `/proc/set_ai_thread` 是厂商内核的 `CONFIG_SPACEMIT_HMP`；VLEN 不一致时跨簇迁移的结果是 “错”，不是 “慢”。
- 第三方在 A100 上的 LLM 数据：prefill 随核数近似线性，decode 在 4 核见顶、8 核反而下降。这和我们测到的内存带宽墙一致，也说明 **LLM 最多占 4 个 A100 核，另外 4 个可以给 PHY 核**。
- 厂商文档有现成的 RT 内核包、EtherCAT 主站（500 µs 周期）、以及在 RCPU1 上跑 RT-Thread（ESOS）做硬实时任务的开发指南。

## 4. 问题一：固件和软件怎么改

按风险从低到高分四层。前两层随时可回退。

### 第 0 层：系统配置（半天，可回退）

1. 关掉桌面：`systemctl set-default multi-user.target`。
2. 装 RT 内核：`apt install linux-image-6.18.3-rt`，回退方法是改 `/boot/env_k3.txt` 里的三行（厂商文档给了命令）。
   - **装完第一件事是确认 `/proc/set_ai_thread` 和 `/dev/tcm` 还在。** RT 内核包是否带 HMP，我没有查到，这是这一层最大的未知数。
3. 启动参数（同样写在 `/boot/env_k3.txt`）：只隔离 X100 的后四个核，`isolcpus=managed_irq,domain,4-7 nohz_full=4-7 rcu_nocbs=4-7 irqaffinity=0-3`，再加 2 MB 大页。A100 已经被 HMP 隔离，不用再写。
4. 把 RTL8127 的 8 个 MSI-X 中断钉到指定核。
5. 装 `rt-tests`、`linuxptp`、`dpdk`、`uhd-host`、`spacemit-tcm`、`spacemit-runtime`、`spacemit-onnxruntime`、`ddr-bw`。板子现在没有外网，需要再走一次 ThinkPad 的反向代理。
6. 主频：现在 X100 固定 2.2 GHz、A100 固定 1.8 GHz。数据手册写 X100 最高 2.4 GHz，厂商论文写 A100 在 2.1 GHz 收敛时序。差的这一档要改设备树的 OPP 表和电压，建议问厂商要，不建议自己改。

### 第 1 层：我们自己的运行时小库（1 周）

目前每个实验都在重复写 “登记 AI 线程、绑核、选 LMUL”。应该收成一个小库，OAI 线程池和以后所有内核都用它：

- **按线程登记 HMP。** `/proc/set_ai_thread` 收的是线程号。必须在该线程执行第一条向量指令之前登记，否则内核会打印 `vector has been enabled already!!!`（今天的 dmesg 里每次都有）。
- **每簇、每核对的固定工作线程池**，线程不回调度器。
- **TCM 分配器**：只给线程分它自己核对的块；同一时间一个核对只允许一个使用者。
- **按 VLEN 分发内核**：X100 用 e8m2/m4，A100 用 e8m4 加整向量循环移位，这些 11-12 已经测定。

### 第 2 层：把 LDPC 改成 A100 的样板（1–2 周）

- 消息缓冲搬进 TCM。按 2.2 的数据，A100 上 `cn2bn`/`bn2cn` 每迭代约 37 µs 的搬运有望降到约 25 µs，A100 整段解码有望从 581 µs 降到 510 µs 上下，反超 X100 的 531 µs。**这是估算，还没在解码器里实测。**
- 换成分层译码，状态只剩 CN 消息和 LLR（约 150 KiB），一个 384 KiB 的块就能放一个完整译码器，每个 A100 核一个。
- 4 个核对各跑一个码块，互不争用缓存通路。

### 第 3 层：固件（按需，风险最高）

- **RCPU1 上的 ESOS**（RT-Thread）：做 RU 侧的硬实时小事，例如 TDD 收发切换的 GPIO 时序、1PPS 对齐、看门狗。RCPU0 管电源，厂商明确说不要动。
- ESOS 的 tag 必须和 Bianbu 版本对应，厂商文档说不匹配会无法启动。**动之前先备好恢复介质。**
- OpenSBI、U-Boot、EC 固件没有改的理由。

### AI 相关的其他工作

- **IME2 做小模型的时隙级推理**：神经接收机、信道估计、CSI 压缩这类 int8 的小 CNN/MLP。A100 的 12 µs 确定性唤醒加 TCM，适合放 “每时隙一次” 的推理。先用 `spacemit-onnxruntime` 跑通，注意第三方指出要设 `accuracy_level=4` 才会真正走 IME2 的整型核。
- **IME2 做 MIMO 的矩阵运算**：厂商论文的表里 IME2 支持 fp16/bf16/fp32 的矩阵乘加。把 MMSE 均衡和预编码里的 Gram 矩阵交给它，是一个可以发文章的方向。前提是拿到 IME2 的指令文档和编译器支持，目前属于研究项，不排进主线。
- **板上 LLM 做 RAN 智能体**：厂商数据是 Qwen3-4B 在 A100 上约 11 token/s。可以作为 R260703（agentic RAN OS）的本地推理节点，20 瓦级，不出机房。
- **AI 和 PHY 同板共存**：LLM 占 2 个核对，PHY 核占另外 2 个核对，TCM 按核对分开。这是别的平台做不出来的演示。

## 5. 问题二：OAI 之外还能做什么

| 方向 | 内容 | 工作量 | 备注 |
|---|---|---|---|
| srsRAN / OCUDU 上 K3 | 第二套协议栈，BSD 许可；K1 上已有人移植 | 中 | OCUDU 有 AI-RAN 工作组，可以对接 |
| CU-UP / UPF / IPsec | PDCP 的 NEA2/NIA2、F1-U 和 N3 的 IPsec、国密 | 小 | OAI 的 CU 和核心网基本是标量 C，移植风险低 |
| 异构 O-Cloud 节点 | X100 有 H 扩展，KVM 和 IOMMU 都在；作为 SMO 的 O2 管理下的 RISC-V 工作节点 | 中 | OpenLab 的 O2 目前是 “planned” |
| xApp / rApp 宿主 | FlexRIC 的 xApp 加板上推理 | 小 | 与路线 C 合并 |
| 频谱监测与感知数据采集 | USB3 接 SDR，RVV 做信号处理 | 小到中 | 可给 OpenLab 攒数据集 |
| JSCC 边缘推理 | R260806 的 “CPU/AMX 边缘回放” 加第三个目标 K3/IME2 | 小 | 直接复用实验室已有计划 |
| 工业 5G 网关 | 板载 GMAC 的 TSN 和厂商 EtherCAT 主站，加一个 5G 终端 | 中 | 厂商已交付 500 µs 周期的 EtherCAT |
| 教学 | RVV 信号处理实验课 | 小 | — |

## 6. 问题三：怎么成为 OpenLab 实时基站的一部分

### 路线 A：RISC-V O-RU（主攻）

- **目标形态**：K3 跑低层 PHY（FFT/IFFT、加去循环前缀、PRACH 滤波、BFP 压缩），前面接一块 SDR 做射频，后面用 10GbE 走 7.2 前传接 GNR-D 上的 DU。
- **第一个可见的里程碑**：20 MHz、30 kHz、1 发 1 收，K3 的 O-RU 和 `.11` 上的 DU 建起 7.2 链路，终端附着。之后升到 40 MHz、2 发 2 收。
- **为什么先做这个**：
  - 它补的是实验室明确缺的那一块，不和 VRB2、Aerial 重复；
  - 低层 PHY 的计算量随带宽线性涨，20–40 MHz 在今天的基线上就放得下；
  - 上游刚有 Cat-A O-RU 和原生前传实现，移植对象是现成的。
- **已知的坑，都还没验证**：
  - RTL8127 的硬件时间戳精度够不够 7.2 的同步要求；板上没有 SyncE。DU 那边的 S-Plane 本身也还没通。
  - RTL8127 是电口，DU 的 E825-C 是 SFP 笼子，需要 10GBASE-T 的 SFP+ 模块。
  - DPDK 对 RTL8127 的轮询驱动支持情况不明。退路是 AF_XDP（内核已开 `XDP_SOCKETS`），或者在 `0000:00` 那个空的 PCIe 口上加一块 Intel 网卡。板上这个口的物理形态我没看到，需要你确认。
  - SDR：USB3 的 B210 最多到 56 MHz 带宽，双通道实际更低。100 MHz 需要 10GbE 的 USRP，而板上只有一个 10GbE 口。
  - 100 MHz 需要手写 RVV 定点 FFT。
- **2.6 节补测后的算术**（k3，X100 单核，每时隙 14 个符号、每天线每方向）：
  - 用 OAI 现在的 DFT（经 SIMDe）：40 MHz 是 14 × 205.6 µs ≈ 2.9 ms，100 MHz 是 14 × 463 µs ≈ 6.5 ms，都是时隙的好几倍，**不能用**。
  - 换成发行版 FFTW 的速度（2.4 节）：20 MHz 约 143 µs，40 MHz 约 315 µs，100 MHz 约 800 µs。也就是 20–40 MHz 一个核能带一根天线的一个方向，100 MHz 一根天线一个方向就要两个核。
  - 所以路线 A 的第一步是给 `libdfts` 换后端（FFTW 或手写 RVV）。这一步只算了 FFT，没算循环前缀、PRACH 滤波、压缩和收发包。

### 路线 B：5–20 MHz 一体化小站（并行的保底）

- `nr-softmodem` 加 B210 直接出一个小站。价值是 “开放指令集、20 瓦、国产核” 的整机演示，不是吞吐。
- 我们的 RVV LDPC 是这条路的第一块；接下来的热点要等 `nr_ulsim` 的剖析结果，预计是解调、信道估计、DFT、极化码、加扰这些还在走 SIMDe 的部分。
- **`nr_ulsim` 和 `nr_dlsim` 今天在板上编通并跑通**：04:09 开编，04:17 完成，8797 步 0 失败，日志 `/opt/oai/build_ulsim_20261114.log`（k3）。
- **更正：我在本文第一版里写过“整条链靠 SIMDe 能编出来，不需要再补编译门”，这句是错的。** 当时只编了没跑。第一次运行就暴露两个问题，都已修（补丁脚本幂等，在 k3 的 OAI 树上留了 `.orig_k3` 备份，合并差异在 `survey/k3_results_20261114/k3_oai_fixes_20261114.diff`）：
  - `oai-patch/scripts/apply_dfts_riscv_simde.py`：`oai_dfts.c` 的 x86 条件编译加上 `__riscv`，并跳过 `<immintrin.h>`。修后 `libdfts.so` 从 9128 字节变成 709792 字节，导出 `dft_implementation`、`idft_implementation`。
  - `oai-patch/scripts/apply_segenc_riscv_shift.py`：`write_task_output()` 在 `__riscv` 下把 MMX 打包序列换成 64 位 C 移位（移位量 0–31，定义明确，与 x86 语义逐位等价）。其他架构不动。修后上下行 BLER 从 1 变成 0。
  - 第二个问题不限于 K3：凡是既非 x86、又非 aarch64、又没有 AVX512VBMI 的平台走的都是这条通用分支。可以作为补丁提给上游 OAI 或 SIMDe。
- **整时隙耗时已测到**，见 2.6 节。对这条路线的含义：20 MHz 单层上行 4 线程 1071 µs，离一个时隙还差一倍多；下一步的热点已经明确，按收益排是 DFT 后端（慢 8–9 倍）、PUSCH 符号处理、信道估计。

### 路线 C：AI-RAN 边车

- 和实验室的 “AMX 边车路线 A” 用同一个模型、同一份 KPM/MAC 数据，一边 AMX，一边 IME2，出每瓦对比。
- K3 没有板上功耗读数（没有 RAPL 一类的接口），要用墙插功率计。

### 路线 D：向量密码的用户面

- 最省事的一个可交付数字：OAI 的 CU-UP 或 UPF 跑在 K3 上，测 10GbE 下开加密的用户面吞吐。

### 阶段与判据

| 阶段 | 内容 | 过关判据 |
|---|---|---|
| 0（本周） | RT 内核与隔离；`cyclictest` 在 X100、A100 上各 1 小时带负载；用已编好的 `nr_ulsim`/`nr_dlsim` 测 20/40/100 MHz 的整时隙耗时 | RT 内核下 HMP 和 TCM 仍可用；X100 隔离核最大延迟进 50 µs；20 MHz 单层 PUSCH 在 4 个 X100 核内放进时隙预算 |
| 1（1–2 周） | TCM 版 LDPC；运行时小库；RVV 定点 FFT；RTL8127 的 PTP 对 DU 的偏差统计 | A100 解码快过 X100；4096 点 FFT 进 20 µs；PTP 偏差数据可用于判断能否做 7.2 |
| 2（2–4 周） | 按阶段 0、1 的数据在 A 和 B 之间定主次；O-RU 或小站首次空口 | 20 MHz 终端附着 |
| 3 | AI 边车与 PHY 同板；功耗；40 MHz、2×2 | 同板共存时 PHY 不丢时隙 |

阶段 1 的 PTP 结果如果不行，A 降级为 “K3 做低层 PHY 计算、定时交给外部”，主线切到 B。

**阶段 0 的进度（11-14 04:41）**：整时隙耗时已测（2.6 节），“20 MHz 单层 PUSCH 在 4 个 X100 核内放进时隙预算”按严格读法没过。RT 内核、隔离、长时间 `cyclictest` 还没做。按今天的数，阶段 1 里应该把“`libdfts` 换后端”提到最前面，它对 A 和 B 都是前提，而且同核的 FFTW 数字已经说明有 8–9 倍可拿。

## 7. 明确不做

- 把 K3 当 100 MHz DU 的 LDPC 主力，或者拿它的 PUSCH 时延去和 VRB2、Aerial 排名。
- 从 X100 核访问 `/dev/tcm`（读写都不做）；让 A100 跑通用库代码或密码。
- 一味把 LMUL 开到 m8（11-12 已测，m8 更慢）。
- 自己改 OPP 表超频；动 RCPU0。
- 把 VPU 接进 OAI。

## 8. 还不知道的事

1. 你 11-12 之后做的验证和改动在哪里，“不那么 promising” 具体是哪一项。
2. “OAI 团队的进展” 指上游还是 OpenLab 内部，具体是哪几项。
3. RT 内核包里有没有 HMP 和 TCM。
4. Pico-ITX 上空着的那个 PCIe 口的物理形态和通道数。
5. 手头有没有 SDR（B210 或其他）和 10GBASE-T 的 SFP+ 模块。
6. RTL8127 的 PTP 实际精度。
7. IME2 指令的文档和编译器支持能不能从厂商拿到。
8. 04:21 板子 USB 掉线的原因。04:29 恢复后已查（`survey/k3_postreboot_20261114.txt`）：上一次启动的内核日志没有 oops 或 panic，最后几行是 `fusb301 … missed detach, recovering / Error_Recovery`，板子一直活到你重启；重启后仍不通，重新插拔 USB 线才恢复。构建产物完好。现象指向 Type-C / USB gadget 链路，根因没查到。长任务一律在板上脱离会话运行、结果落 `/opt/oai/`。
9. 20 MHz 小站在 TDD 下能不能实时：要用 `nr-softmodem` 在 rfsim 下看，`nr_ulsim` 回答不了。
10. `nr_ulsim` 里 PUSCH 符号处理和信道估计各自慢在哪几个函数，还没做剖析。

## 9. 本次产出的文件（HXTJThinkPad 同步盘，`012-oran/_shared/spacemit-k3-oai-l1/`）

| 文件 | 内容 |
|---|---|
| `STRATEGY_261114_k3_realtime_gnb.md` | 本文 |
| `survey/k3_survey.sh`、`survey/k3_survey_20261114.txt` | 板子只读清点 |
| `survey/k3_probe2.sh`、`survey/k3_probe2_20261114.txt` | TCM、工具、apt 候选、构建目标清点 |
| `survey/tests/` | `jitter.c`、`tcm_bench.c`、`fftbench.c`、`a100_exec.py`、`k3_quick_tests.sh`；整链测试 `k3_ulsim_probe.sh`、`k3_ulsim_mt.sh`、`k3_ulsim_summary.sh`；排查用 `k3_bler_diag.sh`、`mmx_shift_test.c`、`k3_mmx_shift_test.sh`、`k3_segenc_fix_build.sh`、`k3_sim_meta.sh` |
| `survey/k3_quick_20261114/` | `jitter.txt`、`tcm.txt`、`crypto.txt`、`fft.txt` 四份原始结果 |
| `survey/k3_results_20261114/`（另有同名 `.tgz`） | 2.6 节的全部原始输出：`ulsim_*`、`dlsim_*`、`summary_valid.txt`；排查记录 `diag_*`；两个补丁的合并差异 `k3_oai_fixes_20261114.diff`；无效结果留档在 `failed_no_dfts/`（DFT 空模块）和 `invalid_bler1_before_segenc_fix/`（BLER 为 1），**这两个子目录里的数不能引用** |
| `survey/k3_postreboot_check.sh`、`survey/k3_postreboot_20261114.txt` | 板子恢复后的检查 |
| `oai-patch/scripts/apply_dfts_riscv_simde.py`、`apply_segenc_riscv_shift.py` | 两个 riscv64 移植补丁 |

板上副本：四组快测在 `/tmp/k3_quick_20261114/`（k3），已随重启清空；整链测试的脚本和结果在 `/opt/oai/k3_tests/`、`/opt/oai/k3_results_20261114/`（k3），重启后仍在。

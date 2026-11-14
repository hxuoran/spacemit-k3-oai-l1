**建议路线：先把 X100 单 CB 路径优化完整，再让 A100 通过固定 worker 池贡献吞吐。立即做计时修复、RVV circular copy、BN 融合、校验与硬判向量化；中期通过消除中间消息搬运、分层译码缩短延迟。不能把 VLEN=1024 当作四倍性能保证。**

已按要求请 GPT Astra 独立审视，并核对本地补丁、保存的 k3 日志及笔记所指的 OAI `dfb296a` 源码。本轮没有新增板上实测。以下收益是**实验预期或条件计算，不可直接相加、相乘**。

---

**首先修正当前性能模型，否则后续排序会失真。**

保存的日志中，20 次 decode 对应：

- `cnProc`、`cn2bnProcBuf`：100 次计时。
- `bn2cnProcBuf`：20 次计时。
- 界面显示平均迭代数：4。

这与 `dfb296a` 的实现吻合：循环外先执行一轮，随后最多执行 5 轮；空的函数式 `NR_LDPC_PROFILER_DETAIL(a)` 与 `#ifdef NR_LDPC_PROFILER_DETAIL` 混用，造成首轮和循环的计时覆盖不同；测试程序又对返回的迭代数减 1。**若板上控制流未另改，`-i 5` 跑满时实际执行 6 轮更新，而不是 4 轮。** [decoder 源码](https://github.com/openairinterface/openairinterface5g/blob/dfb296a/openair1/PHY/CODING/nrLDPC_decoder/nrLDPC_decoder.c)、[测试程序](https://github.com/openairinterface/openairinterface5g/blob/dfb296a/openair1/PHY/CODING/TESTBENCH/ldpctest.c)

应使用：

\[
T_{\rm CB}=T_{\rm fixed}+\sum_s N_s t_s,\qquad
\Delta T_s=N_s t_s(1-1/S_s)
\]

暂按 **6 轮、各轮 copy 时间接近当前测得值**估算：

| 条件计算 | X100 | A100 |
|---|---:|---:|
| 当前总耗时 | 893 µs | 1640 µs |
| 两个 mPass 合计 | ≈306 µs | ≈606 µs |
| 两个 mPass 加速 2× 后 | ≈740 µs | ≈1337 µs |
| 假设两个 mPass 完全免费 | ≈587 µs | ≈1034 µs |

因此：

- circular copy 值得立即优化，但**它本身不足以让 A100 必然反超 X100**。
- 未计时部分还包括 BN、校验、首末搬运等，不能全部归因于 memcpy。
- CN 仅快约 1.12×，只能说明宽向量优势没有转化为相同比例的速度；尚不能唯一判定为内存带宽瓶颈。

另一个硬件约束是：SpacemiT 的公开说明指出 A100 标量核独立、向量资源存在两两共享；厂商提交的 GCC 补丁将 A100 描述为双发射顺序执行核。**不能按“8 个 A100 线程＝8 套独立向量执行资源”推算吞吐。** [SpacemiT 架构说明](https://forum.spacemit.com/t/topic/935)、[厂商 GCC 补丁](https://sourceware.org/pipermail/gcc-patches/2026-June/722133.html)

下面按实施收益、风险和依赖排序。“阶段加速”只作用于该阶段，须乘以完整 profiling 得到的占比。

| 优先级 | 优化项 | 收益预期／评估尺度 | 风险与依赖 | 必须 A100 |
|---|---|---|---|---|
| P0 | 完整计时、实际迭代计数、计时单位核验 | 不直接加速；决定所有后续判断 | 低；最先完成 | 否 |
| P0 | 修复补丁部署与库加载验证 | 防止改了源码却测旧库 | 低；最先完成 | 否 |
| P1 | 两段连续 RVV circular copy | copy 阶段探索 **1.2–2.5×**；六轮模型下 X100 约省 **50–180 µs**、A100 约省 **100–360 µs** | 低；短拷贝、尾部和移位方向 | 否 |
| P1 | BN 循环交换、widening add、Pc/BN 融合 | BN 阶段探索 **1.1–1.6×** | 中；必须保持饱和位置 | 否 |
| P1 | `cnProcPc` 原生 RVV | 校验阶段探索 **1.2–3×**；总收益等待补齐计时 | 中；校验输入与 CN min-sum 不同 | 否 |
| P1 | CN 指令精简、低 degree 专用内核 | CN 探索 **1.05–1.3×**；六轮 X100 约省 **16–78 µs** | 低至中；ties、−128、寄存器压力 | 否 |
| P1/P2 | 按内核分别扫描 LMUL、展开和调度 | 相关阶段探索 **0–25% 降时**，可能倒退 | 中；与上述收益重叠 | 否，双核分别选型 |
| P1/P2 | 硬判、packed 输出、其他 LLR 搬运 RVV | 对应阶段探索 **1.2–3×** | 中；packed bit 顺序、CRC 契约 | 否 |
| P2 | 省略已无消费者的末轮 BN/mPass | 最多省末轮对应阶段时间 | 中；先检查 syndrome、CRC 的依赖 | 否 |
| P2 | LUT 预解码、持久 scratch、减少初始化 | 固定开销探索 **1.1–2×**；小 Z 更值得做 | 低至中；线程私有状态 | 否 |
| P2 | CN/BN 直接产生下一阶段所需布局 | 整体探索 **1.1–1.5×** | 中高；消除中间写回和重新读取 | 否 |
| P2 | 跨 CB 并行，复用 OAI worker | 2–8 个 X100 的吞吐探索目标 **1.5–6×**；不改善单 CB 算法延迟 | 中；带宽、排队、其他 L1 工作 | 否 |
| P2 | A100 独立池、异构任务分配 | 按当前单核时间，忽略争用的算术增量约为 8×X100 的 **54%**；真实增益可能小得多 | 中高；共享向量域、HMP、尾延迟 | 是 |
| P2/P3 | 紧凑 stride、tiling、对齐与 cache 冲突优化 | 整体探索 **0–20%**；小 Z、高码率通常更有空间 | 高；BG1/R13/Z384 基本没有 Z padding 可省 | 否 |
| P3 | Layered normalized/offset min-sum | 相同 BLER 下整体探索 **1.3–2.5×** | 高；独立译码后端和误码曲线验证 | 否 |
| P3 | 完善 syndrome/CRC 早停、检查频率 | 随真实更新轮数下降；例如 6→3，迭代部分约 **2×**；低 SNR 可能无收益 | 中高；已有早停不能重复计收益 | 否 |
| P3 | 多 CB SIMD batching | 吞吐探索 **1.2–2×**；小 Z 更有价值 | 高；打包、等待成批、迭代分歧 | 可选 |
| P3/P4 | 消息压缩、降低量化位宽 | 收益不确定；先看减少的流量是否超过解包成本 | 高；BLER、饱和、误检 | 否 |
| P4 | 软件预取、软件流水 | 先按整体 **0–5%** 评估 | 低至中；必须先证实访存延迟暴露 | 否 |
| P4 | 受支持的 A100 local memory/TCM 路径 | 暂不承诺倍数 | 高；须先确认用户态接口、容量和一致性模型 | 是 |
| P4 | Release、LTO/PGO、正确 tune 和别名信息 | 已有 intrinsics 上额外探索 **0–10%** | 中；以实际汇编和整段耗时为准 | 否 |
| P4 | Encoder RVV XOR/shift/batching | encoder 阶段探索 **1.5–3×**；**decode 收益为零** | 独立验证编码比特映射 | 否 |
| P4 | 单 CB 内多线程、跨阶段流水 | 不先承诺收益，可能更慢 | 高；每轮同步、cache 往返 | 否 |

**最先做以下五个可独立回滚的提交。**

1. **统一测量、部署和正确性基线。**

   修改板上 `nrLDPC_decoder.c`、`TESTBENCH/ldpctest.c`，以及本地两个 patch 脚本和 bench 脚本。

   用一个新的编译开关，例如拟新增的 `SPACEMIT_LDPC_PROFILE`，统一控制所有计时点；删除旧函数式宏与 `#ifdef` 的混用。只给 `ldpctest.c` 定义宏不能影响另外编译的 `.so`。运行时启用 `cpu_meas_enabled`，性能测试关闭 `NR_LDPC_DEBUG_MODE` 和文件 dump。

   每个 CB 记录全部阶段的调用次数、累计时间，以及真实 CN 更新轮数。覆盖初始化、两项输入搬运、CN、cn2bn、BN Pc、BN、bn2cn、syndrome、CRC、输出重排和硬判。先只修计数，**不要顺手减少实际迭代数制造加速**。

   以 `CLOCK_MONOTONIC_RAW` 端到端时间交叉核验现有计时。核对板上 `time_meas.h` 的返回单位，避免把已换算的纳秒再次除频率，也避免跨核类沿用错误的 `rdcycle` 换算。

   部署脚本有两个具体问题：`patch_cnproc()` 遇到 marker 就返回，会跳过新头文件复制；现有 bench 脚本没有调用 `apply_bnproc_rvv.py`。应先同步头文件再判断是否修改 dispatch，构建时同时应用 CN、BN 补丁，记录 OAI SHA、diff、编译命令、实际加载路径和 `.so` 哈希。[本地部署脚本，HXTJThinkPad](C:/Users/HXGLA/Documents/CodeBase/012-oran/_shared/spacemit-k3-oai-l1/oai-patch/scripts/apply_spacemit_ldpc_patch.py)

   验收：阶段累计与总时间基本闭合，未归因部分最好低于 5–10%；profile 开关的测量扰动单独报告。

2. **实现 RVV circular copy，保留当前布局。**

   新增 `nrLDPC_mPass_rvv.h`，在 `nrLDPC_mPass.h` 的两个公共 helper 下分发；这样 cn2bn、bn2cn 和输入 CN 初始化可以共用。

   原实现语义是：

   ```text
   circ:
     dst[0:Z-s] = src[s:Z]
     dst[Z-s:Z] = src[0:s]

   inverse:
     dst[s:Z] = src[0:Z-s]
     dst[0:s] = src[Z-s:Z]
   ```

   每段使用 `vle8/vse8` 连续加载存储，按返回的 VL 推进。跳过零长度段；`s=0` 直接走一次连续 copy。分别测试 e8m1、m2、m4、m8，并为很短的段保留 scalar/libc 候选，阈值由实测决定。

   第一版不引入 gather、不改 LUT、不全局替换 libc memcpy。后续再缓存 `(src_offset,dst_offset,len)` 描述符，减少每轮地址计算。

   必测全部支持 Z、每个合法 shift、源/目的不同对齐、guard bytes，以及正反移位组合。明确只支持原来的非重叠 copy，不能误用于原地旋转。

   `Z=384` 的整向量 gather 不是通用捷径：X100 即使 e8m8 也只有 256 个元素；e8 `vrgather.vv` 的索引只能表达 0–255。使用更宽索引又增加寄存器占用，应作为后续候选。[RVV gather 规范](https://docs.riscv.org/reference/isa/v20260120/unpriv/v-st-ext.html)

3. **优化 BN，并保持精确的饱和语义。**

   修改 `nrLDPC_bnProc_rvv.h` 的两个函数：

   - `nrLDPC_bnProc_rvv()` 改成 **tile 外循环、edge 内循环**，同一 posterior 向量加载一次。
   - `nrLDPC_bnProcPc_rvv()` 将显式 widen＋16 位饱和加法，替换为经过溢出证明的 widening add。
   - 增加 Pc/BN 融合版本：tile 内求和、窄化、保存 posterior，再生成各 edge extrinsic。

   当前 LUT 最大 BN degree 为 30，连同 channel 项，最坏绝对和上界是 `31×128=3968`，可在 int16 中精确累加。仍须保留最后的 int8 饱和。

   **等价优化必须保持：**

   \[
   q=\operatorname{sat8}(L+\sum_jr_j),\qquad
   e_k=\operatorname{sat8}(q-r_k)
   \]

   不能换成 `sat8(L + Σr − r_k)`；posterior 饱和时两者不同。

   检查 degree-1 的 extrinsic 是否完全没有消费者，若是，可以省其计算和写回；但 bn2cn 已跳过部分 degree-1 边，不能重复记账。融合后检查汇编 spill；m2 输入会使用 m4 的 widening 累加器，m4 输入则使用 m8，不能盲目增大 LMUL。

4. **补齐校验与硬判的 RVV 路径。**

   在 `nrLDPC_cnProc.h` 为 `nrLDPC_cnProcPc_BG1/BG2()` 增加 RVV 分发；在 `nrLDPC_bnProc.h` 为 `nrLDPC_llr2bit()`、`nrLDPC_llr2bitPacked()` 增加分发。

   现有校验检查的是：

   ```text
   sign(sat8(cnProcBuf + cnProcBufRes))
   ```

   对每条校验关系做 XOR，再判断是否存在失败 lane。**不能直接复用 CN 第一遍的 sign XOR**，因为被检查的数据不同。RVV 版本保持原有零/非零判据和有效尾元素，发现失败即可退出。

   普通硬判用 `<0` 比较后输出 0/1。packed 输出可使用 mask store，但必须保持原函数的字节内顺序：`bit7=a[8i] ... bit0=a[8i+7]`，不能直接把 RVV mask 的低位顺序当作 OAI 输出顺序。处理末尾不足 8 bit 的填充与 chunk 边界。[原硬判实现](https://github.com/openairinterface/openairinterface5g/blob/dfb296a/openair1/PHY/CODING/nrLDPC_decoder/nrLDPC_bnProc.h)

   CRC 路径已有完整 posterior 后，可研究把**原本相同的成功检查**放到不再需要的 BN extrinsic／bn2cn 之前，从而跳过最后一次工作。syndrome 当前依赖 Q/R 消息，不能照搬这个移动。新增 CRC 早停、替换原成功判据属于策略变化，应单独验收。

5. **精简 CN，再做每核独立的 LMUL/degree 选型。**

   修改 `nrLDPC_cnProc_group_2pass_rvv()`：

   - min1/min2 从 127 初始化，更新只经过 unsigned min，因此结果始终不超过 127；第二遍再次 clamp 到 127 可以证明为冗余。
   - 比较“取负 magnitude＋merge”与当前“构造 sign mask＋xor＋sub”，减少临时变量和指令。
   - 低 degree 使用编译期专用内核，尝试保留第一遍加载值供第二遍使用。
   - 高 degree 保持两遍流式处理，避免为了省 reload 而产生 spill。
   - 对两个独立 tile 的交错执行、部分展开做 A/B，尤其关注 A100 的依赖链和标量地址计算。

   e8 的 VLMAX 分别为：

   | LMUL | X100 | A100 |
   |---|---:|---:|
   | m1 | 32 | 128 |
   | m2 | 64 | 256 |
   | m4 | 128 | 512 |
   | m8 | 256 | 1024 |

   CN 先扫 m1/m2，低 degree 再试 m4；copy 可以扫到 m8。**每种内核分别选，不能整个 decoder 统一押注 m2 或 m8。** 也不能假定 `vsetvl(384)` 必然返回 `256+128`，循环必须使用实际返回值。

   当前 CN selftest 的随机范围不含 −128，且覆盖的 degree/Z 很有限。补充 −128、全零、重复最小值、全极值、各实际 degree 和非 VL 整倍数；先逐字节对照原实现，再看 BLER。

完成这五项后，再进入结构变化，建议按以下顺序推进。

**先消除中间消息搬运，再重写算法。** 当前最大 BG1 每个 edge buffer 为 `316×384=121344 B`，四个消息 buffer 合计约 474 KiB，另有 LLR scratch。优先让 CN 结果直接写入 BN 消费布局，BN 结果直接写入下一轮 CN 布局；使用每条 edge 的两段连续 store，避免逐字节 scatter。

这需要统一 edge 描述符，并审计所有消费者：现有 parity check 还读取 CN 输入与输出，不能删掉它仍依赖的 buffer。保留 flooding 调度先证明等价，再逐步减少 buffer 生命周期。紧凑 stride 对小 Z、高码率更有价值；**当前 Z384/R13 不应指望仅靠去 padding 获得大收益。**

**随后独立建立 layered 后端。** 保存 variable posterior 和旧 check message，按 layer 执行“减旧消息—计算新消息—更新 posterior”。在同一 BG/Z/码率、相同 BLER 目标下比较真实 check-node 更新量和时间。normalized/offset min-sum 参数、量化和饱和规则一起验证，不能只看平均迭代数下降。

消息压缩可研究保存每个 check 的 min1/min2、最小值位置与 sign bits，减少 R-message 流量；重建开销必须计入。4/6-bit 量化放在最后，RVV 不会自动让 nibble min-sum 获得两倍速度。

**并行以完整 CB 为调度单位。**

目前 `spacemit_hmp.c` 使用 `getpid()`，而 `sched_setaffinity(0,...)` 操作当前线程。扩展到 worker 前，应核实板上 `/proc/set_ai_thread` 接受的 task ID 语义，再使用正确 TID；`LDPCinit()` 只调用一次不能证明所有 worker 都已绑定。[本地 HMP 实现，HXTJThinkPad](C:/Users/HXGLA/Documents/CodeBase/012-oran/_shared/spacemit-k3-oai-l1/oai-patch/common/utils/spacemit_hmp.c)

实施要求：

- X100 与 A100 使用固定核类的独立 worker；每个 worker 独立 scratch、统计和临时输出。
- 初始化时核验实际 CPU、affinity、`vlenb`，检查 proc 写入长度与绑定返回值。
- `SPACEMIT_NO_HMP=1` 只是跳过绑定，X100 测试仍须显式 affinity。
- 在现有 `nrLDPC_coding_segment_decoder.c`／OAI thread pool 接口接入，避免嵌套线程池。
- 一个 CB 从开始到结束留在同一 worker；队列按预计完成时间和 deadline 分配。
- 分别测试 A100 同共享域、跨共享域的 1/2/4/8 worker，不能假定 CPU 编号相邻就一定共享。
- 留出其他 L1、I/O 和调度工作需要的 X100 资源，以整条 L1 deadline 为最终指标。

RVV 规范也明确限制带活跃向量状态的线程跨不同 VLEN hart 迁移。因此不要让同一线程在 CN、BN、copy 阶段间切换 X100/A100。[RVV 上下文约束](https://docs.riscv.org/reference/isa/v20260120/unpriv/v-st-ext.html)

A100-only 只有在真实 TB 延迟或整机 L1 资源利用更好时才采用；否则保留 X100 默认路径，以 A100 处理有充足 deadline 的独立 CB。按当前时间，即使忽略所有共享和争用，16 个线程的简单吞吐相加也只有约 **117 Mbps 信息比特**，多线程本身不会把当前实现直接推到 Gbps。

**测量必须区分内核速度、译码质量和实时吞吐。**

建议保留三组实验：

| 实验 | 固定内容 | 回答的问题 |
|---|---|---|
| 固定真实更新轮数 | 相同 LLR、量化、BG/Z/R、执行轮数 | 内核是否真的更快 |
| 正常早停、SNR 曲线 | 相同输入集合和成功判据 | BLER、平均轮数、误检是否变化 |
| 多 CB/TB 并发 | 实际到达突发、worker 数、其他 L1 负载 | p99/p99.9 deadline 与持续吞吐 |

在 **k3** 的 build 目录，单 CB 基线可使用以下已有参数：

```bash
# X100：固定单核、单 SNR 点
SPACEMIT_NO_HMP=1 taskset -c 0 \
  ./ldpctest -v _spacemit \
  -n 2000 -s 3.0 -t 20 -S 1 -l 8448 -r 1 -d 3 -i 5

# A100：先进入 HMP 核类，再固定单核
env -u SPACEMIT_NO_HMP sh -c '
  echo "$$" > /proc/set_ai_thread || exit 1
  exec taskset -c 8 ./ldpctest -v _spacemit \
    -n 2000 -s 3.0 -t 20 -S 1 -l 8448 -r 1 -d 3 -i 5
'
```

这里：

- `-S` 是 **n_segments**，不是 SNR 范围，也不是线程数。
- `-s` 是起始 Eb/N0；`-t` 是步长。所核版本扫描范围为起点之后 20 dB，故 `-t 20` 只测一个点。
- SIMDe 对照去掉 `-v _spacemit`，其余配置保持一致。
- 覆盖低 SNR 跑满、瀑布区和高 SNR 早停，不能只测 3 dB。

**使用 `-S>1` 前还必须修复或排除一个测试程序问题：** 所核 CPU 分支填充输入时按 `j×68×384` 定位，调用 decoder 时却使用 `&channel_output_fixed[j]`；输出调用与 packed 输出校验的 segment 步长也不一致。若板上仍是该实现，先用独立的 S=1 结果验证 S=2/8，再谈多 CB 性能。该循环本身还是串行调用，不能把增大 `-S` 当作开启多核。[具体测试代码](https://github.com/openairinterface/openairinterface5g/blob/dfb296a/openair1/PHY/CODING/TESTBENCH/ldpctest.c)

另外应建立 **decode-only LLR replay harness**。`perf stat` 直接覆盖整个 `ldpctest` 会混入参考 encoder、噪声生成等大量工作，难以解释 decoder 瓶颈。该 harness 应支持固定输入、预热、逐 CB 延迟采样和实际轮数记录。

硬件计数器先用 `perf list` 确认支持项，再采集 cycles、instructions、cache/branch miss、迁移和上下文切换。记录频率、温度、功耗策略；交替运行 X/A，避免固定测试顺序与热状态相关。p99 至少采集万级 CB；p99.9 需要更多样本。20 次试验不足以证明新算法的 BLER 等价。

现有 roofline 探针还应补两项：

- INT8 min/max、mask、widen/narrow 的独立吞吐与依赖链测试；FP32 单 accumulator FMA 不能替代它们。
- Z≤384 的短 copy 和真实 edge 地址轨迹 replay；大数组连续带宽不能直接解释 LDPC。

构建方面先确认实际 Release 编译命令，保留通用 `-march=rv64gcv_zvl256b`。A100 的 `vsetvl` 并不需要把通用库改成 `zvl1024b` 才能使用更长 VL。`-mtune=spacemit-*` 等名称须以板上 GCC 实际支持为准；LTO/PGO 在内核稳定后再试。不要靠 `-ffast-math` 优化整数译码器。[GCC RISC-V 选项](https://gcc.gnu.org/onlinedocs/gcc-15.2.0/gcc/RISC-V-Options.html)

**目标数字应分成工程里程碑和实际时隙预算。**

| 层级 | 建议目标 | 如何解释 |
|---|---|---|
| 首轮等价优化 | X100 mean **650–800 µs/CB**，时间分解闭合 | 合理近期验收目标；不是实时达标证明 |
| 融合与布局优化 | 探索 **300–500 µs/CB** | 需要结构收益，不能由微优化倍数推算保证 |
| 更强软件里程碑 | **100–150 µs/CB** | 约 56–84 Mbps 信息比特/worker |
| 接近所给 AVX 锚点 | **30–60 µs/CB** | 约 141–282 Mbps；需同等质量与时延口径 |
| 对齐约 31 µs 锚点 | **约31 µs/CB** | 约273 Mbps 信息比特，属于长期挑战目标 |

正常 CP 下时隙长度为 `1 ms / 2^μ`；但 LDPC 可用预算取决于处理流水、调度和配置，不能把整个 slot 都交给一个 CB。[TS 38.211 §4.3.2](https://www.etsi.org/deliver/etsi_ts/138200_138299/138211/18.07.00_60/ts_138211v180700p.pdf)

可先采用以下**工程预算假设**，随后由实际 OAI 时序替换：

| 时隙长度 | 给整批 TB 的 LDPC 预算，包含排队/汇合 | 建议验收指标 |
|---|---:|---|
| 1 ms | 300–500 µs | p99.9 不超预算 |
| 0.5 ms | 150–250 µs | p99.9 不超预算 |
| 0.25 ms | 75–125 µs | p99.9 不超预算 |

对于同速 worker，粗略要求是：

\[
T_{\rm queue}+\lceil C/P\rceil T_{\rm CB}
+T_{\rm join/CRC}\le B_{\rm LDPC}
\]

异构池应实际测量最慢完成分支。**893 µs 单 CB 平均值小于 1 ms，仍不足以宣布“满足 1 ms slot”。**

外部锚点也须统一分子：8448 bit／87 µs 只有约 97 Mbps 信息吞吐；若同时报告 290 Mbps，需要核对是否采用 coded-bit 口径。ACC100 的单 CB 延迟与批量多 Gbps 吞吐也不是同一指标。不要把这些数字混成一条加速曲线。

最后，明确停止投入以下方向：

- **VPU／视频解码器做 LDPC：排除。**
- 把 IME 的矩阵 TOPS 当成 min-sum 吞吐：没有依据。
- 按 VLEN 比例承诺四倍加速，或默认全开 m8、gather、预取。
- 跨不同 VLEN 核类迁移同一 decoder 线程。
- 通过少跑迭代、降低量化精度或改变成功判据，却不重新验证 BLER 和误检。
- 在跨 CB 并行尚未做好时，优先投入每轮同步的单 CB 多线程。

**实现代理的第一轮交付应是：计时与部署修复 → circular copy → BN 优化 → 校验/硬判 RVV → CN/LMUL 选型；每一步提交正确性结果、完整阶段耗时和无 profiling 的整段结果，再决定是否进入布局重写与 layered 后端。**
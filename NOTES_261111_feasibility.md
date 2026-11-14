# SpacemiT K3 × OAI L1 硬件解码加速：可行性备忘

- 日期：2026-11-11
- 会话机：`HXTJThinkPad`（同步盘 `C:\Users\HXGLA\Documents\CodeBase\`）
- 试验板：`k3` @ `192.168.77.1`（USB NCM，本机 DHCP 客户端 `192.168.77.35`）
- SSH：`ssh root@192.168.77.1`

## 1. 结论（先看这）

| 路径 | 可行性 | 说明 |
|---|---|---|
| 板上 VPU / `video-dec0` 做 OAI L1 解码 | **不可行** | Linlon VPU 是 H.264/HEVC 等**视频**硬解，不是 5G FEC |
| OAI 官方 lookaside（AAL/BBDEV → ACC100/T2） | **板上无设备** | 需外挂 PCIe FEC 卡 + RISC-V 上 DPDK/vfio；未验证 |
| CPU / SIMDe 软件 LDPC 基线 | **正在做** | 需补 RISC-V 编译门；无 AVX，走 SIMDe 仿真 |
| RVV 向量化 LDPC | **中期最有希望** | SoC 有完整 RVV（含 `zvl256b`）；OAI 尚无现成后端 |
| A100 / SpacemiT-IME 映射 LDPC | **研究向** | 无 OAI 接口，工作量大 |

**一句话：** 没有“插上就能用”的 L1 硬解码；先跑通软件 LDPC 基线，再谈 RVV / 外卡。

## 2. 板子能力（实测，k3）

- SoC：SpacemiT K3，8× X100（~2.2 GHz）+ 8× A100（~1.8 GHz），riscv64
- 内存：~32 GiB；盘：~120 GB UFS（`/dev/sda3`，实测空闲 ~105 G）
- 系统：Bianbu 4.0.4，内核 6.18.3-generic
- 视频：`k3x-vpu-firmware`（Linlon），`/dev/video0`
- 网络：RTL8127 10GbE + Wi-Fi 6；当前会话经 `usb0` 与 ThinkPad 互通
- 出网：板无默认路由；经 ThinkPad Clash 反向隧道 `127.0.0.1:17890 → 127.0.0.1:7890`

## 3. 本机试验布局（均在板上，不在 ThinkPad 算）

| 路径 | 用途 |
|---|---|
| `/opt/oai/openairinterface5g` | OAI `develop` 浅克隆（commit `dfb296a` 一带） |
| `/opt/asn1c` | mouse07410 asn1c（OAI 所需 `-gen-APER` 系选项） |
| `/opt/oai/build_ldpc_only.log` | `ldpctest` / `nr_ulsim` / `coding` 编译日志 |
| `/opt/oai/k3_*.sh|py` | 本机补丁与构建脚本 |

### 已对上游做的本地补丁（仅板上工作树）

1. `cmake_targets/tools/build_helper`：识别 `ID=bianbu`
2. `CMakeLists.txt`：允许 `riscv64`；跳过 SpacemiT GCC 不支持的 `-march=native`
3. `common/utils/time_meas.h`：`__riscv` + `rdcycle`
4. `common/utils/threadPool/task_ans.h`：cache line 64
5. `common/utils/LOG/log.c`：跳过 x86-only `__builtin_cpu_init`

依赖包（Bianbu apt）：`cmake ninja-build libconfig++-dev libsctp-dev libssl-dev libcap-dev libopenblas-dev libfftw3-dev libsimde-dev` 等。

## 4. 2026-11-11 当晚进度（HXTJThinkPad 编排）

已完成：

- ThinkPad → 板子 SSH 反向代理：`127.0.0.1:17890 → Clash 7890`（板子无默认路由）
- 装好 cmake/ninja/OpenBLAS/SIMDe/OpenSSL 等；mouse07410 asn1c → `/opt/asn1c`
- OAI `develop` @ `/opt/oai/openairinterface5g`（浅克隆）
- RISC-V 本地补丁见上；另修 `sse_intrin.h`：`SIMDE_ENABLE_NATIVE_ALIASES` + `mmx.h`，并让 LDPC segment encoder 包含该头
- `ninja … ldpctest coding` 曾推进到约 **81 个剩余目标**（ASN.1 已编过），日志 `/opt/oai/build_ldpc_only.log`

中断原因：约 18:20（UTC+8）USB NCM（`192.168.77.x`）从 ThinkPad 消失，ping/`ssh root@192.168.77.1` 超时。板上进程是否仍在跑未知（本机已够不着）。

### 续跑（USB 恢复后）

```bash
# 在 HXTJThinkPad
ssh -fN -o ExitOnForwardFailure=yes -R 127.0.0.1:17890:127.0.0.1:7890 root@192.168.77.1
ssh root@192.168.77.1
cd /opt/oai/openairinterface5g/cmake_targets/ran_build/build
cmake --build . --target ldpctest coding -- -j8
./ldpctest   # 参数按 OAI 文档；结果写入笔记并标注机器 k3
```

## 5. 首轮 CPU/SIMDe 基线（k3，2026-11-12）

- 接入：Wi‑Fi `10.238.205.222`（`Xiaomi 17 Pro Max`）；不再依赖 USB
- 二进制：`/opt/oai/openairinterface5g/cmake_targets/ran_build/build/ldpctest` + `libldpc.so`
- 日志：`/opt/oai/ldpctest_baseline_k3.txt`
- 命令：`./ldpctest -n 20 -s 0 -S 1 -l 8448 -r 1 -d 3 -i 5`（BG1，码率 1/3，K'=8448）
- 结果摘录（机器 **k3**，SIMDe 仿真 x86 SIMD，非 AVX 真机、非 BBDEV）：

| SNR (Eb/N0) | BLER (20 trials) | Encode mean | Decode mean |
|---|---|---|---|
| 2.8 dB | 0.25 | ~221 µs | ~2151 µs |
| 2.9 dB | 0.25 | ~221 µs | ~2155 µs |
| 3.0 dB | **0.00** | ~228 µs | ~2161 µs |

说明：计时经 `rdcycle` 换算；绝对值只作本机基线，勿与 x86/ACC100 并表。`nproc` 报 8，但 `/sys/.../online` 为 `0-15`。

## 6. VLEN=1024（A100）怎么用

| 核 | CPU | VLEN（实测） | 默认可调度 |
|---|---|---|---|
| X100 | 0–7 | **256**（vlenb=32） | 是 |
| A100 | 8–15 | **1024**（vlenb=128） | 否，需 AI 线程 |

HMP：先 `echo $$ > /proc/set_ai_thread`，再在同进程里 `exec`/`taskset -c 8-15 …`（须在跑 RVV/`ld.so` 向量决策前切到 A100）。跨 X100↔A100 迁线程会坏向量上下文。

脚本：`/opt/oai/k3_ldpctest_a100.sh`  
同参数 SIMDe 在 A100 上反而更慢（解码 ~7.6 ms vs X100 ~2.2 ms）——**现有 `libldpc.so` 仍是 x86-SIMD/SIMDe，不会自动吃满 1024-bit RVV**。要用 VLEN=1024，必须改写 LDPC kernel（如 `cnProc`）为 RVV，并在 A100 上跑。

## 7. OAI 补丁（RVV cnProc + HMP → `libldpc_spacemit`）

同步盘源树（HXTJThinkPad）：`012-oran/_shared/spacemit-k3-oai-l1/oai-patch/`

| 件 | 作用 |
|---|---|
| `nrLDPC_cnProc_rvv.h` | RVV `e8m1` 两遍 min-sum，`vsetvl` 自适应（A100 VL≤128 / X100 ≤32） |
| `spacemit_hmp.c` | `/proc/set_ai_thread` + cpu8–15；`SPACEMIT_NO_HMP=1` 跳过 |
| `apply_spacemit_ldpc_patch.py` | 改 cnProc 分发 / `LDPCinit` / `CODING/CMakeLists.txt` |
| `k3_build_and_bench_spacemit.sh` | 板上应用、编、对比 |

- 门控宏：`NR_LDPC_SPACEMIT_RVV`（不靠裸 `__riscv_v`，默认 `libldpc.so` 仍走 SIMDe）
- 加载：`ldpctest -v _spacemit`
- 板上：已应用并编出 `/opt/oai/openairinterface5g/cmake_targets/ran_build/build/libldpc_spacemit.so`
- 自检：`rvv_cnproc_selftest` 在 X100（VLEN=256）与 A100（VLEN=1024）相对标量 **mismatches=0**
- ThinkPad 经 Clash TUN 时须 `ssh -b 10.238.205.59 …`（绑 WLAN），否则 kex 被 Meta 掐断

### 首轮对比（k3，2026-11-12，同参 `-n 20 -l 8448 -r 1 -d 3 -i 5`）

日志：`012-oran/_shared/spacemit-k3-oai-l1/spacemit_ldpc_bench_k3.log`（板上副本 `/opt/oai/spacemit_ldpc_bench.log`）

| 配置 | Decode mean | cnProc / iter | VLEN | 备注 |
|---|---|---|---|---|
| SIMDe `libldpc` @ X100 | ~2150 µs | ~101.5 µs | 256（未用） | 原基线 |
| RVV `libldpc_spacemit` @ X100 | ~1870–1910 µs | ~55 µs | 256 | cnProc ≈1.85×；整段解码 ≈1.13× |
| RVV `libldpc_spacemit` @ A100 | ~5590 µs | ~49 µs | **1024** | cnProc 最快，但 bnProc/mPass 仍为 SIMDe 且 A100 更慢 → **整段解码变差** |

BLER@2.8–3.0 dB 与 SIMDe 同量级（功能未漂）。

### bnProc RVV 后（k3，2026-11-12 01:30，同参）

| 配置 | Decode mean | 相对 SIMDe@X100 |
|---|---|---|
| SIMDe @ X100 | ~2147 µs | 1.0× |
| RVV cn+bn @ X100 | **~893 µs** | **2.4×** |
| RVV cn+bn @ A100 | **~1640 µs**（此前仅 cn 时 ~5600） | 1.3×（仍慢于 X100，因 cn2bn/bn2cn 仍 SIMDe） |

日志：`spacemit_ldpc_bench_bn_k3.log`。功能 BLER 仍对齐。

### Astra 路线 + mPass RVV（2026-11-12）

- 请 **gpt-6-astra**（Codex 0.167，ThinkPad，proxy 7890）出完整路线：`oai-patch/ASTRA_OPT_PLAN.md`
- 已执行 P1：**RVV circular copy**（`nrLDPC_mPass_rvv.h`）+ BN tile-outer；部署脚本改为始终刷新头文件并串联 cn/bn/mPass
- 新实测（k3，同参）：

| 配置 | Decode | cnProc | cn2bn | bn2cn |
|---|---|---|---|---|
| SIMDe @ X100 | ~2181 µs | ~103 | ~27 | ~26 |
| RVV cn+bn+mPass @ X100 | **~906 µs** | ~56 | ~27 | **~18** |
| RVV cn+bn+mPass @ A100 | **~1570 µs** | （见 `a100_mpass_k3.txt`） | | |

相对「仅 cn+bn」：X100 整段基本持平（~893→~906，噪声内）；bn2cn 有改善；A100 ~1640→~1570。Astra 判断成立：**单靠 circular copy 不够让 A100 反超**，下一步按计划做统一 profiling、cnProcPc/硬判、布局消除中间搬运。

### Profiling + cnProcPc + Packed HD（2026-11-12，HXTJThinkPad→k3 Wi‑Fi）

- `SPACEMIT_LDPC_PROFILE` 统一计时；RVV `cnProcPc`；`nrLDPC_llr2bit_rvv.h`
- **根因**：`ldpctest` 默认 `outMode=BIT` → 走 **`nrLDPC_llr2bitPacked`（SIMDe shuffle+movemask）**，不是未打包的 `nrLDPC_llr2bit`。先前只接了后者，所以 profile 里 A100 `llr2bit≈476 µs` 一直是 SIMDe 病理，不是 RVV vsra 失败。
- Packed 替换后（标量/wsum 分核，已上板）同参 `-n 20 -l 8448 -r 1 -d 3 -i 5`：

| 配置 | Decode mean | llr2bit | 备注 |
|---|---|---|---|
| 替换前 RVV 全家桶 @ X100 | ~847 µs | ~46 µs | SIMDe Packed |
| 替换前 RVV 全家桶 @ A100 | ~1487 µs | ~476 µs | SIMDe Packed 病理 |
| Packed 快路径 @ X100 | **~807 µs** | **~14 µs** | scalar pack |
| Packed 快路径 @ A100 | **~1050 µs** | **~111 µs** | RVV wsum（VL=8） |

- 微基准（独立 `/tmp/packed_vsm_bench`，k3）：**`vsm` + `vbrev8`（zvbb）** 更优——A100 ≈**1.9 µs**、X100 ≈**3.4 µs**。
- **vsm+zvbb 已上板**（2026-11-12 08:48，板重启后经 Wi‑Fi `10.238.205.222`；`deploy_vsm_hd.sh`，`.so` 含 `vsm.v`/`vbrev8.v`）：

| 配置 | Decode mean | llr2bit |
|---|---|---|
| vsm+zvbb @ X100 | **~797 µs** | **~9.7 µs** |
| vsm+zvbb @ A100 | **~974 µs** | **~8.0 µs** |

  A100 硬判相对 SIMDe Packed（~476 µs）约 **60×**，相对 wsum 路径（~111 µs）约 **14×**；整段 A100 1487→1050→**974 µs**。CN 二次 clamp 已去掉。

### 硬件 LMUL 选型（2026-11-12，针对 K3 实测而非教条）

微基准（板上 `/tmp/cn_lmul_bench`、`/tmp/mpass_lmul_bench`）：

| 内核 | X100 最优 | A100 最优 | 旧默认 |
|---|---|---|---|
| CN min-sum | **e8m4**（约 1.8× vs m1） | **e8m4**（约 1.7–1.9× vs m1） | e8m1 |
| circ memcpy | **e8m2** | **e8m4**（m8 常更慢） | e8m8 |
| BN tile | e8m2（随 CN 一并加宽） | e8m2 | e8m1 |

已写入 `nrLDPC_{cn,bn,mPass}_rvv.h` 并上板。同参 decode：

| | 旧（vsm 后） | **LMUL 后** | 加速 |
|---|---|---|---|
| X100 | ~797 µs | **~580 µs** | **~1.37×** |
| A100 | ~974 µs | **~678 µs** | **~1.44×** |

高 SNR 抽检（X100，`-n 40 -s 2.8`）：SNR3.0 BLER 1/40、SNR3.2 BLER 0/40，未观察到功能崩。A100 整段仍略慢于 X100（带宽/核微架构），但差距从 ~1.22× 收到 ~1.17×。相对最初 SIMDe@X100 ~2.15 ms：**X100 ~3.7×、A100 ~3.2×**。

### 再挖硬件：整向量 circ + 低 degree CN + BN 融合（2026-11-12）

| 手段 | 硬件点 | 效果 |
|---|---|---|
| A100 `Z≤e8m4 VLMAX` 整向量 `vslidedown+vslideup` | VLEN=1024→e8m4 VLMAX=512≥384，一载一存 | 小移位 circ 微基准约 **2×**；整段 mPass 明显下降 |
| CN deg3/deg4 保寄存器 | 少一轮 edge reload | CN 时延基本持平（未成主增益） |
| BN Pc 内融合写 extrinsic，`bnProc` 空操作 | 少一遍 q 重载 / 更好局部性 | bn 计时≈0；bn+bnPc 合计略降 |

上板同参：

| | LMUL 后 | **本轮后** |
|---|---|---|
| X100 decode | ~580 µs | **~540 µs** |
| A100 decode | ~678 µs | **~608 µs** |
| A100 cn2bn / bn2cn | ~25 / ~25 | **~19 / ~20** |

高 SNR：3.0 BLER 1/40、3.2 BLER 0/40。相对 SIMDe@X100 ~2.15 ms：现在约 **X100 4.0× / A100 3.5×**。

### VLEN=1024 怎么才算“发挥好”（2026-11-12 微基准结论）

A100 物理 VLEN=1024 → `e8m1` VLMAX=128 字节/拍。LMUL 放大的是**寄存器组数**，不是“再变出一条更宽的流水线”。

| 操作 | m4（聚合 512B） | m8（聚合 1024B） | 选型 |
|---|---|---|---|
| CN min-sum | 更快（约 1.3×） | 更慢（RF/发射压力） | **固定 m4** |
| circ onevec Z=384 | 更快（约 1.7×） | 更慢 | **固定 m4** |
| BN fused widen | — | — | A100 **m4+i16m8** ≈1.3× vs m2；X100 留 m2 |

因此“用满 1024”≠强行 e8m8。正确做法是：**每拍打满 128B lane（m1 宽度）× 合适 LMUL（此处 m4）+ A100 专用整向量 circ + BN 加宽**。已把 BN 改为宽核 m4，CN 加 plane prefetch；整段 A100 ~608→**~596 µs**，X100 ~540→**~533 µs**。

## 8. 业界/学界「多快算快」（对照用，勿跨机并表绝对值）

同码型量级 BG1 / K'≈8448 / Z=384 的公开锚点：

| 档位 | 代表 | 单 CB 时延量级 | 吞吐量级 | 出处 |
|---|---|---|---|---|
| 软件 AVX 层状 | Xeon + AVX（文献） | **~31 µs**（10 iter） | ~270 Mbps / 核；多核可 ~Gbps | IEEE OJCAS 2020 引 [8] |
| OAI 早期 C | x86 `ldpctest` | **~178 µs**（5 iter，同 (25344,8448)） | — | 同上 GPU 文复测 |
| GPU 低时延 | TITAN RTX 等 | **~87 µs**（含 PCIe） | ~290 Mbps | OJCAS 2020 |
| GPU 高吞吐 | 同系批处理 | ~700 µs 批 | **~4 Gbps** | OJCAS 2020 |
| ASIC lookaside | Intel ACC100 | e2e decode **~25 µs** avg | 规格峰 **~8 Gbps**（多 CB） | DecodeX / Savannah / Ocudu |
| 实时预算 | 5G 时隙 / HARQ | 时隙 **0.5–1 ms**；HARQ ACK **≤~4 ms**（整段上行） | 多 CB/TB 要堆叠 | 3GPP 实践口径 |

**本机 k3 现状（X100 ~0.53 ms / A100 ~0.60 ms）**：相对工业锚点仍约 **7–18×**。吞吐约 8448/0.53ms ≈ **15.9 Mbps/核**。单核 RVV/LMUL 已贴着微架构甜点；再加速主看 **消 mPass 布局、layered、多 CB 核池**。

统一基准框架可参考 DecodeX（FlexRAN / Aerial / ACC100）：https://github.com/functions-lab/DecodeX

## 9. 下一步（按优先级）

1. （已完成）…；LMUL；**A100 整向量 circ；BN 融合；deg3/4 CN**
2. 布局消除中间搬运（砍 mPass）；layered；跨 CB 固定核池
3. 同参数对照 x86 AVX OAI（相对倍数）；硬 lookaside 另立项

## 9b. 2026-11-14 补记：定位调整与四组新实测（k3，USB NCM）

完整内容见 `STRATEGY_261114_k3_realtime_gnb.md`，原始输出在 `survey/`。要点：

- 定位：K3 不去和 GNR-D+VRB2、5090 Aerial 比 L1 吞吐。主攻 7.2 的 RU 侧 / Low-PHY 节点，其次是 5–20 MHz 小站、AI-RAN 边车、向量密码用户面。
- 唤醒延迟（原厂非 RT 内核，500 µs 周期，每组 12 秒）：A100 最大 12–14 µs；X100 最大 203–229 µs。
- TCM（`/dev/tcm`）：A100 在本核对的块上拷贝 41.9 GB/s，堆上 27.7 GB/s；别的核对的块 0.31 GB/s；X100 访问 TCM 0.01 GB/s 且回读数据不对。**以后不从 X100 核碰 `/dev/tcm`**（反思日志 R-20261114-01）。
- 向量密码（OpenSSL 3.5.5，单核，16 KiB 块）：X100 AES-128-GCM 2428 MB/s，关扩展 70 MB/s；A100 1563 MB/s。
- 发行版 FFTW 单精度：4096 点 X100 57.1 µs，A100 188.6 µs。
- `/proc/set_ai_thread` 按线程号登记，须在该线程第一条向量指令之前；否则 dmesg 报 `vector has been enabled already!!!`。
- `nr_ulsim`、`nr_dlsim` 04:09 开编、04:17 编通（8797 步 0 失败），日志 `/opt/oai/build_ulsim_20261114.log`（k3）。
- 04:21 板子 USB 链路掉线（ThinkPad 报 “设备描述符请求失败”）。用户重启板子后仍不通，重新插拔 USB 线后 04:29 恢复。上一次启动的内核日志没有 oops 或 panic，只有 `fusb301` 的 Type-C 重连记录；构建产物完好。
- **“编通”不等于“能用”，04:30–04:39 修了两个 riscv64 移植问题**（k3 的 OAI 树，`develop` 提交 `dfb296a`；反思日志 R-20261114-02）：
  - `libdfts.so` 是空模块（`oai_dfts.c` 只在 x86 下编译），`nr_ulsim` 启动即报 `undefined symbol: dft_implementation`。补丁 `oai-patch/scripts/apply_dfts_riscv_simde.py`。
  - 分段编码器 `write_task_output()` 依赖 `_mm_srli_pi32(x, 32) == 0`，SIMDe 在 riscv64 上移 32 位等于不移（`survey/tests/mmx_shift_test.c` 实测），所有传输块 CRC 失败、BLER 为 1。补丁 `oai-patch/scripts/apply_segenc_riscv_shift.py`，修后上下行 BLER 为 0。
- 整时隙耗时（k3，X100 cpu4–7，非 RT 内核，30 kHz，MCS 16、1 层、1 发 1 收、25 dB，每点 100 时隙，BLER 0；原始输出 `survey/k3_results_20261114/`）：
  - 上行接收单线程，SIMDe LDPC → RVV LDPC：20 MHz 3384 → 1507 µs；40 MHz 6781 → 3010 µs；100 MHz 17543 → 7563 µs。整链 2.25–2.32 倍。
  - 上行接收 RVV LDPC、4 线程：20 MHz 1071 µs；40 MHz 1933 µs；100 MHz 3985 µs。时隙是 500 µs。
  - 下行 gNB 发送（不含 OFDM 调制）单线程：40 MHz 573 µs；100 MHz 1321 µs。
  - OAI 的 DFT 经 SIMDe：2048 点 205.6 µs、4096 点 463.2 µs 每符号；同核 FFTW 是 22.5、57.1 µs。慢 8–9 倍，是下一个该换的东西。
  - 修补丁之前 04:32 那批结果全部 BLER 为 1，留档在 `invalid_bler1_before_segenc_fix/`，不能引用。
- 同样的整链在 A100（cpu8–11，VLEN 1024，单线程，04:47–04:50；启动方式经 `diag_vl_check.txt` 验证）：
  - 每码块译码 SIMDe → RVV：A100 3127 → 297 µs（20 MHz）、3745 → 309（40 MHz）、4027 → 303（100 MHz），加速 10.5–13.3 倍；X100 同项是 3.6–3.9 倍。
  - 移植后每码块 A100 仍比 X100 慢 6–22%（297 / 309 / 303 对 243 / 282 / 284 µs）。
  - 上行接收总耗时（RVV LDPC）A100 8001 / 15270 / 41172 µs，比 X100 慢 5.1–5.4 倍，因为未移植的前端在 A100 上慢 8–9 倍。
  - 结论：能证明“移植到 RVV 后 VLEN 1024 核的加速比更大”；不能证明“VLEN 1024 核绝对更快”，也分离不出 VLEN 本身的贡献。详见 STRATEGY 2.7 节。

## 10. 明确不做

- 把 VPU/ffmpeg 接到 OAI LDPC
- 在 `HXTJThinkPad` 本机跑编译/基准（会话机只做编排与记笔记）
- 跨机器绝对值并表（规则：数字标出处机器）

# 交接：K3 上的 OAI L1（2026-11-14 11:17 断电）

写这份文件的会话在 **HXTJThinkPad**。下面的板上状态是同一时刻在 **k3** 上读到的。数字都出自 k3，不是估计的地方会标明。

计划正文在 `PORTING_PLAN_261114.md`。规矩在 `AGENTS.md`。本文件只回答：现在停在哪、接手先做什么、不要踩什么。

## 1. 目标

证明把 OAI 做到这块板的宽向量（A100，VLEN 1024）上能比 X100（VLEN 256）更快，并尽量把上行实时性和吞吐做上去。

| 里程碑 | 判据 | 现在的数（k3，2026-11-14） |
|---|---|---|
| M1 | 20 MHz、单层、1 收，上行整链（含 OFDM 解调）在 4 个 X100 核内 < 500 µs | **1401 µs**（用了 `libdfts_spacemit.so`）。换 DFT 之前是 2566 µs |
| M2 | 同一码块，A100 的 LDPC 译码快过 X100 | 还没有。旧数是 A100 297–309 µs，X100 243–284 µs |
| M3 | 40 MHz 上行整链在 X100 四核加 A100 八核内 < 500 µs | 未测这个组合。只在 X100 四核、带新 DFT 时整链 2622 µs |
| M4 | `nr-softmodem` rfsim，20 MHz，连续 10 分钟不丢时隙 | 没跑过 |

到目前为止，同一份可变向量长度代码在 A100 上的绝对值都慢于 X100（DFT、信道补偿、16QAM LLR、接收旋转）。M2 不能靠“换个核跑现有代码”。

## 2. 2026-11-14 11:17 断电时的状态

用户在这一刻断电。k3 上 `run_t1.sh` 还没写 `T1_DONE`。`vec256_o3` 从 11:09 起在编，断电会把它停掉。磁盘上的结果还在，下次上电不用先重编已经完成的变体。

cpu4 = 2200000 kHz，cpu8 = 1800000 kHz，governor 都是 `userspace`（11:16 仍是这个值）。

| 变体 | 结果 |
|---|---|
| `vec_o2` | 10:51 `CONFIGURE vec_o2 FAIL: ninja exit=1`。链接 `nr_ulsim` 时 `libasn1_nr_rrc.a` 缺一批 `asn_DEF_NR_*`。这个目录在 10:34 那次断电时编到一半，链接失败不一定是 `-O2` 本身的问题。日志 `/opt/oai/k3_port/T1/vec_o2.log` |
| `vec_o3` | 编译 PASS（11:07）。回归 **FAIL**，全是变慢，判词里没有 BLER。最慢的是 `ul106_simde`：34549 / 基线 6765 = 5.11 倍。单线程上行三点约 1.65–1.69 倍，4 线程约 1.46–1.62 倍，下行约 1.60 倍，A100 约 1.82–1.98 倍。结果目录 `/opt/oai/k3_port/results/20261114_110745_T1_vec_o3/` |
| `vec256_o3` | 11:17 仍在编译。只许在 X100 上跑。断电后目录是半成品 |

日志 `/opt/oai/k3_port/T1/run_t1.log`。结束标记 `T1_DONE` 还没有。下次上电不要假设 `run_t1.sh` 会接着跑：进程已经没了，要看 `vec256_o3.done` 再决定是重跑这一个变体，还是整份重来。`vec_o2` 若要一个干净结论，删掉 `build_vec_o2` 再单独编，不要在断电留下的对象文件上接着链接。

## 3. 进度节点

板上 OAI 仓库 `/opt/oai/openairinterface5g`，分支 `k3-port`，HEAD **`6dd027f`**。上游基底 `dfb296a`。

| 节点 | 状态 | 板上提交 / 证据 |
|---|---|---|
| T0 测试架、基线 | 完成 | `26c65fc`。回归脚本 `/opt/oai/k3_port/verify.sh` |
| T0c OFDM 解调计时 | 完成 | `aa374dc`。基线表已重设，旧表是 `baseline.tsv.pre_T0c` |
| T2a FFTW 版 DFT | 完成，已接入 | `6dd027f`。库 `libdfts_spacemit.so`，加载参数 `--loader.dfts.shlibversion _spacemit`。原 `libdfts.so` 还在 |
| T1 三个 `-march` 变体 | 断电时未完成 | `vec_o2` 链接失败；`vec_o3` 编过但比基线慢 1.5–5 倍，回归 FAIL；`vec256_o3` 编到一半。见第 2 节 |
| T3a 三个前端函数 | 自测逐位通过，**未接入** | 源码在同步盘 `k3port/T3a/`。板上自测 10:35–10:36 PASS。`apply_T3a.py` 没跑 |
| T4a CRC（zbc clmul） | 已接入，回归 PASS，**未提交** | 见第 4 节 |
| T6 `libk3rt` | 自测连续 3 次 PASS，**未接入 OAI** | 源码在 `k3port/T6/`。没有进 OAI 的线程池 |
| T2b 手写定点 FFT | 未做，建议不做 | T2a 已达到它自己的耗时线，DFT 不再是整链的大头 |
| T5 A100 LDPC + TCM | 未做 | M2 的全部。`libk3rt` 的 TCM 分配器只在自测里用过 |
| T7 多线程整链 | 未做 | OFDM 解调在 `nr_ulsim` 里仍是主线程串行 |
| T8 实时内核 | 未做 | 要人在板子旁边。改 `/boot/env_k3.txt` 之前先备份 |
| T9 rfsim 端到端 | 未做 | 等 M1 |

同步盘上的交付物在 `012-oran/_shared/spacemit-k3-oai-l1/k3port/`（HXTJThinkPad 与别的机器同一棵树，根路径不同）。只读 OAI 参考树在 `C:\Users\HXGLA\k3-oai-src\openairinterface5g\`（只在 HXTJThinkPad，同步盘之外，上游 `dfb296a`）。**不要改那棵参考树。**

## 4. 板上还没提交的改动

`git status`（k3，10:48）只有 T4a：

- `openair1/PHY/CODING/crc_byte.c`（已改）
- `openair1/PHY/CODING/CMakeLists.txt`（已改，只给 `crc_byte.c` 加了 `-march=rv64gc_zba_zbb_zbc_zbs`，不含 V）
- `openair1/PHY/CODING/crc_clmul_rv.h`（未跟踪）

10:37 的回归：`clmul_insns=6`，`vsetvl_insns=0`。原 DFT 库一遍 `VERIFY T4a PASS`，`libdfts_spacemit.so` 一遍 `VERIFY T4a_dft PASS`。结果目录在板上 `/opt/oai/k3_port/results/`，同步盘还没有这次 10:37 的目录，板上有 `T4a/integrate.out`。

提交沿用现成做法，不要改 git 配置：

```bash
git -c user.name=k3-port -c user.email=k3-port@k3.local commit
```

不要 `git reset`。不要动 `*.orig_k3` 和 `/opt/oai/k3_port/backup/`。

## 5. 还要用的数字

条件除非另写：k3，2026-11-14，内核 `6.18.3-generic`（非实时），30 kHz，MCS 16，单层，1T1R，100 时隙，BLER 0。

上行整链 = `Total PHY proc rx` + `gNB OFDM demod + RX rotation`。回归门槛比的是前一个，不是整链。

带 `libdfts_spacemit.so`，X100，20 MHz：

| | 单线程 | `-C 4` |
|---|---:|---:|
| 整链 | 1825 µs | **1401 µs** |
| 其中解调加旋转 | 393 µs | 401 µs |

解调不再被 `-C 4` 摊薄。剩下的大头是频移和相位旋转，对应 T3a 的 `apply_nr_rotation_symbol_fftshifted_RX`。这个函数还没接进 OAI，所以上面的 1401 µs不含它。自测耗时的打印值是 9 组、每组 20 次的中位数，下表已除以 20，是单次。

三个函数的自测都逐位通过。单次耗时（打印值除以 20）：

| 函数 | X100 参照 → RVV | A100 参照 → RVV |
|---|---|---|
| 信道补偿，1280 点 | 59.4 → 3.43 µs | 649 → 8.51 µs |
| 16QAM LLR，1272 RE | 9.49 → 0.87 µs | 38.2 → 8.81 µs |
| 接收旋转，106 PRB | 28.0 → 3.07 µs | 293 → 11.7 µs |

DFT 库本身（含 int16/float 转换），X100：2048 点 203.9 → 29.4 µs，4096 点 458.7 → 68.0 µs。A100 上快 17–20 倍，绝对值仍约为 X100 的 3 倍。

## 6. 接手后的顺序

1. 上电后先看 `T1/vec256_o3.done` 和 `T1/T1_DONE`。没有的话，T1 不是还在跑，是 11:17 断电停的。`vec_o3` 已经说明「整树 `-O3` 加宽向量」比基线慢，不要为了等这张表推迟 T3a 接入。`vec_o2` 的链接错误先当成断电残留，不当成 `-O2` 的结论。
2. 把 T4a 那三个文件提交到 `k3-port`。提交前再看一眼 `git diff`，只应有 CRC。
3. 把 T3a 接进 OAI：`python3 /opt/oai/k3_port/T3a/apply_T3a.py`。启用只加 `-DK3_RVV_FRONTEND`。k3 的 gcc 默认架构已经带 V，**不要再给这些文件换 `-march`**。然后跑 `verify.sh`，比较对象仍是现有基线。T1 没结束就不要跑。
4. T6 接到 OAI 线程池之前，先读第 7 节的实验结论。库挡不住“调用方在库外面用过向量指令”。
5. **A100 的算法和核按 VLEN 1024 手写**（2026-11-14 16:06 用户定）。不要再拿 T3a 那种可变长度二进制在 A100 上的成绩当宽向量结果。新核编译 `-march=rv64gcv_zvl1024b_... -mrvv-vector-bits=zvl`，只在 A100 上加载。顺序：三个前端函数的 1024 位版、定点 FFT（T2b）、LDPC 分层译码（T5，Z=384 对 6 条 `int16` 向量）。X100 继续用现有的可变长度核和 T2a。细则在 `AGENTS.md`。

连板（在 HXTJThinkPad 的 PowerShell 里）：

```powershell
$o = "-o","BindAddress=192.168.77.35","-o","StrictHostKeyChecking=no","-o","ConnectTimeout=10"
ssh @o root@192.168.77.1 'hostname'
```

远程命令只要含双引号、`$` 或 `|`，就写成脚本 `scp` 上去再执行，然后 `sed -i 's/\r$//' 脚本`。内联命令用 PowerShell 单引号包住。

## 7. 不要踩的坑

- **k3 的 gcc 15.2 默认架构就带 V，不带 `zbc`。** 命令行没有 `-march` 不等于 `rv64gc`，也不等于二进制里没有向量指令。CRC 必须在 `crc_byte.c` 自己的编译选项里写 `zbc`，这件事已经做了。
- **`SPACEMIT_NO_HMP=1` 会让 `libk3rt` 拒绝进入 A100。** X100 计时要设它；跑 T6 自测不能设。`after_poweron.sh` 里已经去掉全局 export。
- **不要从 X100 打开、映射或读写 `/dev/tcm`。** 读也不行。
- 带着 X100 的 v8/v9 迁到 A100：只观测了一次（k3，10:35）。线程到了 cpu 8，`vlenb` 从 32 变成 128，没有信号，寄存器里的图样没留下来，读回前 8 字节是 `ff`。内核不会拒绝这种迁移。
- 每个成功登记的新线程，`dmesg` 都有一条 `vector has been enabled already!!!`。这不代表失败。
- 外派写的长文件会丢结尾。收来的文件先看最后 10 行。gcc 15.2 的函数属性要写在声明符前面。
- 会话机不编译、不跑测试、不装计算包。冒烟也在 k3 上跑。

## 8. GitHub

公开仓库：<https://github.com/ab8266339/spacemit-k3-oai-l1>。令牌不在本仓库里，也不要写进日志或对话。板上的 OAI 提交（`26c65fc`、`aa374dc`、`6dd027f`，以及尚未提交的 T4a）不在同步盘里；本仓库是计划、`k3port/` 和测量。

# T0a 回归测试架 `verify.sh`

先读本目录的 `AGENTS.md`。背景见 `PORTING_PLAN_261114.md` 第 2、3 节。

## 目标

做一个脚本，让以后每张移植任务卡都能用一条命令得到 `PASS` 或 `FAIL`，并得到一张和基线对比的耗时表。本任务**不改 OAI 源码**，不重新编译 OAI。

## 现状（k3，2026-11-14）

- OAI 树 `/opt/oai/openairinterface5g` 在分支 `k3-port`，基线提交 `26c65fc`，工作区干净。
- `nr_ulsim`、`nr_dlsim`、`ldpctest`、`libldpc.so`、`libldpc_spacemit.so`、`libdfts.so` 已编好，在构建目录里。
- 今天手工跑过的同类命令和输出样例：`survey/tests/k3_ulsim_probe.sh`、`k3_ulsim_mt.sh`、`k3_ulsim_a100.sh`、`k3_ulsim_summary.sh`，结果在 `survey/k3_results_20261114/`（`summary_valid.txt` 是汇总）。照这些写，不要重新发明命令行。

## 要交付的东西

源文件放本目录 `k3port/`，部署到 `/opt/oai/k3_port/`（k3）。

### 1. `k3port/verify.sh`

用法：`verify.sh <名字> [--set-baseline] [--no-build]`

1. **编译**（`<名字>` 是 `baseline` 或带 `--no-build` 时跳过）：在构建目录跑 `ninja nr_ulsim nr_dlsim ldpctest ldpc ldpc_orig ldpc_spacemit dfts`，失败则 `FAIL`。
2. **核级自测**：如果存在 `/opt/oai/k3_port/selftest/<名字>.sh` 就执行它，退出码非 0 则 `FAIL`。本任务不用写任何自测，只留这个钩子。
3. **回归矩阵**，每点 `-n 100 -s 25 -S 25.2`，其余参数照 `k3_ulsim_probe.sh`：

| 名称 | 核 | 命令要点 |
|---|---|---|
| `ul51_rvv`、`ul106_rvv`、`ul273_rvv` | X100 cpu4–7 | `nr_ulsim`，MCS 16，`--loader.ldpc.shlibversion _spacemit` |
| `ul51_rvv_c4`、`ul106_rvv_c4`、`ul273_rvv_c4` | X100 cpu4–7 | 同上加 `-C 4` |
| `ul106_simde` | X100 cpu4–7 | `nr_ulsim`，默认 LDPC 库 |
| `dl106`、`dl273` | X100 cpu4–7 | `nr_dlsim`，`-e 16` |
| `ul51_rvv_a100`、`ul106_rvv_a100`、`ul273_rvv_a100` | A100 cpu8–11 | 经 `a100_exec.py` 启动，单线程 |

4. **解析**每个结果，写 `results/<时间戳>_<名字>/table.tsv`，至少这些列：名称、退出码、首轮错误数和试验数、`Total PHY proc rx`、`RX PUSCH time`、信道估计、符号处理、`ULSCH total decoding time`、每码块译码耗时、码块数、下行的 `PHY proc tx`、`DLSCH encoding time`、`RX_DFT_STATS`。原始输出也留在同一目录，第一行写机器、内核、时间、命令行。
5. **判定**：
   - 任何一点退出码非 0，或首轮错误数不为 0，则 `FAIL`。
   - 与 `/opt/oai/k3_port/baseline.tsv` 比：X100 的点 `Total PHY proc rx`（下行用 `PHY proc tx`）比基线慢超过 5% 则 `FAIL`；A100 的点门槛 15%。
   - `--set-baseline` 时把本次 `table.tsv` 存成 `baseline.tsv`（只在全部通过时）。没有基线文件且没给 `--set-baseline` 则 `FAIL`。
6. **输出**：一张对比表（名称、基线、本次、比值），最后一行严格是 `VERIFY <名字> PASS` 或 `VERIFY <名字> FAIL: <原因>`。退出码 0 或 1。

脚本要能脱离会话运行（见 `AGENTS.md` 第 3 条），完成时写标记文件。

### 2. 查清 OFDM 解调计时

`nr_ulsim` 的 `Total PHY proc rx` 不含 gNB 的 OFDM 解调（见 `PORTING_PLAN_261114.md` 2.1）。查 `nr_ulsim -P` 的输出和 `openair1/SIMULATION/NR_PHY/ulsim.c`，回答：

- 仿真器有没有打印 gNB 侧 OFDM 解调（FFT）的耗时？是哪一行？
- 如果有，把它加进 `table.tsv` 的一列，并加一列“含解调的上行总耗时”。
- 如果没有，**不要改源码**，在报告里写明没有，以及加一个计时器需要改哪个文件的哪个位置。

### 3. 重复性

跑三次：第一次 `verify.sh baseline --set-baseline`，后两次 `verify.sh baseline`。报告每个点三次的 `Total PHY proc rx`（或 `PHY proc tx`）的最大相对偏差。

### 4. 报告 `k3port/T0a_REPORT.md`

写清：做了什么；三次运行的结果表（带机器名 `k3` 和时间）；OFDM 解调那个问题的答案；有没有没做到的；板上和同步盘里各有哪些文件。把三次的 `table.tsv` 和 `baseline.tsv` `scp` 回 `k3port/results/`。

## 过关判据

- 三次运行最后一行都是 `VERIFY baseline PASS`。
- X100 各点三次的最大相对偏差不超过 3%。超过了不要调门槛，如实报告是哪些点、偏差多少。
- 人为制造一次失败能被判出来：用一个不存在的 LDPC 库后缀（例如把某一点的 `_spacemit` 临时换成 `_nosuchlib`，用环境变量或临时参数实现，不要改已部署的矩阵）跑一次，最后一行必须是 `FAIL`。把这次的最后一行也写进报告。

## 不要做的

- 不改 OAI 源码，不重新配置 CMake，不提交任何东西到 `k3-port`。
- 不碰 `/dev/tcm`。
- 不动 `survey/` 下已有的文件和 `/opt/oai/k3_results_20261114/`（k3）。
- 不做 T1 及以后的任何内容。

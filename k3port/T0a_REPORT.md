# T0a 报告

机器：试验板 k3（内核 6.18.3-generic）。会话机 HXTJThinkPad 只做编排和收文件。OAI 树 `/opt/oai/openairinterface5g`（k3）在分支 `k3-port`、提交 `26c65fce6dd458b3abe5835629281be782e15ea8`（短号 `26c65fc`）。2026-11-14 08:48:50 CST 复查时工作区干净。

## 做了什么

前半段由上一个代理在 2026-11-14 05:23–05:26（k3）完成，本次只收尾。

已完成、本次没有重做：

- `k3port/verify.sh`、`k3port/parse_meas.py`、`k3port/run_t0a.sh` 写好并部署到 `/opt/oai/k3_port/`（k3）。
- 三次 `verify.sh baseline`（第一次带 `--set-baseline`）最后一行都是 `VERIFY baseline PASS`。
- 人为失败检查最后一行是 `VERIFY breakcheck FAIL: ul51_rvv exit=255`。
- 当时的产物在 `k3port/board_snapshot_20261114_0526/`。本次没有改这个目录。

本次收尾（2026-11-14 08:43–08:48 CST，k3）：

1. 修了 `parse_meas.py` 里 `repeat()` 的格式串。成功那一支原来是 7 个 `%s`、8 个参数，表头 `name cluster run1_us run2_us run3_us min_us max_us rel_dev_pct` 本来就是 8 列。补成 8 个 `%s`。`judge` 的判定、门槛和回归矩阵没有改。`verify.sh` 没有改。
2. 把修过的 `parse_meas.py` 放到 `/opt/oai/k3_port/parse_meas.py`（k3）。2026-11-14 08:48，HXTJThinkPad 与 k3 上该文件的 SHA256 一致。
3. 用和 `run_t0a.sh` 相同的调用，在 k3 上对已有的 `/opt/oai/k3_port/results/t0a_rundirs.txt` 重算重复性，写入 `/opt/oai/k3_port/results/t0a_repeat.tsv`。没有重跑三次基线。生成时间 2026-11-14 08:43:51 CST，`repeat_rc=0`。
4. 只读核对了 `nr_ulsim -P` 的已有输出和 `ulsim.c` 及其调用的函数。gNB 侧 OFDM 解调耗时没有被打印，所以没有加列，也没有再跑 `verify.sh`。

## 三次基线

三次都在 k3 上，内核 6.18.3-generic。驱动日志 `t0a_driver.log`：

| 次 | 运行目录 | 开始（CST） | 结束（CST） | 最后一行 |
|---|---|---|---|---|
| run1 | `20261114_052308_baseline` | 2026-11-14 05:23:08 | 05:23:58 | `VERIFY baseline PASS` |
| run2 | `20261114_052358_baseline` | 2026-11-14 05:23:58 | 05:24:49 | `VERIFY baseline PASS` |
| run3 | `20261114_052449_baseline` | 2026-11-14 05:24:49 | 05:25:39 | `VERIFY baseline PASS` |

下表来自 k3 上 2026-11-14 08:43:51 CST 生成的 `t0a_repeat.tsv`。单位 µs。上行点是 `Total PHY proc rx`（`compare_us`），`dl106` 和 `dl273` 是 `PHY proc tx`。相对偏差 = (max − min) / min × 100，用三次的 `compare_us`。

| 名称 | 核 | run1 | run2 | run3 | min | max | 相对偏差 % |
|---|---|---:|---:|---:|---:|---:|---:|
| ul51_rvv | x100 | 1506.23 | 1503.43 | 1501.19 | 1501.19 | 1506.23 | 0.3357 |
| ul106_rvv | x100 | 2997.49 | 3018.79 | 3020.72 | 2997.49 | 3020.72 | 0.7750 |
| ul273_rvv | x100 | 7557.23 | 7550.00 | 7557.71 | 7550.00 | 7557.71 | 0.1021 |
| ul51_rvv_c4 | x100 | 1084.98 | 1060.72 | 1056.44 | 1056.44 | 1084.98 | 2.7015 |
| ul106_rvv_c4 | x100 | 1955.59 | 1901.37 | 1958.31 | 1901.37 | 1958.31 | 2.9947 |
| ul273_rvv_c4 | x100 | 3964.15 | 3877.78 | 3923.12 | 3877.78 | 3964.15 | 2.2273 |
| ul106_simde | x100 | 6767.01 | 6772.32 | 6774.60 | 6767.01 | 6774.60 | 0.1122 |
| dl106 | x100 | 571.80 | 580.47 | 579.81 | 571.80 | 580.47 | 1.5163 |
| dl273 | x100 | 1318.12 | 1317.18 | 1320.78 | 1317.18 | 1320.78 | 0.2733 |
| ul51_rvv_a100 | a100 | 7987.06 | 7553.88 | 7504.35 | 7504.35 | 7987.06 | 6.4324 |
| ul106_rvv_a100 | a100 | 16317.08 | 15147.27 | 16343.24 | 15147.27 | 16343.24 | 7.8956 |
| ul273_rvv_a100 | a100 | 40897.09 | 40824.44 | 38637.76 | 38637.76 | 40897.09 | 5.8475 |

X100 最大相对偏差是 **2.9947%**，点名 `ul106_rvv_c4`（k3，三次值 1955.59 / 1901.37 / 1958.31 µs）。九个 X100 点都在任务卡 3% 门槛以内。门槛没有改。

A100 三点的相对偏差（k3，同一张表，任务卡没有给 A100 单独的重复性门槛，数字照列）：

- `ul51_rvv_a100`：6.4324%（7504.35–7987.06 µs）
- `ul106_rvv_a100`：7.8956%（15147.27–16343.24 µs）
- `ul273_rvv_a100`：5.8475%（38637.76–40897.09 µs）

回归判定仍是原来的口径：X100 比基线慢超过 5% 为 FAIL，A100 为 15%。三次基线的判定行都是 PASS。

## 人为失败检查

k3，2026-11-14 05:25:39–05:26:29 CST，运行目录 `20261114_052539_breakcheck`。`t0a_failcheck.stdout` 的最后一行是：

```
VERIFY breakcheck FAIL: ul51_rvv exit=255
```

`t0a_driver.log` 在这一行之后还有 `repeat()` 的 `TypeError`，那是当时汇总没写出来的原因。本次已修好并重新生成 `t0a_repeat.tsv`。

## OFDM 解调计时

`nr_ulsim -P` 没有打印 gNB 侧 OFDM 解调（FFT）的耗时。因此没有往 `table.tsv` 加列，也没有跑 `verify.sh baseline --no-build`。

已有输出（k3，2026-11-14 05:23:09 CST，`20261114_052308_baseline/ul106_rvv.txt`）：

- UE TX 段第 25 行是 `OFDM_MOD_STATS` 2577.86 µs（100 trials）。源码里对应 `ulsim.c` `main` 的打印循环，1720–1722 行，从 `PHY_PROC_TX` 打到 `OFDM_MOD_STATS`。这是 UE 发射调制。
- gNB RX 段从第 28 行 `Total PHY proc rx` 2997.49 µs 开始，后面是 RX PUSCH、信道估计、符号处理、ULSCH 译码和 SRS。没有 OFDM 解调行，也没有 DFT 行。
- 同一次运行的 `dl106.txt` 第 38 行有 `RX_DFT_STATS` 205.49 µs，位于 “UE function statistics” 下。那是下行 UE 接收 DFT，解析器里已有列 `rx_dft_stats_us`。上行各行这一列是空的。

源码（k3，2026-11-14 08:45–08:48 CST，只读；OAI 树同上）：

- `openair1/SIMULATION/NR_PHY/ulsim.c` 的 `main`：1458–1470 行调用 `nr_ofdm_demod_and_rx_rotation`（声明在 `openair1/PHY/MODULATION/nr_modulation.h` 103 行）。1472 行才调用 `phy_procedures_gNB_uespec_RX`。`-P` 的 gNB 打印从 1725 行开始，1726 行是 `printDistribution(&gNB->phy_proc_rx, "Total PHY proc rx")`。这段没有解调计时器。
- `openair1/SCHED_NR/phy_procedures_nr_gNB.c` 的 `phy_procedures_gNB_uespec_RX`（1334 行）：1379 行 `START_MEAS_FULL_SLOT(&gNB->phy_proc_rx, ...)`，1481 行停止。`Total PHY proc rx` 量的是这个函数内部，调用发生在解调之后。
- `openair1/PHY/MODULATION/slot_fep_nr.c` 的 `nr_ofdm_demod_and_rx_rotation`（186 行）对每个天线、每个符号调用 `nr_symbol_fep_ul`（199 行），然后做 fftshift 和相位补偿。这个函数里没有 `start_meas`。
- 同文件的 `nr_symbol_fep_ul`（128 行）在 165 行调用 `dft(...)`，调用前后没有计时。同文件的 UE 函数 `nr_symbol_fep` 在 32–34 行对 `dft` 做了 `start_meas` / `stop_meas`；122–124 行只在 `ue` 非空时把统计记到 `RX_DFT_STATS`。gNB 这条路没有传这个统计量。
- `openair1/PHY/defs_gNB.h` 里和 ofdm/dft 相关的计时字段是 436 行的 `time_stats_t phy_proc_rx`。没有单独的 gNB OFDM 解调统计字段。

要让 `nr_ulsim -P` 打出这个时间，需要改的位置（本任务没有改）：

- FFT 本身：`slot_fep_nr.c` 的 `nr_symbol_fep_ul`，165 行 `dft(...)` 前后。这个函数现在没有 `time_stats_t *` 参数；同文件的 `nr_symbol_fep` 已经有。
- 打印：`ulsim.c` 的 `main`，1726 行 `Total PHY proc rx` 旁边加一条 `printStatIndent`。调用点在同一个 `main` 的 1463 行。可以照该文件里 `channel_stats` / `noise_stats` 的做法，用一个局部 `time_stats_t` 包住 1463–1470 行的 `nr_ofdm_demod_and_rx_rotation`。包住整个函数会计入 FFT、fftshift 和相位补偿；只包 165 行的 `dft()` 则只计 FFT。

## 没有做的

- 没有把解调耗时加进 `table.tsv`。输出里没有这一行，加出来的列会是空的。
- 没有再跑 `verify.sh baseline --no-build`，也没有重跑三次基线。
- 没有改 OAI 源码，没有编译，没有向 `k3-port` 提交。
- 没有改 `verify.sh` 的判定、门槛和回归矩阵。
- 没有碰 `/dev/tcm`，没有装包，没有改 `survey/`、`k3port/board_snapshot_20261114_0526/`、板上 `/opt/oai/k3_port/backup/` 和 `/opt/oai/k3_results_20261114/`。

## 文件

### 板上 `/opt/oai/k3_port/`（k3，2026-11-14 08:48:50 CST 列目录；`backup/` 没有展开）

测试架：`verify.sh`、`parse_meas.py`（本次更新）、`run_t0a.sh`、`baseline.tsv`（仍是 05:23:08 那次 `--set-baseline` 的表）、`progress.txt`、`LAST_RUNDIR`、`T0A_DONE`、`VERIFY_DONE`、`verify.lock`。

本次收尾脚本：`t0a_finish.sh`、`t0a_ofdm_probe2.sh`、`t0a_ofdm_probe3.sh`、`t0a_ofdm_probe4.sh`、`t0a_ofdm_probe5.sh`。

`results/`：

- 四个运行目录 `20261114_052308_baseline`、`20261114_052358_baseline`、`20261114_052449_baseline`、`20261114_052539_breakcheck`。每个里面有 12 个原始输出、`table.tsv`、`META.txt`、`judge.out`、`DONE`、`verify.err`。
- `t0a_repeat.tsv`（08:43:51 重新生成）、`t0a_rundirs.txt`、`t0a_driver.log`、`t0a_run{1,2,3}.stdout`、`t0a_run{1,2,3}.exit`、`t0a_failcheck.stdout`、`t0a_failcheck.exit`、`git_head.txt`、`git_status_before.txt`、`git_status_after.txt`。
- 只读核对留下的 `t0a_finish_status.txt`、`t0a_ofdm_probe.txt`、`t0a_ofdm_probe2.txt`、`t0a_ofdm_probe3.txt`、`t0a_ofdm_probe4.txt`、`t0a_ofdm_probe5.txt`。

### 同步盘（HXTJThinkPad，`C:\Users\HXGLA\Documents\CodeBase\012-oran\_shared\spacemit-k3-oai-l1\k3port\`）

- 改过：`parse_meas.py`。
- 新建：`T0a_REPORT.md`、`t0a_finish.sh`、`t0a_ofdm_probe2.sh`、`t0a_ofdm_probe3.sh`、`t0a_ofdm_probe4.sh`、`t0a_ofdm_probe5.sh`。
- 原有、未改：`verify.sh`、`run_t0a.sh`，以及 `board_snapshot_20261114_0526/`（里面的 `t0a_repeat.tsv` 仍是空文件，那是格式串出错时留下的）。
- `results/`：`baseline.tsv`；四个运行目录下各一份 `table.tsv`；`t0a_repeat.tsv`；以及上面那六份核对输出。2026-11-14，HXTJThinkPad 上把取回的 `baseline.tsv` 和四份 `table.tsv` 与快照里的同名文件做了 SHA256，一致。

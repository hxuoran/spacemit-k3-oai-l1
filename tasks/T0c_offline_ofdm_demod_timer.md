# T0c（离线部分）给 `nr_ulsim -P` 补上 gNB 侧 OFDM 解调的计时

离线卡。先读 `AGENTS.md`，尤其“离线阶段”一节。再读 `k3port/T0a_REPORT.md` 的“OFDM 解调计时”一节，那里有全部位置。

## 为什么做

`nr_ulsim -P` 打印的 `Total PHY proc rx` 量的是 `phy_procedures_gNB_uespec_RX` 内部，而每时隙 14 次 FFT 的 `nr_ofdm_demod_and_rx_rotation` 在它之前调用，没有被计时。现在回归表里的上行数字都缺这一块。里程碑 M1 的口径是“含 OFDM 解调的整条上行链路”，所以必须先能量出来。

已核实的位置（上游提交 `dfb296a`，只读参考目录里行号相同）：

- `openair1/SIMULATION/NR_PHY/ulsim.c`：821–822 行有局部的 `time_stats_t channel_stats`、`noise_stats`；1463–1470 行调用 `nr_ofdm_demod_and_rx_rotation`；1472 行调用 `phy_procedures_gNB_uespec_RX`；1726 行 `printDistribution(&gNB->phy_proc_rx, "Total PHY proc rx")`；1756–1757 行打印 `channel_stats`、`noise_stats`。
- `openair1/PHY/MODULATION/slot_fep_nr.c`：`nr_ofdm_demod_and_rx_rotation` 对每个天线每个符号调 `nr_symbol_fep_ul`，再做 fftshift 和相位补偿；`nr_symbol_fep_ul` 里调 `dft(...)`，没有计时。

## 要交付的东西（放 `k3port/T0c/`）

1. `apply_T0c.py`：幂等补丁脚本，只改 `ulsim.c`：
   - 加一个局部 `time_stats_t ofdm_demod_stats = {0};`（照 `channel_stats` 的做法）；
   - 用 `start_meas` / `stop_meas` 包住 1463–1470 行的那次调用；
   - 在 `-P` 的 gNB 打印段，`Total PHY proc rx` 旁边加一行，名字固定为 `gNB OFDM demod + RX rotation`，用该文件里已有的打印函数；
   - 不改 `slot_fep_nr.c`，不改任何函数签名。
   - 锚点按内容匹配，不按行号；找不到就退出不改。
   - 核实 `ofdm_demod_stats` 需不需要像别的统计量那样做 `reset_meas` 或初始化，核实 `-P` 打印处用的单位换算是否与旁边几行一致。
2. 改 `k3port/parse_meas.py`：解析新的一行，在表里加一列 `ofdm_demod_us`；再加一列 `ul_chain_us` = `Total PHY proc rx` + `ofdm_demod_us`（只对上行点；缺任一项就留空）。**`judge` 的比较对象、门槛、判定逻辑一律不改**，新列只是多报两个数。老的输出文件（没有这一行）解析结果必须和现在完全一样，除了多出两个空列。
   - **不要改 `k3port/verify.sh`**（另一张卡在改它）。如果你认为 `verify.sh` 必须配合改动，写进 NOTES，不要动手。
   - `baseline.tsv` 的列会因此变化。说明上板后需要重新 `--set-baseline` 一次，以及为什么这不算放宽门槛。
3. `build_and_test.sh`（以后在 k3 上跑）：执行 `apply_T0c.py`、`ninja nr_ulsim`、用 `taskset -c 4-7` 跑一次 106 PRB 的 `nr_ulsim`（命令行照 `k3port/verify.sh` 里 `ul106_rvv` 那一点），检查输出里出现新的一行且数值大于 0，然后用 `parse_meas.py` 解析这份输出和一份老输出，检查列数一致。最后输出 `SELFTEST T0c PASS/FAIL`。
4. `NOTES.md`。里面要有一段预期：40 MHz（2048 点）每符号 DFT 实测 205.6 µs（k3，X100，2026-11-14，下行 UE 侧的 `RX_DFT_STATS`），14 个符号约 2.9 ms，再加 fftshift 和相位补偿。上板后如果新计时离这个估计差很多，要先查原因。

## 不要做的

- 不连板，不编译，不运行（包括不在会话机上跑 `parse_meas.py`）。
- 不改 `verify.sh`、不改判定。
- 不改只读参考目录里的任何文件。

## 最后回复

每个文件的路径和状态；`parse_meas.py` 改了哪些行；你不确定的地方。

# T0c 离线笔记

机器 HXTJThinkPad，2026-11-14。离线卡。没有连 k3，没有编译，没有运行 `parse_meas.py`、`apply_T0c.py` 或 `nr_ulsim`。下面所有文件的状态都是**已写、未编译、未运行**。不能把这一步写成通过或已验证。

## 做了什么

给 `nr_ulsim -P` 补 gNB 侧 OFDM 解调计时，并让解析器多报两列。只改 `ulsim.c` 的计划写在 `apply_T0c.py` 里，离线阶段没有对只读参考树执行它。

只读参考是 HXTJThinkPad 上的 `C:\Users\HXGLA\k3-oai-src\openairinterface5g\`（上游 `dfb296a`）。对照过的位置：

- `openair1/SIMULATION/NR_PHY/ulsim.c`：`channel_stats` 在 821 行，`reset_meas(&gNB->phy_proc_rx)` 在 1035 行，`nr_ofdm_demod_and_rx_rotation` 的调用在 1463–1470 行，`-P` 的 `printDistribution(&gNB->phy_proc_rx, "Total PHY proc rx")` 在 1726 行。`case 'P'` 同时把 `print_perf` 和 `cpu_meas_enabled` 设为 1。`start_meas` / `stop_meas` 只在 `cpu_meas_enabled` 时计数。
- `openair1/PHY/MODULATION/slot_fep_nr.c`：`nr_ofdm_demod_and_rx_rotation` 对每根接收天线、每个 `symbols_per_slot` 里被标记使用的符号调用 `nr_symbol_fep_ul`（里面是 `dft`），然后做 fftshift 和相位补偿。这个文件不改。
- `common/utils/time_meas.h`：`clock_gettime_oai()` 返回纳秒。`printStatIndent` 和 `printDistribution` 的均值都是 `diff/trials/1000.0`，单位是微秒。
- `common/utils/time_meas.c`：`reset_time_stats_sorted_list` 在排序列表没初始化时直接返回。所以对 `{0}` 的 `time_stats_t` 调用 `reset_meas` 不会去碰没分配的列表。`printStatIndent` 不读这个列表，因此没有调用 `init_sorted_list_meas`。

补丁插进去的四段：

1. `time_stats_t ofdm_demod_stats = {0};`，紧挨在 `channel_stats` 后面。
2. `reset_meas(&ofdm_demod_stats);`，紧挨在 `reset_meas(&gNB->phy_proc_rx)` 后面，每个 SNR 点开始时清零。
3. `start_meas` / `stop_meas` 只包住那一次 `nr_ofdm_demod_and_rx_rotation` 调用，不包前面给 `was_symbol_used` 赋值的几行。
4. 在 `Total PHY proc rx` 的下一行用 `printStatIndent`，名字固定为 `gNB OFDM demod + RX rotation`。

`channel_stats` 和 `noise_stats` 只做 `{0}`，SNR 循环里不 `reset_meas`，会跨 SNR 点累加。新的这一行要和 `Total PHY proc rx` 相加，必须覆盖同一次 SNR 的同批 trial。`phy_proc_rx` 每个 SNR 点都会清零；`-s 25 -S 25.2` 的步长是 0.2，第一点若没通过吞吐检查还会跑 25.2。解析器保留标签的最后一次出现。不清零的话，最后一行的解调时间会带上前面的 SNR，而 `Total PHY proc rx` 不会。所以这里要 `reset_meas`，不能照搬 `channel_stats` 不清零的做法。`{0}` 仍然要，和 `channel_stats` 一样，保证第一次使用前字段是 0。

调用和 `phy_procedures_gNB_uespec_RX` 都在同一个 HARQ `while (round ...)` 里，每个 round 各一次。`phy_procedures_nr_gNB.c` 里 `START_MEAS_FULL_SLOT(&gNB->phy_proc_rx, ...)` 到 `STOP_MEAS_FULL_SLOT` 也是每次进入该函数一对。回归点 CRC 为 0 时只有 round 0，两边的 trials 都应是 `-n` 的次数。

打印用 `printStatIndent` 而不是 `printDistribution`。T0a 报告写的就是 `printStatIndent`。它和旁边的 `RX PUSCH time` 用同一个函数、同一套单位换算。`printDistribution` 还会多打一行 `Statistics`，而且不 `init_sorted_list_meas` 的话分位数是 0。`|__` 前缀是这个打印函数自带的，不表示这段时间包含在 `phy_proc_rx` 里面。解析器会去掉一层或多层 `|__`。

`printStatIndent` 末尾的 `total [ms]` 是原有格式：实际打印的是 `diff/1000`，也就是总微秒，标签却写着 `[ms]`。现有的 `OFDM_MOD_STATS` 行就是这样。解析器只取每 trial 的 `us` 字段，不取这个总数。

## 解析器

`k3port/parse_meas.py`：

- 表头在原来的 `compare_us` 后面追加 `ofdm_demod_us`、`ul_chain_us`。原来的 17 列顺序不变，`compare_us` 仍是第 17 列。
- `ofdm_demod_us` 来自标签 `gNB OFDM demod + RX rotation` 的最后一次出现。
- `ul_chain_us` 只在 `kind == "ul"` 且 `total_phy_proc_rx_us` 和 `ofdm_demod_us` 都非空时填写，值为两个十进制数之和。缺任何一个就留空。下行点留空。
- `compare_us` 仍然是：下行 `phy_proc_tx_us`，其余 `total_phy_proc_rx_us`。没有改成整条链路。
- `judge()` 的比较对象、5% / 15% 门槛、失败条件、`repeat()` 都没有改。
- `--self-test` 里三份旧样本多期望了两个空列。这三份样本在板上的路径是 `/opt/oai/k3_results_20261114/` 下的旧输出，本身没有新行。这个自测本次没有跑。

老的 `nr_ulsim` 输出没有这一行时，原有各列应和现在一样，只是行尾多两个空字段。`build_and_test.sh` 用快照里的一份真实旧输出锁了这一点，期望 `total_phy_proc_rx_us` 和 `compare_us` 都是 `3014.32`，首轮 `0/100`。那是 k3、2026-11-14 05:25:40 CST、`20261114_052539_breakcheck/ul106_rvv.txt` 里的数，不是这次新跑的。

## 基线为什么要重设，以及为什么这不是放宽门槛

`verify.sh` 不用改。它已经调用 `parse_meas.py --header` 和 `--row`，新列会随解析器进 `table.tsv`。它数的是数据行数（仍是 12 个点），不是列数。`judge` 按列名读 `compare_us`，不按列号。

上板并且这次补丁已经编进 `nr_ulsim` 之后，用现有的 `verify.sh <名字> --set-baseline` 重新写一次 `baseline.tsv`。原因有两个：新表比 2026-11-14 05:23:08 那份基线多两列；`compare_us` 的参考值应来自打过补丁的那份二进制。重新设基线换的是同一指标的参考数字，不是比较规则：

- 上行比的仍是 `Total PHY proc rx`，不是 `ul_chain_us`。
- 下行比的仍是 `PHY proc tx`。
- x100 仍是比基线高出 5% 才失败，a100 仍是 15%。
- 两个新列不进入 `judge`。

在重设之前，旧的 `baseline.tsv` 依然能被 `judge` 按列名读到 `compare_us`。不要为了让新列参加判定去改 `verify.sh`。

## 预期耗时

40 MHz、2048 点、每符号 DFT：任务卡给的实测是 205.6 µs（k3，X100，2026-11-14，下行 UE 的 `RX_DFT_STATS`）。14 个符号是 14 × 205.6 = 2878.4 µs，约 2.9 ms。还要加上每个符号的 fftshift 和相位补偿，所以新计时应在这个数之上、同一量级。

这个 205.6 µs 不是 gNB 上行这条函数的实测。旁边两次同板同日的下行 `dl106` `RX_DFT_STATS` 是：T0a 报告里 05:23 baseline 的 205.49 µs，以及 breakcheck 输出里的 206.18 µs。都是每符号、每 trial 的均值（那次输出 trials 是 1400，即 100 个时隙 × 14 个符号）。

和这次回归命令的对应关系（只读源码，不是这次跑出来的）：

- `ulsim.c` 默认 `mu = 1`，命令没有 `-u`。`-R 106` 在 30 kHz 那一档（`common/utils/nr/nr_common.c` 里 30 kHz 的 `case 106`）是 40 MHz、采样率 61.44 MHz。`threequarter_fs` 默认 0。61.44e6 / 30e3 = 2048 点。
- 命令是 `-z 1`，一根接收天线。解调按天线再按符号循环。
- `was_symbol_used[0..13]` 在调用前全部设为 true。循环上界是 `symbols_per_slot`。命令没有 `-p`，不是扩展 CP。`NR_SYMBOLS_PER_SLOT` 是 14。
- 输出里的 `Num symbols: 12` 是 PUSCH 的 `nb_symb_sch`，不是 FFT 的符号数。不要用 12 × 205.6 µs 当期望。

上板后如果新行离约 2.9 ms 差很多，先查原因，再引用这个数。值得对一下的几种情况：接近 205 µs（像只量了一个符号）、接近 12 × 205 µs（误用了 PUSCH 符号数）、trials 和同一段里的 `Total PHY proc rx` 不一致、或者比 2.9 ms 大出一个数量级。这个估计不是自测的通过门限。`build_and_test.sh` 只检查数值大于 0，以及 trials 和 `Total PHY proc rx` 那一行一致。

成功跑在 SNR 25 打印 `PUSCH test OK` 后会 `break`，通常打不出第二个 SNR。因此自测的成功路径看不到 `reset_meas` 在 25.2 那一点上的作用。reset 是为了失败后续跑时两列仍对齐。

## 上板后第一步

1. 把本目录 `k3port/T0c/` 和更新过的 `k3port/parse_meas.py` 放到 k3 的 `/opt/oai/k3_port/`，保持 `T0c` 和 `parse_meas.py` 同级。`build_and_test.sh` 读的就是上一级的 `parse_meas.py`，这和 `verify.sh` 里的 `$ROOT/parse_meas.py` 是同一路径。不要只拷 `T0c`。
2. 在 k3 上执行：`bash /opt/oai/k3_port/T0c/build_and_test.sh`
3. 看最后一行是 `SELFTEST T0c PASS` 还是 `SELFTEST T0c FAIL: ...`。这才是第一次编译和第一次运行。
4. 打开同目录的 `ul106_rvv_t0c.txt`，看新行的每 trial 微秒数，按上面的约 2.9 ms 检查。差很多就先查，不要直接拿去填里程碑。
5. 自测没有问题时，再用现有的 `verify.sh <名字> --set-baseline` 跑一次回归。不要改它的判定。
6. 板上 OAI 树的提交按项目规矩由上板的会话做。这次离线没有提交。

脚本会拒绝在主机名不是 `k3` 时继续，所以不会在会话机上改源码。它也不会改只读参考树（路径里有 `k3-oai-src` 就退出）。

## 文件

| 路径 | 状态 |
|---|---|
| `k3port/T0c/apply_T0c.py` | 已写。未在本机执行，未打进任何 `ulsim.c` |
| `k3port/T0c/build_and_test.sh` | 已写。未在本机执行 |
| `k3port/T0c/old_ul106_rvv.txt` | 已写。是快照 `board_snapshot_20261114_0526/results/20261114_052539_breakcheck/ul106_rvv.txt` 的字节拷贝，快照本身没改 |
| `k3port/T0c/NOTES.md` | 已写 |
| `k3port/parse_meas.py` | 已改。未运行 |
| `k3port/verify.sh` | 没改 |
| 只读参考树、`board_snapshot_20261114_0526/` | 没改 |

上板跑完脚本后才会出现、现在还不存在的文件：`ninja_nr_ulsim.log`、`ul106_rvv_t0c.txt`、`selftest_header.tsv`、`selftest_new_row.tsv`、`selftest_old_row.tsv`、`selftest_old_dl_row.tsv`，以及板上 `ulsim.c.orig_k3`。

## 不确定的地方

- 没有连板，没有把板上的 `ulsim.c` 和只读参考逐字节对过。锚点对不上时脚本退出且不改文件。只读参考这份 `ulsim.c` 在 HXTJThinkPad 上是 CRLF；脚本读入时折成 LF 再匹配，写回时用原来的换行。板上的文件应按 LF。
- 没有编译，也没有跑解析器。新行的字段位置是按 `printStatIndent` 的格式串和现有 `|__ OFDM_MOD_STATS` 行推的。
- `reset_meas` 对未初始化排序列表是安全的，依据是读过的 `reset_time_stats_sorted_list`，没有执行过。
- 约 2.9 ms 是下行 UE 每符号 DFT 乘 14，再加上还没单列测过的 fftshift 和相位补偿。不是这条 gNB 函数的实测。
- 自测成功路径（SNR 25 通过后 break）不会走到第二个 SNR，因此不会当场证明 `reset_meas` 在多 SNR 时有必要。
- `build_and_test.sh` 把旧行锁在 `3014.32` 和首轮 `0/100` 上。这只对这份拷贝成立。换一份旧输出而不改期望，自测会失败。
- `parse_meas.py` 里 `--self-test` 的新断言没有跑。它依赖板上 `/opt/oai/k3_results_20261114/` 的旧文件仍然没有这一行。

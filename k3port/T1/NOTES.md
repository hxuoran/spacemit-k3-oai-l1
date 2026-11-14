# T1 离线笔记（HXTJThinkPad，2026-11-14）

本卡只写了上板用的脚本，并给 `k3port/verify.sh` 加了两个环境变量。没有 ssh、没有 scp、没有在会话机上编译或运行这些脚本，也没有改 OAI 源码、CMake 文件和 `k3port/parse_meas.py`。下面所有脚本的状态都是 **已写、未编译、未运行**。不能写成通过。

## 文件

| 路径（HXTJThinkPad 同步盘） | 状态 |
|---|---|
| `012-oran/_shared/spacemit-k3-oai-l1/k3port/T1/configure_vec_build.sh` | 已写，未运行 |
| `012-oran/_shared/spacemit-k3-oai-l1/k3port/T1/check_simde_rvv.sh` | 已写，未运行 |
| `012-oran/_shared/spacemit-k3-oai-l1/k3port/T1/run_t1.sh` | 已写，未运行 |
| `012-oran/_shared/spacemit-k3-oai-l1/k3port/T1/NOTES.md` | 本文件 |
| `012-oran/_shared/spacemit-k3-oai-l1/k3port/verify.sh` | 已改，未运行 |

本卡不是函数移植，没有 C 实现，也没有自测程序。任务卡要求的是构建选项实验，并且不许改 OAI 源码。

三个变体的编译选项（`configure_vec_build.sh` 和 `check_simde_rvv.sh` 里各写了一份，必须保持一致）：

- `vec_o2`：`-O2 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc`
- `vec_o3`：`-O3 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc`
- `vec256_o3`：`-O3 -march=rv64gcv_zvl256b_zba_zbb_zbc_zbs_zvbb_zvbc -mrvv-vector-bits=zvl`（只许在 X100 上跑）

## verify.sh 改了哪些行

文件：`k3port/verify.sh`。判定调用、BLER、耗时门槛都没动。`parse_meas.py` 没动。

- 第 7–8 行：注释，说明 `K3_BUILD` 和 `K3_SKIP_A100`。
- 第 15 行：`BUILD=${K3_BUILD:-/opt/oai/openairinterface5g/cmake_targets/ran_build/build}`。没设或设成空字符串时仍是原来的目录。
- 第 97–102 行：结果目录的 `META.txt` 增加 `# build=<实际用的目录>`，以及 `# K3_SKIP_A100=1` 或变量的原值（没设则是 `unset`）。
- 第 190–198 行：`K3_SKIP_A100=1` 时不跑 `ul51_rvv_a100`、`ul106_rvv_a100`、`ul273_rvv_a100`，期望行数改为 9。没设这个变量时仍跑这三点，期望行数仍是 12。
- 第 200–201 行：点数检查从写死的 12 改成和上面的期望行数比较。不相等仍是 `FAIL`。
- 第 203 行起的 `judge_args`、`--judge`、PASS/FAIL 出口没改。

本次读到的 `k3port/parse_meas.py` 里，`judge()` 只遍历本次表里的行（约 153–200 行），不要求基线里有、而本次没跑的点也出现。所以跳过三个 A100 点之后，仍用原来的门槛比那 9 行：X100 慢于基线超过 5% 为 FAIL，A100 为 15%。T0c 同时在改 `parse_meas.py`。如果它改成“基线里的点这次必须都在”，`K3_SKIP_A100=1` 会在 judge 阶段 FAIL。那是另一张卡的事。

另外：`K3_SKIP_A100=1` 再加 `--break-point ul51_rvv_a100`（或另外两个 A100 点）时，断点检查仍认为这个名字合法，但那个点不会跑，注入的失败不会发生。`run_t1.sh` 不会这样组合。不要手写这种组合。

## 为什么 -O3 不能只写进 CMAKE_C_FLAGS

离线参考树（HXTJThinkPad，`C:\Users\HXGLA\k3-oai-src\openairinterface5g\CMakeLists.txt`，上游 `dfb296a`）里：

- 第 282–283 行把 `${CMAKE_C_FLAGS}` 接在 `-funroll-loops` 后面。
- 第 332–333 行把 `CMAKE_C_FLAGS_RELWITHDEBINFO` 设成 `"-ggdb2 -DMALLOC_CHECK_=3 -fno-delete-null-pointer-checks -O2"`。

gcc 同一条命令上有多个 `-O` 时，最后一个生效。只把 `-O3` 放进 `CMAKE_C_FLAGS`，后面的 RelWithDebInfo `-O2` 会盖住它。`survey/k3_results_20261114/plan_probe.txt` 里某个 PHY 目标的 FLAGS 以 `-fno-delete-null-pointer-checks -O2` 结尾，和这个顺序一致。板上的 `CMakeLists.txt` 还有允许 riscv64、去掉 `-march=native` 的补丁，补丁原文不在这份离线检出里，所以不能断定板上这两行一字未改。

`configure_vec_build.sh` 因此做了两件事，都只作用在新目录 `build_<变体>` 上：

1. 从旧目录的 `CMakeCache.txt` 读出外部缓存项，原样做成 `-D`，只把变体选项追加到 `CMAKE_C_FLAGS` / `CMAKE_CXX_FLAGS`。编译器改成一个包装脚本，包装脚本 `exec` 缓存里的原编译器，并在参数最后再加一次 `-O2` 或 `-O3`。
2. cmake 生成 `build.ninja` 之后，给以两个空格开头的 `FLAGS =` 行末尾再追加同一个 `-O`。这样 ninja 文件里能看见它。若 ninja 重新跑 cmake 把这一行冲掉，包装脚本仍会在真正执行时把 `-O` 加在最后。日志里有 `sample_FLAGS_tail` 和 `sample_FLAGS_tail_after_ninja`。

追加的是 `-O`，不是 `-march`。CMake 的顺序是目录标志在前、目标自己的 `COMPILE_OPTIONS` 在后。`libldpc_spacemit` 在板上的 `CODING/CMakeLists.txt` 里已有 `-march=rv64gcv_zvl256b_zvbb`（离线检出里没有这段，见 `oai-patch/scripts/apply_spacemit_ldpc_patch.py`）。最后一条 `-march` 生效，所以这个 `.so` 自己的 march 应仍是它原来的那条。`-mrvv-vector-bits=zvl` 不会被后一条 `-march` 清掉，所以 `vec256_o3` 里这个 `.so` 也会变成固定 256 位。这是按 CMake 的标志顺序推的，生成的 `build.ninja` 还没看到。上板后在 `build_<变体>/build.ninja` 里搜 `ldpc_spacemit` 的 FLAGS 确认。

旧目录 `cmake_targets/ran_build/build` 不配置、不编译。脚本记下它的 `CMakeCache.txt` 和 `build.ninja` 的 mtime，结束后若变了就报 FAIL。缓存里指向旧构建目录的键名会写到 `/opt/oai/k3_port/T1/<变体>.cache_points_at_old.txt`（k3），值仍原样传回去，避免把已经编好的 asn1c 之类丢掉。这些键的具体名字现在未知。

## 固定 256 位为什么不能上 A100

`vec_o2` 和 `vec_o3` 的 `-march=rv64gcv_...` 没有 `-mrvv-vector-bits=zvl`。这是可变向量长度，同一份二进制可以在 X100（VLEN 256）和 A100（VLEN 1024）上跑。这两档 `run_t1.sh` 会清掉 `K3_SKIP_A100`，回归矩阵仍是 12 个点，含三个 A100 点。

`vec256_o3` 加了 `zvl256b` 和 `-mrvv-vector-bits=zvl`。GCC 对 `zvl` 的定义是：把 zvl 扩展给出的最小 VLEN 当成固定寄存器长度，生成的代码在更大的 VLEN 上不正确。这里最小长度是 256 位。A100 的 VLEN 是 1024。编译器会按 256 位寄存器安排 VL 和寄存器组；硬件寄存器却是 1024 位，整寄存器的加载/移动会搬走编译器没计入的数据，循环次数也会错。所以不是“没测过，也许能跑”，而是这种编译模型在更宽的 VLEN 上不成立。

这和现有的 `libldpc_spacemit` 不一样。那个目标只有 `-march=rv64gcv_zvl256b_zvbb`，没有 `-mrvv-vector-bits=zvl`。`zvl256b` 单独表示“VLEN 至少 256”，`vsetvl` 仍按硬件 VLMAX 来，所以今天的基线可以在 A100 上跑。不要给那个库补上 `-mrvv-vector-bits=zvl`。

`run_t1.sh` 保证 `vec256_o3` 不会被它自己送到 A100：

- 全文件只有一处调用 `verify.sh`。`vec256_o3` 那一处固定带 `K3_BUILD=<新目录>` 和 `K3_SKIP_A100=1`。另外两档用 `env -u K3_SKIP_A100`，避免外壳里残留的变量把它们的 A100 点也跳掉。
- `verify.sh` 在 `K3_SKIP_A100=1` 时不调用 `a100_exec.py`，也不跑那三个 A100 点。
- 配置和 ninja 在 `taskset -c 0-7` 下跑（X100）。cmake 的试运行程序跟着这个亲和性，不会落到 A100。
- 新目录里写 `X100_ONLY.txt`。没有这个文件，`run_t1.sh` 拒绝调用 verify。
- 本脚本不调用 `a100_exec.py`。

这挡不住有人在 k3 上手动把 `build_vec256_o3` 里的二进制用 `a100_exec.py` 拉起来。不要那样做。

## 某个文件向量化之后 BLER 不为 0，上板后怎么二分

现在不实现。BLER 不为 0 的耗时不要写进结论。`summary.tsv` 会照抄 `judge.out` 的数字，只供编排会话看。

1. 从该变体的 `judge.out` 或 verify 最后一行确认是哪一个点、是 `round1_errors` 还是 `exit` 不为 0。只复现那一个点，用 verify 里同一条命令，X100 上是 `taskset -c 4-7`。
2. 在 `build_<变体>/build.ninja` 里找到这个二进制的对象列表（链接那一条的输入）。不要改 OAI 的 CMakeLists，也不要改旧的 `build`。
3. 把 `build.ninja` 复制为 `build.ninja.bak`。对象列表对半。对其中一半，在对应的 `FLAGS =` 行里把本次加上的 `-march=rv64gcv...`（以及 `vec256_o3` 的 `-mrvv-vector-bits=zvl`）换成 `-march=rv64gc`，让这一半回到基线 ISA。只改新目录里的 `build.ninja`。
4. `ninja -C build_<变体> nr_ulsim` 或 `nr_dlsim`，再跑那一个点。BLER 回到 0，坏文件在这一半；否则在另一半。恢复 `build.ninja.bak`，再分。直到一个 `.c` 文件。
5. 记下来的是文件名和现象。自动向量化错了，以后可以在该目标所在的那个 `CMakeLists.txt` 里写 `set_source_files_properties(foo.c PROPERTIES COMPILE_OPTIONS "-fno-tree-vectorize")`。SIMDe 或手写内部函数在打开 `v` 之后走了另一条实现，`-fno-tree-vectorize` 不够，因为最后一条 `-march` 会换掉整个架构，这个文件要用 `-march=rv64gc`。两条都还没加，本卡不加。

`-march=rv64gc` 会丢掉该文件上的 `zba`/`zbb`/`zbc`/`zbs`/`zvbb`/`zvbc`。二分阶段这是故意的：先找出文件，再决定要关的是向量还是某一个扩展。

## 磁盘和时间（估计，不是实测）

k3，2026-11-14 03:59 CST，`survey/k3_survey_20261114.txt`：`/dev/sda3` 容量 117G、已用 7.2G、可用 104G。同一天的 `survey/k3_postreboot_20261114.txt` 里，现有 `nr_ulsim` 约 90.3 MiB（94635544 字节），`nr_dlsim` 约 90.4 MiB（94737288 字节）。没有 `ran_build/build` 的 `du`。对象文件比这两个二进制大得多。三个新目录按每个数 GB、合计大约 5–20 GB 估计。104G 空闲从量级上装得下，但是估计。上板后以脚本日志里的 `df -h /opt/oai` 和事后的 `du` 为准。

没有 k3 上从空目录编这组目标的计时。T0a 一次已经编好的回归大约 50 秒（k3，2026-11-14 05:23:08–05:23:58），那不是全量编译。按 8 个 X100 核从零编 PHY 仿真器估计，每个变体 cmake + ninja 大约 0.5–2 小时，三个串行大约 2–6 小时。估计。以 `/opt/oai/k3_port/T1/<变体>.log` 里的时间戳为准。ninja 用了 `-j 8`，只是把并行度限制在 X100 的 8 个核上，不是调过的数字。

## 上板后第一步

在 k3 上，不要在 HXTJThinkPad 上跑：

1. 把同步盘的 `k3port/verify.sh` 拷到 `/opt/oai/k3_port/verify.sh`。`run_t1.sh` 会检查这份文件里有没有 `K3_BUILD` 和 `K3_SKIP_A100`，没有就退出，避免拿旧脚本去测基线二进制。
2. 把 `k3port/T1/configure_vec_build.sh`、`check_simde_rvv.sh`、`run_t1.sh` 拷到 `/opt/oai/k3_port/T1/`。
3. `bash /opt/oai/k3_port/T1/run_t1.sh`。它自己 `setsid nohup` 脱离会话。日志 `/opt/oai/k3_port/T1/run_t1.log`，完成标记 `/opt/oai/k3_port/T1/T1_DONE`（开始时会删掉旧标记）。
4. 每个变体的编译日志是 `/opt/oai/k3_port/T1/<变体>.log`，最后一行在 `<变体>.done`。verify 的结果仍在 `/opt/oai/k3_port/results/`，汇总表在 `/opt/oai/k3_port/T1/summary.tsv`。SIMDe 检查在 `/opt/oai/k3_port/T1/simde_rvv.txt`。
5. 某一个变体编译失败或 verify 为 FAIL，脚本记下来并继续下一个。`T1_DONE` 里的 `fail_count` 不是“结果正确”。

## 不确定的地方

- 发行版 SIMDe 有没有 RVV 原生实现、哪个宏打开、三个变体下会不会定义 `SIMDE_ARCH_RISCV_V`：未知。`/usr/include/simde` 不在这台会话机上。`check_simde_rvv.sh` 只在 k3 上读头文件，并用 `/usr/bin/cc -dM -E` 看宏。`nomarch` 那一段是对照，不是第四个构建变体。
- 板上 `CMakeLists.txt` 的 riscv 补丁原文未知。`-O2` 盖住 `-O3` 的判断来自离线 `dfb296a` 的第 332–333 行，加上 `plan_probe.txt` 的 FLAGS 顺序。若板上已经改掉这个 `set(CMAKE_C_FLAGS_RELWITHDEBINFO ...)`，包装脚本多加的 `-O` 仍然是最后一条，不会把 `-O3` 降回去。
- 旧 `CMakeCache.txt` 里哪些键指向旧构建目录，未知。mtime 只守 `CMakeCache.txt` 和 `build.ninja` 两个文件，守不住旧目录里的其它文件被 cmake 碰到。
- ninja 的两空格 `FLAGS =` 是按 CMake 的 Ninja 生成器习惯写的。若板上的 cmake 缩进不同，sed 对不上，配置会 FAIL，不会静默编出仍是 `-O2` 的树。
- `parse_meas.py` 会被 T0c 改。本卡对“9 个点也能过 judge”的理解只对得上本次读到的版本。
- 磁盘占用和编译时间是估计。
- 新构建目录里的二进制文件名按离线 `CMakeLists.txt` 写成 `libldpc.so`、`libldpc_orig.so`、`libldpc_spacemit.so`、`libdfts.so`。ninja 成功但这些文件不在构建目录根上时，配置记 FAIL。若板上的输出名不同，这是误报，看 ninja 日志。

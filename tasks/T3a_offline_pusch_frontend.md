# T3a（离线部分）PUSCH 前端三个函数的 RVV 版

离线卡。先读 `AGENTS.md`，尤其“离线阶段”一节。背景见 `PORTING_PLAN_261114.md` 2.3 节和 T3。

## 为什么是这三个

k3 上 `perf` 采样（2026-11-14，`nr_ulsim` 40 MHz，X100，占整个进程的比例）：

| 函数 | 占比 | 源文件（只读参考目录） |
|---|---|---|
| `nr_channel_compensation` | 5.05% | `openair1/PHY/nr_phy_common/src/nr_channel_compensation.c` |
| `apply_nr_rotation_symbol_fftshifted_RX` | 3.06% | `openair1/PHY/MODULATION/slot_fep_nr.c` |
| `nr_16qam_llr` | 0.87% | `openair1/PHY/nr_phy_common/src/nr_compute_llr.c` |

这些函数现在是 x86 SIMD 写法，在 k3 上经 SIMDe 编成标量。

## 要交付的东西（放 `k3port/T3a/`）

对每个函数：

1. `<函数名>_rvv.h`：RVV 实现。要求：
   - **与原实现逐位相同。** 定点乘法的舍入、移位、饱和要和原实现用到的 x86 指令语义一一对应（例如 `_mm_mulhrs_epi16` 的舍入、`_mm_madd_epi16` 的回绕、`_mm_packs_epi32` 的饱和、`_mm_srai_epi32` 的算术移位）。在 NOTES 里列出原实现用到的每条 x86 指令和你对应的 RVV 写法。
   - 可变向量长度写法，尾部用 `vsetvl` 处理，不读写越界。原实现有时会多处理到向量宽度的整数倍（多写几个元素到缓冲区的填充区），这种地方要搞清楚调用方是否依赖这个行为，写进 NOTES；默认不越界写。
   - 函数签名与原函数一致，名字加 `_rvv` 后缀。
2. `test_<函数名>.c`：独立自测程序，按 `AGENTS.md` 的要求，把原函数（从板上 OAI 树里取源文件一起编，经 SIMDe）和 RVV 版放在同一个程序里逐位对比，并各自计时（中位数）。原函数依赖的 OAI 头文件和类型很多，自测程序要尽量只编必要的源文件；如果原函数所在的源文件拖进太多依赖，就在自测里用 `#include` 该源文件加必要的桩，做法写进 NOTES。
3. 三个函数共用一个 `build_and_test.sh`（以后在 k3 上跑），逐个编译运行，X100 和 A100 各一遍，汇总出 `SELFTEST T3a PASS/FAIL`，并打印每个函数在两类核上原实现和 RVV 版的耗时。
4. `apply_T3a.py`：幂等补丁脚本，把三个 `_rvv.h` 接进 OAI：用宏 `K3_RVV_FRONTEND` 加 `__riscv_v` 控制，原实现保留为 `#else` 分支。离线不执行。
5. `NOTES.md`。

## 要想清楚并写进 NOTES 的

- 这三个函数各自被谁调用、调用时典型的长度（40 MHz、106 PRB 时每次处理多少个资源粒子）、有没有按天线或按符号分片。这决定了 A100 上值不值得跑。
- `nr_16qam_llr` 所在文件里还有 QPSK、64QAM、256QAM 的 LLR 函数，结构类似。本卡只做 16QAM，但请在 NOTES 里说明其余几个是否可以用同一套写法，各自的差异在哪。
- `apply_nr_rotation_symbol_fftshifted_RX` 本质是一个复数逐点乘旋转因子，请核实旋转表是怎么生成的、是否每个符号一个常数，如果是常数乘，RVV 版可以更简单。

## 不要做的

- 不连板，不编译，不运行。
- 不改只读参考目录里的任何文件。
- 不做这三个之外的函数。

## 最后回复

每个文件的路径和状态；每个函数的“x86 指令 → RVV 写法”对应表；你不确定的地方（按“会不会影响逐位相同”排序）。

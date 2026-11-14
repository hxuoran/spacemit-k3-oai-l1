# T2a（离线部分）DFT 后端 `libdfts_spacemit.so`：FFTW 加 RVV 转换

离线卡。先读 `AGENTS.md`，尤其“离线阶段”一节。背景见 `PORTING_PLAN_261114.md` 2.3 节和 T2。

## 为什么做

k3 上 `perf` 采样（2026-11-14，40 MHz，X100）：`libdfts.so` 占 `nr_ulsim` 整个进程的 45.3%、`nr_dlsim` 的 34.5%。OAI 的 DFT 是 256 位 x86 SIMD 写的定点分裂基实现，在 k3 上经 SIMDe 编成标量。同一颗 X100 核上：

| 点数 | OAI DFT 每符号（k3 实测） | 发行版 FFTW 单精度（k3 实测，`FFTW_MEASURE`） |
|---|---|---|
| 2048 | 205.6 µs | 22.5 µs |
| 4096 | 463.2 µs | 57.1 µs |
| 1024 | 未直接测 | 10.2 µs |

## 接口（必须完全一致）

- 源文件：`openair1/PHY/TOOLS/oai_dfts.c`、`tools_defs.h`、`dfts_load.c`（只读参考目录里）。
- 导出两个符号：

```c
void dft_implementation(uint8_t sizeidx, int16_t *input, int16_t *output, unsigned char scale_flag);
void idft_implementation(uint8_t sizeidx, int16_t *input, int16_t *output, unsigned char scale_flag);
```

- `sizeidx` 是 `tools_defs.h` 里的 `dft_size_idx_t` / `idft_size_idx_t`，两个枚举的每一个尺寸都要支持。
- 加载方式：OAI 的加载器按 `--loader.dfts.shlibversion <后缀>` 找 `libdfts<后缀>.so`。新库叫 `libdfts_spacemit.so`，原库不动。请在 `dfts_load.c` 和 `common/utils/load_module_shlib.c` 里核实这个机制确实对 `dfts` 生效，把依据写进 NOTES。

## 要交付的东西（放 `k3port/T2a/`）

1. `dfts_spacemit.c`：内部用 FFTW 单精度（`fftwf_`，板上有 `/usr/include/fftw3.h` 和 `libfftw3f.so`）。
   - `int16` 交织复数与 `float` 之间的转换、缩放、饱和用 RVV 写，另留一份纯 C 的同功能实现，用宏切换（自测要对比这两份，必须逐位相同）。
   - **缩放和舍入语义要从原实现里读出来，不要猜。** 对每个尺寸、正变换和逆变换、`scale_flag` 的每种取值，原实现的输出相对数学上的 DFT 差一个什么系数、怎么舍入、会不会饱和，列成表写进 NOTES，并注明是从哪几行读出来的。注意原实现里有的地方写了 `(void)scale_flag`。
   - 原实现对输入不对齐时会先拷到临时缓冲（见 `dft_implementation` 函数体），新实现对任意对齐的输入输出都要正确，并且允许 `input == output` 吗？从调用点核实后照做。
   - 计划（plan）的创建不是线程安全的，执行是。OAI 会从多个线程调用。用互斥锁保护首次创建，按尺寸缓存；执行用带数组参数的接口（`fftwf_execute_dft`）。临时缓冲用线程局部存储，64 字节对齐。
   - 启动时不要对所有尺寸做 `FFTW_MEASURE`（太慢）。给出你的选择和理由（例如首次用到时再建、`FFTW_ESTIMATE` 或 `FFTW_MEASURE`、是否用 wisdom 文件）。
2. `test_dfts_compare.c`：独立程序，用 `dlopen` 同时加载原来的 `libdfts.so` 和新的 `libdfts_spacemit.so`，对每个尺寸、两个方向：
   - 用固定种子的随机输入，至少三种幅度（小、典型、接近满幅），对比两者输出；
   - 输出逐尺寸的误差统计：最大绝对误差（LSB）、均方误差、相对参考输出的信噪比（dB）；
   - 输出逐尺寸的单次耗时（两者各自的中位数，足够多次重复）；
   - 另外检查新库自己的 RVV 转换与纯 C 转换逐位相同；
   - **不要自己定通过门限**（见 `AGENTS.md`）：浮点实现做不到与定点实现逐位相同。只有“RVV 转换与纯 C 转换逐位相同”这一项是硬判据。
3. `build_and_test.sh`（以后在 k3 上跑）：编 `libdfts_spacemit.so` 到 `/opt/oai/k3_port/T2a/`，编并运行 `test_dfts_compare`（X100 上跑；A100 上也跑一遍，只用来看 A100 上的耗时和正确性），结果落 `/opt/oai/k3_port/T2a/`。
4. `apply_T2a.py`：幂等补丁脚本，往 OAI 的 CMake 里加 `dfts_spacemit` 这个模块目标（仅 riscv64），照 `openair1/PHY/CODING/CMakeLists.txt` 里 `ldpc_spacemit` 的写法（在板上的树里有，离线参考目录里没有；写法是 `if (CMAKE_SYSTEM_PROCESSOR STREQUAL "riscv64") add_library(… MODULE …) … endif()`）。离线不执行。
5. `NOTES.md`：除了通用内容，还要写上板后的步骤：先跑 `build_and_test.sh`，再用 `--loader.dfts.shlibversion _spacemit` 跑回归。

## 要想清楚并写进 NOTES 的

- NR 里除了 2 的幂的 OFDM 尺寸，还有 DFT-s-OFDM 用的 12 的倍数尺寸和 PRACH 用的尺寸；FFTW 对这些尺寸的速度没测过，写“未知”。
- 定点参考实现的中间截断会带来若干 LSB 的噪声，浮点实现更接近数学真值。这意味着“与参考的差”主要是参考自己的量化噪声。上板后判断对错的最终标准是回归的 BLER，不是这个差。
- A100 上 FFTW 很慢（k3 实测 4096 点 188.6 µs，X100 是 57.1 µs），所以这个库是给 X100 用的。

## 不要做的

- 不连板，不编译，不运行。
- 不改 `oai_dfts.c`。
- 不写手写的 RVV FFT（那是 T2b，看 T2a 的结果再定）。

## 最后回复

每个文件的路径和状态；缩放语义表；你不确定的地方（按“会不会影响正确性”排序）。

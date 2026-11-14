# T1（离线部分）给 X100 的向量化构建准备脚本

离线卡。先读 `AGENTS.md`，尤其“离线阶段”一节。背景见 `PORTING_PLAN_261114.md` 2.2 节和 T1。

## 背景

板上的 OAI 是用 `-O2`、不带任何 `-march` 编的（基线 `rv64gc`），除了 `libldpc_spacemit.so` 之外没有向量指令。T1 要回答：只改编译选项，X100 上能快多少、结果还对不对。本卡只把上板后要用的脚本写好，不执行。

已知事实（k3，2026-11-14）：

- 现有构建目录 `/opt/oai/openairinterface5g/cmake_targets/ran_build/build`，Ninja，`CMAKE_BUILD_TYPE` 为空，`CMAKE_C_FLAGS` 为空，编译器 `/usr/bin/cc`（gcc 15.2.0）。
- 某个 PHY 目标文件的实际选项：`-O2 -funroll-loops -ggdb2 -fno-strict-aliasing -fPIC …`，定义里有 `-DCMAKE_BUILD_TYPE="RelWithDebInfo"`。
- 两类核的 ISA 都有 `v`、`zba`、`zbb`、`zbc`、`zbs`、`zvbb`、`zvbc`、`zfh`、`zvfh`。
- `libldpc_spacemit` 这个目标在 `openair1/PHY/CODING/CMakeLists.txt` 里已有自己的 `-march=rv64gcv_zvl256b_zvbb`。
- 回归脚本 `k3port/verify.sh` 里构建目录是写死的变量 `BUILD`。

## 要交付的东西（放 `k3port/T1/`）

1. `configure_vec_build.sh <变体名>`：在板上另开构建目录 `/opt/oai/openairinterface5g/cmake_targets/ran_build/build_<变体名>`，用和现有构建相同的 CMake 选项（从现有目录的 `CMakeCache.txt` 里读出来复用，不要凭记忆写），只追加编译选项。至少支持三个变体：
   - `vec_o2`：`-O2 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc`
   - `vec_o3`：同上换 `-O3`
   - `vec256_o3`：`-O3 -march=rv64gcv_zvl256b_zba_zbb_zbc_zbs_zvbb_zvbc -mrvv-vector-bits=zvl`（固定 256 位；**只允许在 X100 上跑**，脚本和说明里要写明）
   然后 `ninja nr_ulsim nr_dlsim ldpctest ldpc ldpc_orig ldpc_spacemit dfts`。脱离会话运行，日志和完成标记落 `/opt/oai/k3_port/T1/`。**不动现有的 `build` 目录。**
2. 给 `verify.sh` 加一个环境变量 `K3_BUILD`：设了就用它指的构建目录，没设保持现在的默认值；结果目录的 `META.txt` 里写明用的是哪个构建目录。再加一个环境变量 `K3_SKIP_A100=1`：设了就跳过三个 A100 的点，并且判定时点数按 9 个算（给 `vec256_o3` 用）。**只加这两处，不动判定逻辑和门槛。** 改动要在 `NOTES.md` 里列出具体行。
3. `check_simde_rvv.sh`：在板上只读地查发行版的 SIMDe 有没有 RISC-V 向量的原生实现、由哪个宏开启、在上面三个变体的选项下会不会被启用（看 `/usr/include/simde/` 里的头文件和 `simde-arch.h`、`simde-features.h`）。输出落文件。
4. `run_t1.sh`：把上面串起来。对每个变体：配置、编译、`K3_BUILD=… verify.sh T1_<变体> --no-build`，收集每个变体相对基线的对比表，最后汇总一张表。任何一个变体编译失败或 `FAIL`，记录下来继续下一个，不要停。
5. `NOTES.md`。

## 要想清楚并写进 NOTES 的

- 按固定 256 位编出来的二进制在 A100（VLEN 1024）上为什么不能保证正确，`run_t1.sh` 怎么保证它不会被放到 A100 上跑。
- 如果某个源文件开了向量化以后结果不对（BLER 不为 0），上板后怎么二分定位到文件（给出具体做法，例如对单个目标用 `set_source_files_properties` 关掉向量化），不要求现在实现。
- 新构建目录要占多少磁盘、编多久，你只能估计，照实写是估计。

## 不要做的

- 不连板，不执行任何脚本。
- 不改 OAI 源码和 CMake 文件（T1 只改命令行传进去的选项）。
- 不做本卡之外的移植。

## 最后回复

列出每个文件的路径和状态（已写未编译/未运行）、对 `verify.sh` 的具体改动、你不确定的地方。

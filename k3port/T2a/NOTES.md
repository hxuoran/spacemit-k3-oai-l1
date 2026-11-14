# T2a 离线记录

机器：HXTJThinkPad。日期：2026-11-14。试验板 k3 未连接。

本目录五个文件的状态都是：**已写、未编译、未运行**。没有在这台会话机上编译、链接或执行任何 C、脚本或 Python。下文不使用「通过」「已验证」。

上游只读树：`C:\Users\HXGLA\k3-oai-src\openairinterface5g\`（HXTJThinkPad，同步盘之外，提交 dfb296a）。行号都指这棵树。板上的 `oai_dfts.c` 另有 riscv 守卫，本卡不改那份文件，也不改 `k3port/verify.sh`、`k3port/parse_meas.py`。

## 各文件做什么

| 文件 | 状态 |
|---|---|
| `k3port/T2a/dfts_spacemit.c` | 已写、未编译、未运行。FFTW 单精度后端，导出 `dft_implementation` / `idft_implementation`，另导出转换函数和尺寸表供自测。 |
| `k3port/T2a/test_dfts_compare.c` | 已写、未编译、未运行。同时 dlopen 原 `libdfts.so` 和新库。误差只打印。硬失败只来自逐位条件。 |
| `k3port/T2a/build_and_test.sh` | 已写、未运行。只应在 k3 上执行。主机名不是 `k3` 时直接失败。 |
| `k3port/T2a/apply_T2a.py` | 已写、未运行。给板上 OAI 的顶层 `CMakeLists.txt` 加 riscv64 的 `dfts_spacemit` 模块目标，并把本目录的 `dfts_spacemit.c` 拷进 `openair1/PHY/TOOLS/`。 |
| `k3port/T2a/NOTES.md` | 本文件。 |

## 加载器：`--loader.dfts.shlibversion _spacemit`

证据（只读树）：

- `openair1/PHY/TOOLS/dfts_load.c` 第 31–33 行：`load_module_shlib("dfts", …)`，查找 `dft_implementation` 和 `idft_implementation`。
- `common/utils/load_module_shlib.h` 第 63 行：`load_module_shlib(M,F,N,I)` 展开成 `load_module_version_shlib(M, NULL, F, N, I)`。版本实参是 `NULL`，于是走配置。
- 同文件第 45–46 行：配置前缀 `"loader"`，默认路径 `""`。
- `common/utils/load_module_shlib.c` 第 60–63 行：小节名是 `loader.<modname>`，对 dfts 就是 `loader.dfts`。
- 同文件第 53、72–77、91 行：参数名 `shlibversion`，默认 `""`；文件名 `lib<modname><version>.so`。

因此 `--loader.dfts.shlibversion _spacemit` 打开 `libdfts_spacemit.so`。空后缀仍是原来的 `libdfts.so`。原库不动。稀疏检出里没有这条命令行字面量；它是 OAI 配置路径，不是源码里的字符串。

`dlopen` 一个不带斜杠的名字不搜当前目录。顶层 `CMakeLists.txt` 第 320 行把 `CMAKE_BUILD_RPATH` 设成构建目录。新 `.so` 必须出现在 cmake 构建目录里，调制解调或仿真才能找到它。两条路：

1. 在 k3 上跑 `apply_T2a.py`（会改板上的树，离线没跑），然后重新配置 cmake，再编目标 `dfts_spacemit`。`LIBRARY_OUTPUT_DIRECTORY` 是 `${CMAKE_BINARY_DIR}`。
2. 或者把 `build_and_test.sh` 编出的 `/opt/oai/k3_port/T2a/libdfts_spacemit.so` 拷进 `cmake_targets/ran_build/build/`。

回归命令的加载开关：`--loader.dfts.shlibversion _spacemit`。

补丁锚点是顶层 `CMakeLists.txt` 第 1005 行的 `add_dependencies(PHY_COMMON dfts)`，只出现一次。第 789 行的 `add_library(dfts …)` 当时 `PHY_COMMON` 还不存在，所以模块目标插在 1005 行之后。标记 `k3_dfts_spacemit`。已打过则只刷新 `dfts_spacemit.c`，不改 cmake。锚不是恰好一次则退出且不写文件。第一次改 cmake 时备份 `CMakeLists.txt.orig_k3`。不改 `oai_dfts.c`。

## 缩放语义

未归一化定义（符号与 `oai_dfts.c` 第 226 行 `DFT_DIR_FORWARD = -1`、`DFT_DIR_INVERSE = +1` 一致，也与 FFTW 的 `FFTW_FORWARD = -1`、`FFTW_BACKWARD = +1` 一致）：

- 正变换：`X[k] = Σ_n x[n] exp(-2πi nk/N)`
- 逆变换：`x[n] = Σ_k X[k] exp(+2πi nk/N)`

OAI 两个方向都再乘 `1/sqrt(N)`。总述在 `openair1/SIMULATION/TOOLS/batched_fft/batched_fft.h` 第 59–61 行：「always scaled by 1/sqrt(N)」。`test_dft.c` 的 `math_dft`（第 49–73 行）在 `norm != 0` 时除以 `sqrt(len)`；正变换比较在第 209–211 行用 `norm=1`。第 7–23 行的注释写明 `FOREACH_DFTSZ_working` 本应是 `FOREACH_DFTSZ`，实际只留 15 项：12、16、64、128、256、512、768、1024、1536、2048、3072、4096、6144、8192、12288。第 171 行的正变换循环走的是这张短表，不是 73 项。定义了 `RUN_SIMULATION` 时第 173–175 行再只留 4096。逆变换循环第 321 行同样走这张短表：第 326–327 行 `n<128` 跳过，`n>4096` 就 `break`，所以逆变换数值测试是 128、256、512、768、1024、1536、2048、3072、4096。第 337–338 行先 `idft`，再对结果做正变换 `math_dft(..., norm=1)`，并和原始样本比，所以测到的逆变换也是 `1/sqrt(N)`，不是 `1/N`。两个方向共用同一套带 `dir` 参数的内核，缩放因子不随方向改，变的是旋转因子的符号。没进这张短表的尺寸，系数从各级因子、源码注释和上面的总述来。这份 `test_dft.c` 我没有跑。它自己的 EVM 门限不是本卡的门限。

`scale_flag`：`oai_dfts.c` 第 3100–3102 行宏里 `(void)scale_flag;`。第 3128–3161 行的两个导出函数只把它原样传进这个宏。0 到 255 的每个值都一样。本库同样丢掉。

新库的做法（这是浮点输出的量化，不是把 `_mm_mulhrs_epi16` 再做一遍）：FFTW 不归一化，然后把每个 float 乘 `(float)(1.0/sqrt((double)N))`，舍入到最近偶数，饱和到 int16。输入是 `(float)int16`，不再乘 `1/32768`。`test_dft.c` 第 204–206 行喂给 `math_dft` 的就是这些整数样本。int16 的每个值在 float32 里都能精确表示。

### 73 个尺寸，两个方向，全部 scale_flag

`tools_defs.h` 第 595–668 行 `FOREACH_DFTSZ` 与第 670–743 行 `FOREACH_IDFTSZ` 是同一张 73 项的表，顺序相同。下标 0..72。本库 `k_sizes[]` 按这张表抄。抽查点有 `_Static_assert`。中间项靠人工对照，板上日志会打 `idx` 和 `n`。

| idx | N | idx | N | idx | N | idx | N |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 12 | 19 | 288 | 38 | 1080 | 57 | 2916 |
| 1 | 16 | 20 | 300 | 39 | 1152 | 58 | 3000 |
| 2 | 24 | 21 | 324 | 40 | 1200 | 59 | 3072 |
| 3 | 32 | 22 | 360 | 41 | 1296 | 60 | 3240 |
| 4 | 36 | 23 | 384 | 42 | 1440 | 61 | 4096 |
| 5 | 48 | 24 | 432 | 43 | 1500 | 62 | 6144 |
| 6 | 60 | 25 | 480 | 44 | 1536 | 63 | 8192 |
| 7 | 64 | 26 | 512 | 45 | 1620 | 64 | 12288 |
| 8 | 72 | 27 | 540 | 46 | 1728 | 65 | 16384 |
| 9 | 96 | 28 | 576 | 47 | 1800 | 66 | 18432 |
| 10 | 108 | 29 | 600 | 48 | 1920 | 67 | 24576 |
| 11 | 120 | 30 | 648 | 49 | 1944 | 68 | 32768 |
| 12 | 128 | 31 | 720 | 50 | 2048 | 69 | 36864 |
| 13 | 144 | 32 | 768 | 51 | 2160 | 70 | 49152 |
| 14 | 180 | 33 | 864 | 52 | 2304 | 71 | 65536 |
| 15 | 192 | 34 | 900 | 53 | 2400 | 72 | 98304 |
| 16 | 216 | 35 | 960 | 54 | 2592 | | |
| 17 | 240 | 36 | 972 | 55 | 2700 | | |
| 18 | 256 | 37 | 1024 | 56 | 2880 | | |

这 73 个 N，正变换和逆变换，`scale_flag` 取 0..255 的任意值：系数都是 `1/sqrt(N)`。

### 各级怎么乘出 1/sqrt(N)

分发在 `oai_dfts.c` 第 3099–3118 行：12、16、24、32、64、128 走专用函数，其余进 `dft_mixed_radix_c16_scaled`。第 3092–3096 行：2 的幂且 N≥256 走分裂基，否则进第 3014 行的跨步分发。跨步分发在第 3021–3067 行先处理 4、8、12、16、20、24、32、64、128，然后第 3069 行先试除以 5，第 3074 行再试除以 3。

- DFT-4 / `dft4x4`：第 1521、1687–1690 行 `_mm_srai_epi16(..., 1)`，向 −∞ 截断，相当于 /2 = `1/sqrt(4)`。随后是饱和加/减。
- DFT-16：两级 `dft4x4`，/4 = `1/sqrt(16)`。`dft16` 第 1784 行调一次，`combine16`（第 1728 行）在第 1764 行再调一次。旋转因子是满幅度（第 1656 行一带 `Q15_ONE`），不再额外缩放。
- DFT-8：`dft8x4` 第 2091–2107 行。先是 `dft4x4` 的 /2，偶支和奇支再乘 `Q15_INV_SQRT2`。注释第 2100–2104 行。合计 `1/sqrt(8)`。
- DFT-32：第 2189 行起，`dft4x4`（/2）再经 `combine32` 第 2176 行的 `dft8x4`（`1/sqrt(8)`）。合计 `1/sqrt(32)`。
- DFT-12：第 1876–1882 行注释写明，`dft4x4` 已经 /2，A 再乘 `1/sqrt(3)`，`/2 * /sqrt(3) = 1/sqrt(12)`。
- DFT-24：第 2385 行先 `dft8x4`（`1/sqrt(8)`）。第 2314 行 A 乘 `Q15_INV_SQRT3`。第 2238 行起以及第 2316–2318 行，旋转因子已经含 `/sqrt(3)`。合计 `1/sqrt(24)`。这里的 1/2 用第 2335 行 `q15_mul` 乘 `Q15_HALF`，是基 3 公式里的系数，不是再除一次 2。
- DFT-20：第 2553 行起，子变换是 `dft4x4`（/2）。第 2507 行旋转因子已乘 `1/sqrt(5)`，第 2523 行一带 A 也乘。合计 `1/sqrt(20)`。导出表里没有 20；它只在跨步分发里，给因子落到 20 的路径用。
- 基 3（一般尺寸）：第 557 行 `scale3 = 1/sqrt(3)`，第 2732–2742 行注释写最终再乘 `1/sqrt(3)`，子变换已经归一。第 2747 行 `_mm_srai_epi16(S, 1)` 是公式里的 1/2（向 −∞ 截断），不是把整个变换再除 2。第 2752 行注释：B、C 的旋转因子里已经有 `1/sqrt(3)`。
- 基 5：第 617 行 `scale5 = 1/sqrt(5)`。第 2871–2874 行：B、C、D、E 已含 `1/sqrt(5)`，A 再乘 `Q15_INV_SQRT5`。
- DFT-64：第一级 8×8 不归一（第 1015–1016 行奇支上的 `1/sqrt(2)` 是 W8^1，模为 1）。然后第 1045 行 H0 算术右移 3 位（向 −∞ 的 /8）；H1–H7 乘的表在第 470–472、487–489 行，N==64 时是 `q15_from_float(W)/8`。直流点另做舍入除以 8：第 945–954 行，正数 +4、负数 +3，再算术右移 3。第二级 8×8 仍不归一。两级长度 8 的不归一 DFT 合成后再 /8，等于不归一的 64 点除以 8，即 `1/sqrt(64)`。
- DFT-128：第 1110–1111 行和支乘 `Q15_INV_SQRT2`；差支旋转因子走 pack8 的 N==128 分支（第 472 行，`/sqrt(2)`）。然后两路 DFT-64。合计 `1/sqrt(128)`。
- 分裂基，N≥256 的 2 的幂：子变换已是 `1/sqrt(N/2)` 量级。第 1262 行一带偶支乘 `Q15_INV_SQRT2`（`mulhrs`）。第 812–816 行奇支旋转因子存成 `lrintf(32767*cos)/2`（`lrintf` 对 .5 向偶数，随后的 C 除法向 0 截断）。这就是 `E/sqrt(2) + W*O/2`，保持 `1/sqrt(N)`。递归底是 64 和 128。
- pack8 里 `N%4==0 && N!=128` 的 `/2` 分支（第 471、488 行）对唯一调用者 `twiddle_table_64_128_create` 是死的：那个函数的 N 只是 64 或 128。

第 35 行 `Q15_ONE` 是 32767，不是 32768。乘「1」会少 1/32768。这是量化，不是另一个系数。

基 3 / 基 5 在 `N/3` 或 `N/5` 不是 4 的倍数时，第 2774–2776 行和第 2917–2919 行打日志后直接返回，不写输出。对照 `tools_defs.h` 的 73 项：非 2 的幂都是 12 的倍数，所以走基 3 时 `N/3` 能被 4 整除；能被 5 整除的也能被 60 整除，`N/5` 能被 12 整除。2 的幂且 N≥256 在第 3092 行就进分裂基，不会落到这两条提前返回。这是对照清单得出的，没有跑程序。

## 舍入和饱和（原实现，逐级，不是最后一次量化）

- 第 178–181、221–223 行 `_mm_mulhrs_epi16`：`((a*b)+0x4000)>>15`，结果 0x8000 饱和成 0x7FFF。
- 第 114–124 行 `c16_mul_q15_simd256`：加 `1<<14`，算术右移 15，再 `packs` 饱和到 int16。
- DFT-4 / `dft4x4` / 一般基 3 的 1/2：截断的 `srai`，向 −∞，不是舍入到最近。
- 第 162–164 行 `q15_from_float`：`sat_i16(lrintf(32767*x))`，.5 向偶数，再饱和。分裂基和 N=64 的 pack 在这之后还有整数除法（向 0）。
- 第 83–92 行 `sat_i16` 夹到 `[INT16_MIN, INT16_MAX]`。蝶形用饱和加/减。
- `openair1/PHY/TOOLS/tests/test_dft_saturation.c` 第 1–14 行：中间饱和和回绕会移动峰值频点，`nr_est_delay()` 的时延估计会变。数学上的峰值留在 0 号频点；回绕的变换会把它移走。

浮点路径不饱和中间结果，最后只做一次舍入到最近偶数并饱和。接近满幅时，和参考的差可以多于几个 LSB，峰值频点在理论上也可能不同。任务要求这件事交给板上的 BLER，不在这里定误差门限，也不去模仿中间饱和。

## 对齐和原地

原实现：DFT 输出在 `size % 3 != 0` 时要 32 字节对齐（掩码 0x1F），否则 16 字节（掩码 0xF）。IDFT 输出总是 32 字节。输入不对齐时，第 3134–3140 行和第 3152–3158 行拷到 64 字节对齐的临时缓冲再释放。新库对任意对齐的输入和输出都直接算，不对齐就不 `AssertFatal`。

调用点没有把同一指针同时当输入和输出。`PHY_ofdm_mod.c` 第 50–61 行注释里的 “ifft inplace” 指的是：输出帧已经 32 字节对齐时，IFFT 直接写入输出帧，否则经临时缓冲；两个指针不是同一块。`nr_idft`、`nr_dft`、LTE 的 ulsch 用的也是分开的缓冲。

原内核在「输入已经对齐，且输入指针等于输出指针」时是否安全：未确定。分裂基先装进工作缓冲再写输出，看起来可以；基 3/5 的跨步存储可能改掉还没读完的源。没有逐个内核证完。

新库先把全部 int16 转成 float，再做 FFT，最后才写 int16。所以 `input==output` 和部分重叠都按这个顺序是安全的。自测把本库的原地结果和本库的非原地结果比逐位，不拿原地结果去比参考库。

## 计划

懒创建，每个尺寸各一份正向、一份反向，`FFTW_ESTIMATE`，原地计划。互斥锁只包住计划函数。执行用 `fftwf_execute_dft`，不拿这把锁。第一次建计划之前调用一次 `fftwf_make_planner_thread_safe()`（FFTW 3.3.6 起）。不读、不写 wisdom。启动时不对 73 个尺寸做 `FFTW_MEASURE`：最大 98304，`MEASURE` 会在实时线程里持有计划锁卡住。

任务卡里的 22.5 µs / 57.1 µs 是 `FFTW_MEASURE` 的数。`ESTIMATE` 可能更慢。这是性能风险，不是系数错误。非 2 的幂（12 的倍数，含 DFT-s-OFDM）和 PRACH 尺寸的 FFTW 速度：未知。

A100 上的 FFTW 比 X100 慢（k3 上测过：4096 点 A100 188.6 µs，X100 57.1 µs）。这个库是给 X100 用的。脚本仍会在 A100 上跑一遍计时和硬判据。

每个线程一块 TLS，`posix_memalign` 64 字节，`2*98304` 个 float，大约 786 KB，进程结束前不释放。计划用的 dummy 也是 64 字节对齐，和 TLS 的对齐一致，满足 FFTW 对 execute 对齐的要求。

## 转换

`DFTS_SPACEMIT_SCALAR` 默认 0，DFT 主体走 RVV。两套转换都编译、都导出。

- int16→float32：`vsetvl e16m2`，加宽到 i32m4，再转 f32m4。int16 在 float32 里精确。
- float32→int16：把 frm CSR（0x002）读出来，设成 0（最近偶数），`vfmul` 乘缩放，`vfcvt.x.f` 到 i32，`vnclip` 右移 0 位饱和到 int16，再把 frm 写回去。右移 0 位时没有被移出的位，vxrm 不改变数值。
- 指针不是元素对齐（int16 奇数地址，或 float 不是 4 字节对齐）时，整次调用改走纯 C。纯 C 在做 `x * scale` 之前把 frm 设成 0，做完再恢复，使这次乘法和 RVV 的 `vfmul` 都是最近偶数。后面的量化按位实现，不再读 frm。NaN 变成 32767，用来对齐 RISC-V `fcvt` 的整数 NaN 再窄化。±Inf 饱和。次正规和绝对值小于 0.5 变成 0。恰好 0.5 变成 0。指数 ≥15（绝对值 ≥32768）饱和；正数到 32767，−32768 正好能放下。
- 这条逐位约定是按位推的，包括 0.5、1.5、2.5、3.5、−1.5、−2.5、−3.5、32767.5、−32767.5、−32768.5。没有在机器上跑过。自测若不一致就硬失败，不会悄悄当成功。

VLEN 不写死。`vsetvl` 按剩余长度取 vl，同一份二进制给 VLEN 256 和 1024。LMUL 用到 4，没有用到 8。

## 自测判什么

硬判据（失败则进程退出码 1，脚本最后一行 `SELFTEST T2a FAIL`）：

- RVV 与纯 C 转换逐位相同。int16→float 覆盖全部 65536 个 int16。float→int16 覆盖整数和半整数网格 −40000..40000、若干特殊值（±0、±0.5、±1.5、±2.5、32767.5、±32768、次正规、±1e20、±Inf、NaN）和 4096 个随机位型。缩放取 1、0.5、`1/sqrt(2048)`、−0.125。长度含 0、1、3、7、8、15、16、17、31、32、33、63、64、65、127、128、255、256、257、1000、1023、1024、4095、4096。字节偏移 1、2、3、7。长度 0 用 0x5a 哨兵，按字节看，不写。
- 本库 `scale_flag` 0、1、255 逐位相同。参考库 0 和 1 逐位相同。参考库这两档若不同，说明「`(void)scale_flag`」读错了，测试失败。
- 本库原地与非原地逐位相同。输入或输出偏 1、2、7 字节，与对齐结果逐位相同。对齐输出末尾 32 字节哨兵 0xA5，不得写过 N。

只打印、不设门限：每个尺寸、每个方向、三档幅度（小：均匀 [−16,16]；典型：[−4096,4096]；满幅：xorshift 的低 16 位）。打印 `max_abs`（LSB）、`mse`（对 2N 个实分量的误差平方均值）、`snr_db`。误差能量为 0 打 `inf`；参考能量为 0 且误差非 0 打 `-inf`。种子 `0x261114`。

计时：`CLOCK_MONOTONIC`，预热 3 次（第一次预热会建计划，中位数丢掉这个尖峰），重复次数在 N≤1024 时 51、≤4096 时 21、≤16384 时 11、更大时 7。中位数覆盖整次 `dft_implementation`，含转换。

`SELFTEST T2a PASS` 只表示这些硬判据成立、并且 X100 与 A100 两次进程退出码都是 0。它不表示浮点对定点的误差可以接受。误差门限由编排会话看 `x100_compare.txt` / `a100_compare.txt` 再定。最终对错是回归 BLER。

日志第一行是机器、内核、时间、命令行。脚本在主机名不是 `k3` 时不会编译。

## 参考库怎么被 dlopen 打开

`libdfts.so` 是 MODULE，只链 `m`（顶层 `CMakeLists.txt` 第 789–791 行）。未定义符号从加载它的进程解析。默认 `T_TRACER ON`（第 393 行）、`ENABLE_LTTNG OFF`（第 394 行）。测试里放了 `exit_function`、`g_log`、`logRecord_mt`、`logRecord_lttng`、`T_stdout`、`T_cache`、`T_freelist_head`、`T_active`，并用 `-rdynamic` 导出。`T_stdout=0`。成功路径的构造函数不调用 `LOG_E`。若错误路径真的进了 `LOG_E`，`T()` 会在空的 `T_cache` 上出错。那时测试会崩，dlerror 或日志里的符号名就是缺的那个。官方 `dft_test` 另链 `minimal_lib`，我们没有链它。

## 板上先做什么

1. 把本目录放到 k3，执行 `bash build_and_test.sh`。不要在 HXTJThinkPad 上跑。
2. 读 `/opt/oai/k3_port/T2a/x100_compare.txt` 和 `a100_compare.txt`。最后一行 `SELFTEST T2a PASS` 只代表硬判据。误差列交给编排会话。
3. 回归：跑 `apply_T2a.py` 后重新 cmake 再编 `dfts_spacemit`，或把编好的 `.so` 拷进构建目录，然后带 `--loader.dfts.shlibversion _spacemit`。BLER 才是这一步的判据。

编译选项：`-O2 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc -ffp-contract=off`。`-ffp-contract=off` 是为了让纯 C 的缩放乘法保持单独的 fmul，和 RVV 的 `vfmul` 同一条舍入。X100 用 `taskset -c 4-7` 且 `SPACEMIT_NO_HMP=1`。A100 用 `python3 /opt/oai/k3_tests/a100_exec.py 8-11`，并且不带 `SPACEMIT_NO_HMP`。

用到的内部函数名：`__riscv_vsetvl_e16m2`、`__riscv_vle16_v_i16m2`、`__riscv_vwcvt_x_x_v_i32m4`、`__riscv_vfcvt_f_x_v_f32m4`、`__riscv_vse32_v_f32m4`、`__riscv_vsetvl_e32m4`、`__riscv_vle32_v_f32m4`、`__riscv_vfmul_vf_f32m4`、`__riscv_vfcvt_x_f_v_i32m4`、`__riscv_vnclip_wx_i16m2`、`__riscv_vse16_v_i16m2`。若板上 GCC 的声明不同，编译失败，不会悄悄链上一个错的函数。`fftwf_make_planner_thread_safe` 若链接失败，说明这块 FFTW 早于 3.3.6。

## 不确定的地方（按对正确性的影响）

1. 不复现逐级截断和中间饱和。接近满幅时，与参考的差可以多于几个 LSB，`nr_est_delay` 用的峰值频点在理论上可能不同。这是最大的正确性风险。板上 BLER 来判。这里不定门限。
2. 73 项尺寸表的中间项是照 `tools_defs.h` 抄的。抽查点有编译期断言，中间项没有。抄错则该 `sizeidx` 用了错误的 N，误差统计没有意义（缓冲长度也按这张表）。板上日志打 `idx` 和 `n`，对照枚举看。
3. `test_dft.c` 第 7–23 行把数值用例收成 15 个尺寸，不是 73 个。24、32、36 以及多数 12 的倍数没有进这张短表。它们的 `1/sqrt(N)` 是各级因子和注释乘出来的。24 和 20 读了组合函数；子变换的缩放从 `dft4` / `dft8x4` 的结构推，没有把每个专用尺寸的每一级乘积再算一遍小数。这份测试我也没有跑。
4. 纯 C 与 RVV 的 float→int16 逐位相同是按位推的（最近偶数、NaN→32767、`vnclip` 右移 0）。没有跑。自测硬失败能挡住不一致，但要等板上编译运行。内部函数名若和板上 GCC 不一致，编译失败。
5. `dlopen libdfts.so` 仍可能缺符号，若板上的 `T_TRACER` / `LTTNG` / SIMDe 和这棵只读树不同。缺的名字会出现在 dlerror 里。这挡住对比测试，不改变新库的数学。错误路径上的 `LOG_E` 可能因空的 `T_cache` 崩溃。
6. 一个线程在为新尺寸建计划时，另一个线程可以正在执行已有计划。`fftwf_make_planner_thread_safe()` 按 FFTW 文档应在进程里任何 FFTW 调用之前。我们在自己的第一次 `fftwf_plan_dft_1d` 之前调。若 OAI 别的代码已经用过 `fftwf_`，这一下就晚了。没有实测。
7. 原内核在输入已对齐且 `input==output` 时是否安全：未确定。本库允许。现有调用点不用原地。
8. `ESTIMATE` 可能慢于任务卡里的 `MEASURE` 数字（2048 点 22.5 µs、4096 点 57.1 µs）。这是性能，不是系数。若板上比计划里的 35/80 µs 目标慢，以后可以只给热点的 2 的幂加离线 wisdom。这次不加 `MEASURE`。
9. 非 2 的幂和 PRACH 尺寸的 FFTW 速度：未知。
10. NaN→32767 没有跑。有限 int16 的 DFT 不应产生 NaN。影响低。
11. 转换窗口里 frm 是每 hart 的。信号处理函数若在这个窗口里跑，会看到最近偶数。影响可忽略。
12. `fftwf_complex` 按 FFTW 的接口是交织的 `float[2]`，TLS 的 float 缓冲按这个布局转换。没有对着板上的 `fftw3.h` 编译过。

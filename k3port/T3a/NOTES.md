# T3a 离线记录（HXTJThinkPad，2026-11-14）

状态：下面每个文件都是**已写、未编译、未运行**。这台会话机没有连 k3，没有 ssh，没有 scp，没有在本机编译或运行 C / Python。下面没有“通过”“已验证”“逐位相同已确认”。

只读参考是 `C:\Users\HXGLA\k3-oai-src\openairinterface5g\`（HXTJThinkPad，同步盘之外，上游 `dfb296a`）。没有改它。没有改 `k3port/verify.sh`、`k3port/parse_meas.py`。

## 做了什么

三个函数按 k3 上实际编进去的那条 SIMD 路径写成可变向量长度的 RVV。同一份源用 `__riscv_vsetvl_*`，不写死 VLEN 256 或 1024。

k3 不是 x86，也不是 aarch64，所以 `USE_128BIT` 没有定义：

- `nr_channel_compensation` 走 AVX2 源，经 SIMDe 降成标量。循环是 `buffer_length >> 3`，8 个复数一组，余数不写。
- `rotate_cpx_vector` 的 AVX2/AVX512 包在 `__x86_64__ || __i386__` 里，k3 上走 SSE 128 位（4 个复数一组）再加 `c16mulShiftSat` 标量尾。`mult_cpx_vector` 只有 4 个一组，没有尾。
- `nr_16qam_llr` 先按 8 个 RE 走 AVX，再按 4 个走 SSE，最后 0..3 个走 `saturating_sub`。AVX 和 SSE 的算术相同，RVV 把 `nb_re & ~3` 合成一段，尾部仍用标量。

原实现保留。补丁用 `K3_RVV_FRONTEND && __riscv_v` 选择新函数，`#else` 是原实现。本卡不改 cmake。k3 的 gcc 默认已经定义 `__riscv_v`；没有定义 `K3_RVV_FRONTEND` 时，补丁打进去也不生效。

## 文件

| 路径（相对 `k3port/T3a/`，机器 HXTJThinkPad） | 状态 |
|---|---|
| `k3_q15_rvv.h` | 已写、未编译、未运行 |
| `nr_channel_compensation_rvv.h` | 已写、未编译、未运行 |
| `nr_16qam_llr_rvv.h` | 已写、未编译、未运行 |
| `apply_nr_rotation_symbol_fftshifted_RX_rvv.h` | 已写、未编译、未运行 |
| `test_nr_channel_compensation.c` | 已写、未编译、未运行 |
| `test_nr_16qam_llr.c` | 已写、未编译、未运行 |
| `test_apply_nr_rotation_symbol_fftshifted_RX.c` | 已写、未编译、未运行 |
| `t3a_test_util.h` | 已写、未编译、未运行 |
| `t3a_oai_stubs.c` | 已写、未编译、未运行 |
| `ref_slot_fep.c` | 已写、未编译、未运行 |
| `build_and_test.sh` | 已写、未运行 |
| `apply_T3a.py` | 已写、未执行 |
| `NOTES.md` | 本文件 |

## 谁调用、多长、要不要上 A100

数字来自只读树里的源码，不是这次实测。perf 占比来自 k3、2026-11-14、`nr_ulsim` 40 MHz、X100：信道补偿 5.05%，旋转 3.06%，16QAM LLR 0.87%。

**`nr_channel_compensation`**

- 上行：`openair1/PHY/NR_TRANSPORT/nr_ulsch_demodulation.c` 的 `inner_rx`（约 222 行），每个符号调用一次。所有接收天线和层都在这一次里面做 MRC，不按天线再拆。
- `buffer_length = ceil_mod(rb_size * 12, 16)`。40 MHz、106 PRB：106×12 = 1272，向上取到 16 的倍数是 **1280**。这 8 个填充 RE 在缓冲里，而且 1280 能被 8 整除，**会被算进去**。有效 RE 数是另一件事（`ul_valid_re_per_slot`）。
- 单层时 `rho` 传 NULL；多于一层才传。第 0 根天线是直接存，后面的天线才累加。调用前虽然把该符号的 `rxdataF_comp` 清零，第 0 根天线并不依赖这个零。
- 下行：`openair1/PHY/NR_UE_TRANSPORT/nr_dlsch_demodulation.c` 约 921 行。`symbol` 参数传 0，因为指针已经加过符号偏移。`pdsch_buf_size_max` 是行距，不是写入长度。
- 幅度用的是**原始信道**的 `re*re+im*im`，不乘 CPE。CPE 那一次复数乘的移位固定是 15，补偿、幅度、rho 用 `output_shift`。

**`apply_nr_rotation_symbol_fftshifted_RX`**

- `slot_fep_nr.c` 里的 `nr_symbol_fep`（每个接收天线一次）和 `nr_ofdm_demod_and_rx_rotation`（每个天线、每个用到的符号一次）。
- 还有 `openair1/PHY/NR_UE_TRANSPORT/nr_initial_sync.c` 约 190 行，每个天线、每个 SSB 符号一次，长度是 `N_RB_DL * 12`。
- 长度是 `nb_rb * 12`。106 PRB 是 **1272**，总能被 12 整除，也就总能被 4 整除。函数内部不按天线拆，调用方自己循环天线。
- 所以这个公开入口上，rotate 的标量尾和 mult 丢掉的 `N%4` 都不会跑到。两个核仍然按原分割写了，自测用不是 4 的倍数的长度直接比核。

**`nr_16qam_llr`**

- 上行经同文件的 `nr_compute_llr`，由 `inner_rx` 在不是 2 层 ML/MMSE 那条分支时调用。长度是 `ul_valid_re_per_slot[symbol]`，不是 `buffer_length`。MRC 已经做完，这里按层各调一次，不按天线拆。
- 一整格数据符号、106 PRB：1272，能被 8 整除，只走 AVX 段。
- DMRS type 1、1 个 CDM 组时，1272 − 106×6 = 636，636 % 8 = 4：AVX 632 个再加一组 SSE，没有标量尾。

**A100**

每次调用的数组大约是 1280 个 `c16_t`（约 5 KB 一路），VLEN 256 上也就几十次向量迭代，VLEN 1024 更少。工作量小，访存比重大。计划 2.4 节写过：没移植的代码在 A100 上更慢，已经用 RVV 的 LDPC 也因为访存更慢。这三个核在有板上计时之前不建议挪到 A100 做生产。自测仍然 X100（cpu 4–7，`SPACEMIT_NO_HMP=1`）和 A100（`a100_exec.py 8-11`）都跑。打印的是 9 组、每组 20 次调用的中位数，**不是通过门限**。

## 旋转表

两趟不要并。

1. 符号旋转，`nr_modulation.c` 的 `perform_symbol_rotation`：**每个符号一个复数**。`floor(cos * 32767)` 和 `floor(sin(-poff) * 32767)`。RX 入口再把虚部取负，也就是乘共轭。这一趟是标量广播。
2. 时移，`init_timeshift_rotation`：**每个 FFT 点一个复数**，`round(exp * 32767)`，然后 `fftshift_inplace`，所以缓冲开头的 `nbins` 个是连续的载波旋转。这一趟是逐点乘，不是常数。

中间结果会饱和，并成一趟会改掉第二趟的输入。第一趟在 SSE 里取负的是**标量的虚部**；第二趟 `oai_mm_cpx_mult` 取负的是 **x1（数据）的虚部**。两边只在被取负的那个数是 -32768 时才不一样，因为 `PSIGNW` / `(int16_t)-(int16_t)-32768` 仍是 -32768。

## 同文件里另外几个 LLR

本卡只做 16QAM。

- `nr_qpsk_llr`：标量 `y >> 4`，每个 RE 两个 LLR，没有幅度。不是这一套。
- `nr_64qam_llr`：同一条 protected_abs + 饱和减。第二级幅度是**第一级减法结果**再做 protected_abs，而饱和减可以得出 -32768，所以这一步不能省。每个 RE 6 个 int16。RVV 的 seg6 要求 `LMUL*6 ≤ 8`，只能用 m1 或 mf2。分段仍是 8 / 4 / 标量，标量尾用 `saturating_sub`（夹到 ±32767，不是 ±32768）。
- `nr_256qam_llr`：四级，每个 RE 8 个 int16。AVX 那串 unpack / permute 的注释把结果排成每个 RE 的 A、B、C、D 顺序。seg8 只有 LMUL m1 放得下。分段相同。
- 两层 ML 的 LLR 是另一套算法，不是把单层循环加长。

## 尾部写到哪里

- 信道补偿：只写 `buffer_length & ~7`。调用方用 `ceil_mod(..., 16)` 把长度补到 16 的倍数，106 PRB 时补进缓冲里的 8 个零 RE 会被算。不是 8 的倍数时，余数保持原样；自测用哨兵比这块。默认不往逻辑长度外面写。
- 16QAM LLR：每个 RE 恰好 4 个 int16，含标量尾，不多写。
- `mult_cpx_vector`：只写 `N & ~3`。
- `rotate_cpx_vector`：向量段写 `N & ~3`，标量尾写完剩下的。
- 公开的旋转函数：`N = nb_rb*12`，两趟都写满 `N`。

`nb_rx_ant < 1` 且层数 ≥ 1 时，原函数会去取天线 0。RVV 版直接返回，不读。合法调用的天线数 ≥ 1。自测不传 0。

## 自测怎么编

参照编译单元是 `-O2`、不加 `-march`，和 `nr_ulsim` 主构建用同一条编译器默认架构（k3 上这份默认值带 `V`）。不要改成 `-march=rv64gc`。RVV 编译单元是 `-O2 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc`，**不**定义 `K3_RVV_FRONTEND`，直接调用 `*_rvv`。这样即使树上已经打过补丁，参照侧仍进 `#else`。

`nr_channel_compensation.c` 和 `nr_compute_llr.c` 各自成编译单元。`slot_fep_nr.c` 用 `#include` 加桩：`defs_gNB.h` 会拖进 openair2/nfapi，所以先定义那几个头的 include guard。桩结构只为了让同文件里其余函数能通过类型检查，**只有** `apply_nr_rotation_symbol_fftshifted_RX` 会被调用。桩的布局不必和真的 `NR_DL_FRAME_PARMS` 一样。`rotate_cpx_vector` / `mult_cpx_vector` 是 `tools_defs.h` 里的 `static inline`，由 `ref_slot_fep.c` 导出 `k3_ref_rotate_cpx` / `k3_ref_mult_cpx`。

不对齐：RVV 用相对 64 字节对齐缓冲偏 4 字节或 2 字节的指针；参照用同一批样本的 64 字节对齐副本。原函数会按 `simde__m256i` / `simde__m128i` 解引用，不对齐指针不交给它。指针前面 8 个字节和逻辑尾部的 `0x5A` 用来看有没有多写。多读没有单独的陷阱。偏 1 字节不是合法的 int16 指针，不测。

链接加 `-ffunction-sections -Wl,--gc-sections`。`t3a_oai_stubs.c` 给那些编进来但不会被调用的函数准备 `exit_function`、`g_log`、`logRecord_mt`、`dft` 等符号。被测的三个函数不调用它们。

## x86 指令 → RVV

LMUL：复数乘用 e16m2（`vlseg2` 的 EMUL = 4，加宽到 e32m4）。16QAM 的 `vlseg`/`vsseg` 四路用 e16m1（EMUL = 4）。不用 e16m2 做四路，避免 EMUL = 8 把寄存器吃满。VLEN 256 时 e16m2 一组 32 个复数，VLEN 1024 时 128 个。循环是 `vsetvl(剩下的个数)`，最后一组可以短，存储只写 `vl` 个，不用整寄存器存储。

AVX2 的 `packs` / `unpack` 按 128 位路走。信道补偿和 16QAM LLR 里，这些换路最后都回到自然顺序 `[re0, im0, …]` 或每个 RE 的 `y.r, y.i, mag.r-|y.r|, mag.i-|y.i|`。RVV 按这个顺序逐点做，不再模拟 128 位路。

| x86 | 语义 | RVV |
|---|---|---|
| `PMADDWD` `_mm*_madd_epi16` | 相邻两个 int16 乘积相加，低 32 位回绕。唯一会绕出 int32 的是两侧都是 `(-32768)*(-32768)`，和为 `0x80000000` | `vwmul` + `vadd`。不写成 C 的有符号加 |
| `VPSRAD` / `PSRA` `_mm*_srai_epi32`、`_mm_sra_epi32` | 算术右移。计数 > 31 时结果是符号位（0 或 -1），不是把计数掩成 5 位 | 计数 > 31 先收成 31，再 `vsra`。直接把 32 交给 `vsra` 会变成移 0 位 |
| `PACKSSDW` `_mm*_packs_epi32` | 把已经移过的 int32 饱和到 int16 | `vsra` 之后 `vnclip` 移 0 位。移 0 位没有舍入，`vxrm` 不影响 |
| `PMULHRSW` `_mm*_mulhrs_epi16` | `(int32)a*b + 0x4000`，算术右移 15，截断成 int16。`(-32768)*(-32768)` 得到 32768，截成 **-32768**，不是饱和成 32767 | `vwmul` + `vadd 0x4000` + `vnsra` 15。不用 `vnclip` |
| `PSIGNW` `_mm*_sign_epi16` | 正保留，负取负，零变零。-32768 取负仍是 -32768 | `vneg`（回绕） |
| `PADDW` `_mm*_add_epi16` | int16 回绕加。rxComp 和幅度的天线累加 | `vadd` |
| `PADDSW` `_mm*_adds_epi16` | int16 饱和加。rho 的天线累加 | `vsadd` |
| `PSUBSW` `_mm*_subs_epi16` | int16 饱和减。LLR 的 `mag - \|y\|` | `vssub` |
| `PABSW` 配 `protected_abs*` | 先饱和减 1、饱和加 1，把 -32768 收成 -32767，再取绝对值。结果是 32767，不是 -32768 | `vssub 1`、`vsadd 1`，然后 `vmax(t, vneg(t))`。不能对原始 -32768 做 `vmax(x, vneg(x))` |
| 标量 `saturating_sub` | `a - abs(b)`，再夹到 **[-32767, 32767]**。`abs((int)-32768)` 是 32768 | 尾部照这个式子写。`abs(-32768)` 和夹紧范围都和 SIMD 不同，所以不能并进向量段 |
| `c16mulShiftSat` | `(ar*br - ai*bi) >> shift` 再饱和到 int16，饱和结果可以是 -32768。和 SSE 体在 `alpha.i == -32768` 时不一致 | 只用于 rotate 的 `N%4` 尾，表达式照抄 |

复数乘（`oai_mm*_cpx_mult`，取负在 z1 的虚部）：

- re = sat(sra(wrap(z1.r*z2.r + neg(z1.i)*z2.i)))
- im = sat(sra(wrap(z1.i*z2.r + z1.r*z2.i)))

rotate 的 SSE 体是 z1 = 标量 alpha、z2 = 数据。mult 是 z1 = x1、z2 = x2。

共轭乘（`oai_mm*_cpx_mult_conj`）：

- re = sat(sra(wrap(z1.r*z2.r + z1.i*z2.i)))
- im = sat(sra(wrap(neg(z1.i)*z2.r + z1.r*z2.i)))

幅度是 `smadd(ch, ch)`，也就是 `re*re + im*im`，不是先共轭。`packs(mag, mag)` 再 `unpacklo` 之后，每个复数的实部和虚部都是这个幅度。

QAM 系数照 `impl_defs_top.h`（dfb296a）写死：16QAM n1 = 20724；64QAM n1 = 20225、n2 = 10112；256QAM n1 = 20106、n2 = 10053、n3 = 5026。只有阶数正好是 4/6/8 才装进寄存器，但写入看的是 `>2` / `>4` / `>6`。阶数 3、5、7、9 仍会把对应幅度写成 `mulhrs(mag, 0) = 0`。

## 不确定的地方

按会不会影响逐位相同排。前几条会，而且自测里有对应的输入；板上跑之前不知道参照侧的 SIMDe 是不是按这个语义编出来的。

1. **会，极端值。** `PMADDWD` 的回绕。x86 指令回绕；SIMDe 的可移植写法是 C 的有符号加，和为 `0x80000000` 时是未定义行为。GCC `-O2` 通常编成回绕的 `addw`。RVV 用 `vadd`，按指令回绕。自测有全 -32768、CPE 也是 -32768 的用例。若板上参照侧没有回绕，这条会报 `MISMATCH`，要改的是对 SIMDe 的理解，不是把 RVV 改成不回绕。
2. **会，如果把尾部并进向量。** 16QAM 的标量尾和 SIMD 在 -32768 上不同：标量 `abs` 得到 32768，并且夹到 ±32767；SIMD 的 protected_abs 得到 32767，饱和减可以得出 -32768。RVV 按 `nb_re & ~3` 切开。自测有长度 1、3、5、7、9 和全 -32768。
3. **会，但只在 rotate 的 `N % 4 != 0` 且 `alpha.i == -32768`。** 标量尾是普通的 `ar*br - ai*bi`；SSE 体取负 `alpha.i`，-32768 取负后仍是 -32768。公开函数的长度是 12 的倍数，碰不到。核的自测会碰到。
4. **会，如果取负取错了操作数。** rotate 取负标量虚部，mult 取负数据虚部。只在被取负的数是 -32768 时分得开。自测两边都有这个值。
5. **会，只在移位 ≥ 32。** 这里按 SIMDe 常见的可移植路径写：计数 > 31 做符号填充，再交给 `vsra`。RVV 自己只看低 5 位，计数 32 若不先收成 31 就会变成移 0 位。若板上这份 SIMDe 把计数掩成 5 位，`shift = 32` 的用例会失败。生产路径的 `output_shift` 远小于 32，公开旋转传的是 15。这和分段编码器里 MMX `_mm_srli_pi32(x, 32)` 不是同一条指令。
6. **合法调用不影响。** 信道补偿不写 `length % 8`。`nb_rx_ant < 1` 时 RVV 直接返回，原函数会读天线 0。自测的天线数 ≥ 1。
7. **测法的限度，不是另一套算法。** 不对齐的原函数没有被调用。多写能被前缀和尾部哨兵看到，多读看不到。
8. **公开函数用不到。** `c16mulShiftSat` 在 `shift ≥ 32` 时原式的 `>>` 是未定义行为。自测不在有标量尾的长度上用 ≥ 32。
9. **公开函数用不到。** `mult` 的负移位在 SIMDe 里是未定义行为。RVV 把负数收成 0。自测不用负移位。
10. **编译期就能看见，不会静默算错。** 内建名（`vcreate`、`vlseg`、`vsseg`、`vnclip`、`vnsra`、`vneg`、`__RISCV_VXRM_RNU`）按本仓库 LDPC 的 RVV 和 RVV C API 写。板上 gcc 若名字不同，自测在编译阶段失败。
11. **不影响逐位。** A100 上快不快要等板上的 `TIME` 行。没有加速门限。

## 上板后第一步

本卡不拷文件。文件到了 k3 上之后，进入这份目录执行：

```bash
bash build_and_test.sh
```

不要先跑 `apply_T3a.py`。脚本最后一行是 `SELFTEST T3a PASS` 之前，不要给 `nr_ulsim` 加 `-DK3_RVV_FRONTEND`。

`apply_T3a.py` 只在自测之后、并且要接进 OAI 时才跑。它把四个头拷进树（`k3_q15_rvv.h` 拷到信道补偿和旋转两个目录），并用上面的宏包住三个函数。锚点不是恰好一处就退出、不改文件；`.orig_k3` 已有就不覆盖。不定义 `K3_RVV_FRONTEND` 时走 `#else`。k3 的 gcc 默认已经带 `V`，所以启用时只加 `-DK3_RVV_FRONTEND`，不要再给这几个文件换一条 `-march`。那一步不在这张卡里。

自测的参照对象不加 `-march`，用的就是这块板上的编译器默认架构，和 `nr_ulsim` 主构建相同。不要改回 `-march=rv64gc`。

参照对象若编不过，先看 `build/*.log`。`ref_slot_fep.c` 若报结构体缺成员，缺的是同文件里**不会被调用**的函数在类型检查时用到的名字，补到桩上即可，不要把 `defs_gNB.h` 拉进来。

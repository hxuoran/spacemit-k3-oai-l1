# T4a 离线笔记（2026-11-14，HXTJThinkPad）

状态：源码已写。没有在本机编译，没有运行，没有连 k3。下面没有“通过”或“已验证”。只读参考是 `C:\Users\HXGLA\k3-oai-src\openairinterface5g\`（HXTJThinkPad，同步盘之外，上游 `dfb296a`）。

## 选择：B

不用现成的 `crc32_calc_pclmulqdq`（方案 A），自己用标量 `zbc` 的 `clmul`/`clmulh` 做 64 位折叠（方案 B）。

方案 A 盖不住这张卡，而且在 riscv64 上不可靠：

- `crc_byte.c` 第 10–14 行：没有 `__SSE4_1__` 且不是 `__aarch64__` 时 `USE_INTEL_CRC` 为 0。riscv64 走逐字节查表。pclmul 上下文只有 24A（第 80–87 行）和 24B（第 152–159 行）。`crc24c`、`crc16` 没有这条路径，而交付物要求四个函数。
- 非 x86 的折叠在 `crc.h` 里调用 `simde_mm_clmulepi64_si128`（约第 313–317、341–343、370–373 行）。只读树里的 `openair1/PHY/sse_intrin.h` 第 44–50 行只在 `__arm__` / `__aarch64__` 下包含 `<simde/x86/clmul.h>`。riscv 上就算把 `USE_INTEL_CRC` 放开，这个声明从哪来，离线不能确定。
- 发行版 SIMDe 头文件在板上 `/usr/include/simde/x86/clmul.h`，这次没有读到，版本不确定。按上游 SIMDe 的公开结构，`simde_mm_clmulepi64_si128` 的原生后端是 x86 PCLMUL、ARM Crypto 的 `pmull`、POWER 的多项式乘；其余走可移植的软件进位乘法，不发射 `clmul` / `vclmul`。没有看到 `zbc` 或 `zvbc` 后端。软件进位乘法是按位或按小组的循环，每 16 字节要做多次 64×64，会比现在的逐字节查表更慢。上板后若有人仍想评估 A，先在那份头文件里搜 `clmul`、`__riscv`、`zvbc`，不要沿用这句未核对的印象。
- 2026-11-14 已在这棵树上见过 SIMDe 对 x86 边界语义不一致（MMX 移位量 ≥ 32 不清零，`oai-patch/scripts/apply_segenc_riscv_shift.py`）。`crc32_calc_pclmulqdq` 还依赖 `pshufb` 和按字节移位。不把正确性押在这条回退上。

## 实现在算什么

OAI 的返回值不是“低位对齐的 24 位整数”。`crcbit()`（`crc_byte.c` 第 46–63 行）把余数留在 32 位寄存器的高位：CRC-24 在 `[31:8]`，CRC-16 在 `[31:16]`。调用方再右移（例如 `nr_dlsch_coding.c` 里 `crc24a(...) >> 8`、`crc16(...) >> 16`）。

这等于把生成多项式放进一个 32 次多项式：

- `P(x) = x^32 + pi(x)`
- `pi` 就是源文件里的常数，低位的 0 是宽度差出来的：
  - 24A：`0x864cfb00`，第 23 行
  - 24B：`0x80006300`，第 26 行
  - 24C：`0xb2b11700`，第 28 行
  - CRC16：`0x10210000`，第 31 行
- 返回值 = `(M(x) * x^32) mod P(x)`

因为 `x^32 ≡ pi`，64 位消息块 `U` 的更新是 `(U * pi) mod P`。`U` 的比特 63 是这一块的第一比特（首字节的 MSB）。前缀余数 `crc` 放在 `U` 的高 32 位：`U = D XOR (crc << 32)`，`D` 是这 8 个字节按大端拼成的 64 位。

乘积用 `clmul`（低 64 位）和 `clmulh`（高 64 位）。高半部分乘 `k64 = x^64 mod P` 折回，得到一个仍与真余数同余、宽度不超过 64 位的代表 `S`。再用 Barrett 收到 32 位：

- `mu0` = `floor(x^64 / P)` 的低 32 位（商是 33 位，最高位是 1，因为 P 首一）
- `q = A1 XOR (clmul(A1, mu0) >> 32)`，`A1` 是 `S` 的高 32 位
- 低 32 位是 `A0 XOR clmul(q, pi)` 的低 32 位

这和 `crc.h` 里 `crc32_reduce_64_to_32`（第 359–376 行）取出的那 32 位是同一条式子。这里多了一步：把高 32 位也算出来，不为 0 就不采用这个低 32 位，改把这 8 个字节按查表式重算，并把 `k3_crc_barrett_fallback_blocks` 加一。自测看到这个计数非 0 就 FAIL。这样写错 Barrett 时，输出仍可能和查表一致（走了回退），但不会被记成 clmul 路径已经对过。

不足 8 字节的头尾，以及比特长度模 8 的余数，用和 `crc_byte.c` 相同的字节公式。表在初始化时用与 `crcbit()` 相同的 8 步移位生成。余数比特只有 1..7，不会做“移位 32 位”。

`bitlen <= 0` 返回 0。对 0 这和源码一致。负数在 C99 里源码也落到返回 0（`bitlen/8` 向 0 截断，余数为负，两个循环都不进），自测不覆盖负数。

四个入口都标了 `target("arch=rv64gc_zba_zbb_zbc_zbs")` 和 `noinline`，避免翻译单元带了 `v` 时编译器在 CRC 里发出 RVV。A100 在第一条向量指令之前必须先写 `/proc/set_ai_thread`。CRC 会从 LDPC 译码线程里被调用。

## 折叠常数从哪来

| 常数 | 来源 |
|---|---|
| 四个 `pi` | 从 `crc_byte.c` 第 23、26、28、31 行照抄。头文件里是宏，自测里再写了一遍字面量，启动时两边不一致就 FAIL |
| `k64`、`mu0` | 不写死。`k3_crc_clmul_init()` 用两种独立的慢算法算 `x^64 mod P`：逐位移位寄存器，以及多项式长除。两者不一致则 `methods_agree=0`。长除同时给出 `mu0` 和商的第 32 位（必须是 1） |
| 恒等式 | `(mu0 XOR pi) << 32 XOR clmul(mu0, pi) XOR k64 == 0`。这是 `x^64 = (x^32 + mu0) * P + k64` 在 GF(2) 上展开后的样子。初始化时用板上的 `clmul` 核对，离线没有跑 |
| 24A 的 `k3`、`q` | 抄自第 83–84 行：`k3=0xd9fe8c00`，`q=0xf845fe24`。自测拿它们和算出来的 `k64`、`mu0` 比，不一致就 FAIL。同结构的 `k1=0x64e4d700`、`k2=0x2c8c9d00`（第 81–82 行）是 Intel 128 位折叠用的 `x^128`、`x^192` 余数，这条 64 位折叠不用 |
| 24B 的 `k3`、`q` | 抄自第 155–156 行：`k3=0x90042100`，`q=0xffff83ff`。`k1=0x80140500`、`k2=0x42000100`（第 153–154 行）同样不用 |
| 24C、CRC16 的 `k64`、`mu0` | 源码里没有 pclmul 上下文。只在上板初始化时现算。自测日志的 `CONST` 行会把算出来的值打出来。离线没有手推这两组，也没有写来源不明的十六进制 |

24A/24B 那组“和源码常数核对”失败，只说明“`k3`/`q` 就是 `x^64 mod P` 和 `mu0`”这个读法不对，或者慢算法写错了。它本身还不是输出和查表不一致。输出是否逐位相同，看后面的长度扫描。两条都会让最后一行变成 FAIL，原因字符串不一样。

离线没有跑生成脚本，也没有在本机做多项式运算。度 3 的玩具核对是手算，写在下一节，不能当成这四个多项式已经验过。

## 手算过的玩具（不是这四个多项式）

`P = x^3 + x + 1`，`pi = 0b011`。长除得 `floor(x^6 / P) = x^3 + x + 1`，所以 `mu0 = 0b011`，`x^6 mod P = x^2 + 1 = 0b101`。

6 比特全 1 的消息，按定义逐比特推进，余数是 `0b100`。同一块上，未约简代表 `18` 和 `4` 用 Barrett 都收到 `0b100`。只说明这条式子在这个小多项式上前后一致。24A/B/C 和 CRC16 要等 k3 上的自测。

## 谁会走到新实现

`check_crc`（`crc_byte.c` 第 291–356 行）按 `crc_type` 调用：

- `CRC24_A` → `crc24a`
- `CRC24_B` → `crc24b`
- `CRC16` → `crc16`
- `CRC8` → `crc8`（这次没有 clmul 版）
- 没有 `crc24c`

LDPC 提前结束走的就是这个函数。`nrLDPC_coding_segment_decoder.c` 第 209 行把 `check_crc` 填进 `decParams`，`nrLDPC_decoder.c` 第 285 行在每次迭代（从第 2 次起）用 `Kprime` 和 `crc_type` 调用它。`crcType()`（`coding_defs.h` 第 61–66 行）在多码块时返回 `CRC24_B`，单码块且长度大于 `NR_MAX_PDSCH_TBS`（`common/utils/nr/nr_common.h` 里是 3824）时返回 `CRC24_A`，否则 `CRC16`。所以 NR 译码提前结束用到的三种 CRC，接上之后都会走新实现；CRC8 不会。CUDA / xdma / AAL 路径同样调用 `check_crc`，这台板的构建用不用那些后端，这次没改构建，不另作结论。

编码侧：

- 下行外层：`nr_dlsch_coding.c` 第 160–173 行，`A > 3824` 用 `crc24a`，否则 `crc16`。这是任务卡里 40 MHz 17.1 µs、100 MHz 43.4 µs 那一段。
- 上行对称位置在 `nr_ulsch_coding.c` 第 30、38 行。
- 分段：`nr_segmentation.c` 第 121 行，每个码块 `crc24b`。
- PDCCH/PBCH 的 Polar：`nr_polar_encoder.c`、`nr_polar_decoder.c` 使用 `crc24c`（以及下面的 `crc11`、`crc6`）。`crc24c` 接上之后会走新实现。Polar 载荷通常只有几十到一两百比特，折叠能摊上的字节很少，耗时收益应明显小于传输块外层 CRC。这是按调用点的长度估的，不是测量。

`K3_CRC_CLMUL` 在 `__riscv_zbc` 下默认是 1。OAI 的编译命令没有写 `-march`。2026-11-14 09:48 在 k3 上查过：发行版 gcc 的默认架构带 `v`，不带 `zbc`，所以 `__riscv_zbc` 仍然不会被定义，只改 `crc_byte.c` 的话 clmul 根本不会编进去。`apply_T4a.py` 因此同时给 `CODING/CMakeLists.txt` 里的 `crc_byte.c` 加上 `-march=rv64gc_zba_zbb_zbc_zbs`（最后一条 `-march` 会换掉编译器默认值，这个文件就不带 `v`）。`zbc` 两类核都有，是标量指令。不要给这个文件加 `v` / `zvbc`。接入脚本 `integrate_and_verify.sh` 会在目标文件里数 `clmul` 和 `vsetvl`，前者必须大于 0，后者必须是 0。

对照实验用 `-DK3_CRC_CLMUL=0`，四个函数回到原来的查表体。查表体没有删。

## crc11、crc6、crc8：不做

同文件里还有这三套，数据短，不值得为它们写折叠。

- `crc6`、`crc11` 用在 Polar UCI（`nr_polar_encoder.c` / `nr_polar_decoder.c`）。3GPP 里它们对应的载荷是十几到几十比特这一档，往往到不了一个 8 字节折叠块。
- `crc8` 用在 `check_crc` 的 `CRC8` 分支、LTE turbo 译码和 `ccoding_byte_lte.c`。`crcType()` 在 NR 上不返回 `CRC8`。块也很短。

一字节一次查表已经是 L1 命中的一次加载。折叠要先攒够 8 字节才划算，这三套的调用长度通常更短。保持查表。

## zvbc 和 zbc：分析，不是实测

单条 CRC 是串行链，向量进位乘法不能把“同一条余数”拆成无关的车道。`zvbc` 能做的是一次把多块 64 位分别乘上 `x^{k·64} mod P`，再把车道异或起来，缩短长消息上的串行依赖。

和长度对一下：

- 外层传输块：任务卡点名 100392 比特量级，约 12 KB。100 MHz 时隙上测到的外层 CRC 是 43.4 µs。这里多车道折叠有可能再挖一点。
- 码块 CRC 和提前结束：BG1 信息位上限约 8448 比特，约 1 KB，而且每个迭代都可能算一次。标量折叠已经把每 8 字节收成几次 `clmul`。
- Polar / CRC16 短块：常常不到 2 个折叠块。`vsetvl`、装载、车道归约的开销盖过乘本身。X100 的 VLEN 是 256（4 个 64 位车道），A100 是 1024（16 个）。短块在 A100 上浪费更明显。

这次用标量 `zbc`。同一份二进制不依赖 VLEN，也不在 CRC 里发向量指令。`zvbc` 只值得留给“标量版已经进了主构建、外层长 CRC 仍能在 `perf` 里看见”的后续，而且要单独写可变向量长度的折叠。这不是测量结论。

## 每个文件

| 文件 | 状态 |
|---|---|
| `k3port/T4a/crc_clmul_rv.h` | 已写。未编译，未运行 |
| `k3port/T4a/test_crc.c` | 已写。未编译，未运行。参考侧是抄下来的查表，新侧是上面的头文件 |
| `k3port/T4a/build_and_test.sh` | 已写。给 k3 用。未执行。X100：`SPACEMIT_NO_HMP=1 taskset -c 4-7`。A100：`python3 /opt/oai/k3_tests/a100_exec.py 8-11`。最后一行是两条都出现 `SELFTEST T4a PASS` 才 PASS |
| `k3port/T4a/apply_T4a.py` | 已写。未执行。改 `crc_byte.c`，并给同目录 `CMakeLists.txt` 的这个源文件加不含 `v` 的 `-march`。找不到锚点就不改。已打过的那一半跳过，另一半仍会补。备份 `.orig_k3`，已存在则不覆盖。路径里含 `k3-oai-src` 直接退出 |
| `k3port/T4a/integrate_and_verify.sh` | 已写。未执行。上电后由 `after_poweron.sh` 调用。不提交 |
| `k3port/T4a/NOTES.md` | 本文件 |

自测覆盖：比特长度 0 到 4096 的每一个值（随机缓冲）；8448 与 100392 附近若干长度，含非 8 的倍数；不对齐偏移 1、2、3、7；全 0、全 0xFF、首字节 `0x80`。1 KiB 和 8 KiB 上各打 LUT 与 clmul 的中位耗时，耗时不作为通过条件。`bitlen == 0` 也用空指针调用一次，两边都不应读指针。

长度扫描的读法：小于 64 比特不会进 8 字节折叠，失败在表或尾部公式。64 比特整数倍上才第一次用到 `clmul`。

## 上板后第一步

1. 把 `k3port/T4a/` 拷到 k3，例如 `/opt/oai/k3_port/T4a/`。在板上执行 `bash build_and_test.sh`。不要在 HXTJThinkPad 上编、不要在这里跑。
2. 先看脚本最后一行，再看两边日志里的 `CONST`、`FALLBACK`、`TIME`。`CONST` 对 24A/24B 和源码 `k3`/`q` 不一致、但长度扫描没有 `bitlen=` 失败：折叠常数的命名对不上，输出仍可能和查表一致。把整段日志带回来再改，不要在会话机上重算常数。
3. `FALLBACK` 非 0：Barrett 没有把高 32 位消掉，结果是查表补上的。这不是“逐位已经由 clmul 证明”。
4. 自测的最后一行是 PASS 之后，才在板上跑 `apply_T4a.py`（离线不跑）。然后只给 `crc_byte.c` 加 `-march=rv64gc_zba_zbb_zbc_zbs`，确认预处理器里有 `__riscv_zbc`。不要把 `v` 加进这个文件。
5. 不改 `k3port/verify.sh` 和 `k3port/parse_meas.py`。

## 不确定的地方

按会不会破坏“和查表逐位相同”排列。第 1 组会；第 2 组在回退发生时输出仍可能相同，但 clmul 路径没有被证明；第 3 组不影响逐位结果。

1. 会直接影响逐位相同（自测会抓住，但自测还没跑）
   - 8 字节折叠的代表 `S` 和 Barrett 是否真等于 `(U * x^32) mod P`。手算只做过度 3 的玩具。错了的话，64 比特整数倍的长度会和查表不同。
   - 尾部 1..7 比特用的是源码那条查表下标。下标和 `crcbit` 的关系只手算了 24A 上 `k=1` 和 `k=2`。错了的话，非 8 倍数会失败，整字节长度仍可能对。
   - CRC16 的源码把表右移 16 再左移回来。新实现存的是完整的 `crcbit` 结果。两者相等，当且仅当这个结果的低 16 位恒为 0。自测对 256 个字节都查了这一点；不成立就会 FAIL。
   - 长除和移位寄存器如果犯了同一个 off-by-one，`methods_agree` 仍可能为 1。那种情况下恒等式或长度扫描应再抓住。离线没有第三种实现。

2. 输出可能仍相同，但不能把 clmul 当成已经对过
   - Barrett 高 32 位消不掉时会回退到查表。计数非 0 时自测 FAIL，即使数值和参考一致。
   - 24A/24B 的 `k3`/`q` 若并不等于这里的 `k64`/`mu0`，常数核对 FAIL。CRC 对比仍会先跑完并单独打印。不要把这一条直接读成输出错了。

3. 不影响这次自测的逐位结果
   - 主构建不加 `zbc` 的 `-march` 时，补丁是空操作。这影响 OAI 用不用新代码，不影响自测（自测直接调用 `*_clmul`，并自带 `-march`）。
   - `target("arch=rv64gc_zba_zbb_zbc_zbs")` 若被板上 GCC 拒绝，表现为编译失败，不是静默算错。自测脚本会以 `SELFTEST T4a FAIL: compile` 结束。
   - SIMDe 在 riscv64 上到底有没有 `zbc` 后端：没走方案 A，所以不影响这份实现。版本仍未在板上确认。
   - `zvbc` 是否更快：只是上面的分析。
   - `crc11` / `crc6` / `crc8` 不做。
   - 多线程抢在 `crcTableInit` 之前第一次调用：OAI 在 `nr_init.c` / `nr_init_ue.c` 里会先调用 `crcTableInit`，补丁把 `k3_crc_clmul_init` 放在那里。自测在 `main` 开头调用。初始化写的是同一组常数。不把这个竞态当成逐位错误的来源。
   - 耗时数字没有门槛。中位数只打印，不决定 PASS/FAIL。
   - `bitlen < 0` 返回 0。自测从 0 开始。

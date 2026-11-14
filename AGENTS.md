# K3 OAI 移植项目：所有代理都要守的规矩

本目录在同步盘里的位置：`012-oran/_shared/spacemit-k3-oai-l1/`。上层同步盘根目录的 `AGENTS.md` / `CLAUDE.md` 同样有效，这里只写本项目特有的。用简体中文回复。

2026-11-14 的进度、板上状态和下一步在 `HANDOVER_261114.md`。接手先读那一份，再读本文件。

## 机器

- **会话机**（你所在的机器，例如 `HXTJThinkPad`）只做编排：读写文件、`scp`、`ssh`。**不在会话机上编译、跑测试、装包。**
- **试验板 `k3`**（SpacemiT K3，Bianbu 4.0.4）：所有编译和测试在它上面跑。开工先 `hostname` 确认是 `k3`。
- 连板（PowerShell，USB NCM）：

```powershell
$o = "-o","BindAddress=192.168.77.35","-o","StrictHostKeyChecking=no","-o","ConnectTimeout=10"
ssh @o root@192.168.77.1 "hostname"
```

- 板上 OAI 树：`/opt/oai/openairinterface5g`（k3），分支 `k3-port`；构建目录 `cmake_targets/ran_build/build`。
- 板上测试架：`/opt/oai/k3_port/`（k3）；源文件在本目录 `k3port/`，改了以后 `scp` 过去。

## 板子的硬件事实

- X100：cpu0–7，VLEN 256，默认可调度。测试用 cpu4–7（`taskset -c 4-7`），并设 `SPACEMIT_NO_HMP=1`。
- A100：cpu8–15，VLEN 1024。线程必须在第一条向量指令之前把线程号写进 `/proc/set_ai_thread` 才能上去；用 `survey/tests/a100_exec.py <cpu 列表> <命令…>` 启动。dmesg 里针对 `python3` 的 `vector has been enabled already!!!` 是已知现象，不影响子进程。
- **禁止从 X100 核访问 `/dev/tcm`，读写都不做。** A100 上只用本核对的两个块。任务卡没要求碰 TCM 的，一律不碰。
- **k3 上的 gcc 15.2 默认架构就带向量扩展，不带 `zbc`。** 2026-11-14 09:48 实测：`cc -Q --help=target` 的默认 `-march` 含 `v`、`zba`、`zbb`、`zbs`、`zvbb`，`__riscv_v_min_vlen` 为 256，可变向量长度；默认 `-mtune=spacemit-x100`。命令行没写 `-march` 不等于按 `rv64gc` 编译，也不等于二进制里没有向量指令。要说一份二进制用了或没用某个扩展，看 `readelf -A` 和反汇编，不要从“命令行没有 `-march`”推断。`zbc`（CRC 用的进位乘法）不在这个默认值里，要用必须写进该文件自己的 `-march`。

## 离线阶段（板子没连着的时候）

任务卡标了“离线”的，按这一节做：

- **不连板**：不 `ssh`、不 `scp`。板子不在线，不要试。
- **不在会话机上编译或运行任何 C 代码、测试、Python 计算。** 所以离线交付物的状态只能是“已写、未编译”，报告里必须照这个写，不能写“通过”。
- OAI 源码的只读参考在 `C:\Users\HXGLA\k3-oai-src\openairinterface5g\`（HXTJThinkPad 本机，同步盘之外，上游 `develop` 提交 `dfb296a`，稀疏检出了 `openair1`、`common`、`cmake_targets`、`executables`）。**只读，不改。** 板上的树在这个提交之上多了我们的补丁（LDPC 的 RVV 核、`oai_dfts.c` 和分段编码器的两处 riscv 修正），与离线任务涉及的文件无关的不用管。在这个目录里搜索要指定子目录，不要全树扫。
- 每张离线卡的交付物放 `k3port/<卡名>/`，固定包含：
  - 实现源码；
  - 独立的自测程序源码：把 OAI 原函数（经 SIMDe 编出来的那份）和新实现放在同一个程序里，用随机输入逐位对比。长度要覆盖不是向量长度整数倍的情况、长度为 0 和 1、不对齐的指针；
  - `build_and_test.sh`：**以后在 k3 上运行**的脚本，自己编译、自己跑（X100 用 `taskset -c 4-7`，A100 用 `python3 /opt/oai/k3_tests/a100_exec.py 8-11 <程序>`），最后一行严格输出 `SELFTEST <卡名> PASS` 或 `SELFTEST <卡名> FAIL: <原因>`，退出码 0 或 1；开头写 `exec </dev/null`；板上 OAI 树在 `/opt/oai/openairinterface5g`，头文件从那里取；
  - 需要改 OAI 源码才能接入的，写成幂等的补丁脚本 `apply_<卡名>.py`（照 `oai-patch/scripts/apply_segenc_riscv_shift.py` 的写法：找不到锚点就退出不改、留 `.orig_k3` 备份、已打过就跳过），**离线阶段不执行**；
  - `NOTES.md`：做了什么、每个文件的状态（已写未编译）、你不确定的地方、上板后第一步该跑什么。
- **两套核，不要合成一份二进制**（2026-11-14 16:06 用户定）。
  - X100（VLEN 256）继续用可变向量长度：`__riscv_vsetvl_*`，`-O2 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc`。同一份可以在 A100 上跑，但那只是对照，不拿来证明宽向量。
  - A100（VLEN 1024）另写一套，算法按 1024 位排满：一个向量寄存器装 64 个 `int16`（32 个复数 `int16`），或 128 个 `int8`。编译 `-O2 -march=rv64gcv_zvl1024b_zba_zbb_zbc_zbs_zvbb_zvbc -mrvv-vector-bits=zvl`。这套二进制在 X100 上不正确，自测和加载都只许走 A100（先 `enter_a100`，再用 `a100_exec.py`）。不要把 `-mrvv-vector-bits=zvl` 加进 X100 的库。
  - 原实现保留。X100 核与 A100 核用不同的宏或不同的 `.so` 选择。
- 逐位对比做不到的（例如浮点 FFT 对定点 FFT），自测程序改为输出误差统计，门限留到上板后由编排会话定，不要自己定一个让它通过。

## 写完文件必须回读文件尾（2026-11-14 加）

2026-11-14 这一批交付里，有两个文件的末尾被截断：`k3port/parse_meas.py` 丢了 `if __name__ == "__main__"` 入口（运行时不报错、输出为空），`k3port/T6/k3rt.c` 丢了最后一个函数的 `return` 和右花括号。语法检查查不出前一种。

- 每写完或改完一个文件，读它的最后 10 行，确认结尾完整（最后一个函数闭合、脚本的最后一条命令在、Python 的入口在）。
- 改现有文件之后，和改之前的版本做全文对比，对比结果里只应出现你打算改的行。
- 最后回复里对每个文件写一句“文件尾已回读”。

## 做事的规矩

1. 一次对话只做一张任务卡（`tasks/` 下）。任务卡没写的不做。
2. 脚本先在本目录写成文件，再 `scp` 到板上执行；不在 PowerShell 里内联多行脚本。`ssh … | Out-File` 会得到 UTF-16，输出要在板上落文件再 `scp` 回来。
3. 远程脚本第一行之后写 `exec </dev/null`。长任务用 `(setsid nohup bash 脚本 >日志 2>&1 &)` 脱离会话，用标记文件表示完成；被等待的脚本自己在开头删旧标记。USB 链路会掉，结果必须落 `/opt/oai/`，不放 `/tmp`。
4. 按名字杀进程用 `pgrep -f 'nam[e]'` 这种不会匹配自己的写法，或者按 PID。只停自己起的进程。
5. 对错由脚本判：逐位对比或 BLER 为 0。**不改判据，不改 `verify.sh` 的判定逻辑来让结果通过。** BLER 不为 0 的耗时数字不引用。
6. “编通”“能启动”“结果正确”是三级，汇报时没到哪级写到哪级。
7. 板上 OAI 树每张任务卡一个提交（`git -c user.name=k3-port -c user.email=k3-port@k3.local commit`）。失败就 `git checkout -- .` 回到上一个提交。不 `git reset --hard` 到更早的提交，不删分支，不动 `*.orig_k3`，不动 `/opt/oai/k3_port/backup/`。
8. 不装包，不改 `/boot`、内核参数、系统服务。
9. 路径和数字带机器名和日期。结果文件第一行写机器、内核、时间、命令行。
10. 密钥、口令、令牌不进命令行、日志、报告和对话。
11. 不对同步盘做全树搜索；只读写本目录。
12. 出错、险情、被纠正，按 `060-academy/reflection/README.md` 的格式在 `060-academy/reflection/LOG_YYYY-MM.md` 最上面记一条（这是本目录之外唯一允许写的地方）。
13. 卡住就停下来写清楚卡在哪，不要绕过规矩硬做。

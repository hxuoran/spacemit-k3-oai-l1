# SpacemiT K3 OAI LDPC patch (`libldpc_spacemit`)

使 OAI `develop` 在 SpacemiT K3 上走 **RVV 自适应 VL** 的 cnProc 两遍 min-sum，并在 `LDPCinit` 里经 HMP 绑到 **A100（VLEN=1024）**。

## 内容

| 路径 | 作用 |
|---|---|
| `openair1/PHY/CODING/nrLDPC_decoder_spacemit/nrLDPC_cnProc_rvv.h` | RVV `e8m1` 两遍 min-sum（`vsetvl`，X100 VL≤32 / A100 VL≤128） |
| `common/utils/spacemit_hmp.{c,h}` | `/proc/set_ai_thread` + affinity cpu8–15；`SPACEMIT_NO_HMP=1` 可跳过 |
| `scripts/apply_spacemit_ldpc_patch.py` | 改 `nrLDPC_cnProc.h` / `nrLDPC_decoder.c` / `CODING/CMakeLists.txt` |
| `scripts/k3_build_and_bench_spacemit.sh` | 板上应用、编 `ldpc_spacemit`、对比 SIMDe/RVV |

加载：`ldpctest -v _spacemit` → `libldpc_spacemit.so`（与默认 `libldpc.so` 的 SIMDe 128-bit 路径并存）。

## 板上用法（K3 / Bianbu）

```bash
# 补丁树放到 /opt/oai/spacemit-oai-patch 后：
export PATCH_ROOT=/opt/oai/spacemit-oai-patch
bash /opt/oai/spacemit-oai-patch/scripts/k3_build_and_bench_spacemit.sh
```

软 modem / 仿真：

```bash
# 先写 AI 线程再起进程（或依赖 LDPCinit 内 HMP）
echo $$ > /proc/set_ai_thread
taskset -c 8-15 ./ldpctest -v _spacemit ...
```

对比 X100（强制不迁核）：`SPACEMIT_NO_HMP=1 taskset -c 0-7 ./ldpctest -v _spacemit ...`

## 编译要点

- `ldpc_spacemit`：`-march=rv64gcv_zvl256b -DNR_LDPC_SPACEMIT_RVV`
- 门控宏是 `NR_LDPC_SPACEMIT_RVV`（不用裸 `__riscv_v`），避免默认 `libldpc` 被改掉
- 默认 GCC 已带 RVV；本补丁只加速 **2-pass cnProc**；bnProc / mPass 仍走 SIMDe

## 首轮实测（k3，2026-11-12）

同参 `ldpctest -n 20 -l 8448 -r 1 -d 3 -i 5`：

| 配置 | Decode | cnProc/iter |
|---|---|---|
| SIMDe @ X100 | ~2150 µs | ~101 µs |
| RVV @ X100 | ~1890 µs | ~55 µs |
| RVV @ A100（HMP，VLEN=1024） | ~5590 µs | ~49 µs |

cnProc 已吃到 RVV；整段解码在 A100 仍慢，因 bnProc/mPass 仍是 SIMDe。

## 机器与路径

- 板：SpacemiT K3（hostname `k3`），OAI `/opt/oai/openairinterface5g`
- 同步盘补丁源：`012-oran/_shared/spacemit-k3-oai-l1/oai-patch/`（本机 HXTJThinkPad）
- ThinkPad + Clash TUN：`ssh -b <WLAN-IP> root@<板IP>`

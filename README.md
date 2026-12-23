# OpenAirInterface 5G NR L1 on SpacemiT K3 (RISC-V RVV 1.0)

[![Platform](https://img.shields.io/badge/ISA-RISC--V%20RVV%201.0-003366)](https://github.com/ab8266339/spacemit-k3-oai-l1)
[![License](https://img.shields.io/badge/License-Apache--2.0-blue.svg)](LICENSE)

Hardware measurements, RVV 1.0 vector kernels, FFTW-backed DFT shared-library integration, and heterogeneous core-scheduling runtime (`libk3rt`) for **OpenAirInterface (OAI) 5G NR L1** on the **SpacemiT K3** RISC-V SoC (`8x X100 @ 2.2 GHz, VLEN=256` + `8x A100 @ 1.8 GHz, VLEN=1024`, Bianbu Linux 4.0.4, kernel `6.18.3-generic`).

---

## Key Hardware Findings

Under 30 kHz SCS, MCS 16, single-layer 1T1R, 100 slots, and `BLER = 0` (`X100` locked at `2.20 GHz`, `A100` locked at `1.80 GHz`):

1. **20 MHz 4-Thread Uplink Full Chain (`Total PHY proc rx` + `OFDM demod + RX rotation`)**: reduced from **`2566 us` to `1401 us` (`1.83x` speedup)** on four `X100` cores by replacing OAI's default scalar/fixed-point DFT path with `libdfts_spacemit.so` (`--loader.dfts.shlibversion _spacemit`).
2. **Heterogeneous VLEN-256 (`X100`) vs. VLEN-1024 (`A100`) Trade-off**: vector-length-agnostic kernels compiled identically run faster in wall-clock latency on `X100` (`2.2 GHz`, VLEN-256) than on `A100` (`1.8 GHz`, VLEN-1024) across DFT, channel compensation, 16-QAM LLR, and RX rotation due to scalar/control issue bottlenecks and memory-path latency.
3. **Standalone RVV 1.0 Front-End & `Zbc` Carry-less CRC Kernels (Bit-Exact Verified)**:
   - **DFT (`int16 <-> float` included)**: 1024-pt `88.7 -> 13.9 us` (`X100`) / `699 -> 36.6 us` (`A100`); 2048-pt `204 -> 29.4 us` (`X100`) / `1640 -> 83.0 us` (`A100`); 4096-pt `459 -> 68.0 us` (`X100`) / `3709 -> 212 us` (`A100`).
   - **Channel compensation (1280 REs)**: `59.4 -> 3.43 us` (`X100`), `649 -> 8.51 us` (`A100`).
   - **16-QAM LLR (1272 REs)**: `9.49 -> 0.87 us` (`X100`), `38.2 -> 8.81 us` (`A100`).
   - **RX phase rotation (106 PRBs)**: `28.0 -> 3.07 us` (`X100`), `293 -> 11.7 us` (`A100`).
   - **`Zbc` `clmul` CRC24A/B/C & CRC16 (8 KiB)**: `26.7 -> 11.7 us` (`X100`), `36.5 -> 25.7 us` (`A100`), zero `vsetvl` overhead, bit-exact with OAI table lookup.
4. **Cross-Cluster RVV Register Migration (`libk3rt`)**: Linux allows migrating a thread with live RVV state from `X100` (`vlenb = 32`) to `A100` (`vlenb = 128`) without raising a signal, corrupting active vector register contents (`0xff` prefix on readback). Pinning worker threads strictly within homogeneous CPU clusters via `libk3rt` prevents silent PHY corruption.

---

## Uplink Full-Chain Benchmark Summary

| Bandwidth & Threads | Core Cluster | Baseline Chain (`us`) | With `libdfts_spacemit.so` (`us`) | Demod + Rotation (`us`) |
|---|---|---:|---:|---:|
| 20 MHz, 1 thread | X100 (VLEN-256) | 2954 | 1825 | 393 |
| 40 MHz, 1 thread | X100 (VLEN-256) | 6300 | 3698 | 826 |
| 100 MHz, 1 thread | X100 (VLEN-256) | 15097 | 9200 | 2023 |
| **20 MHz, 4 threads** | **X100 (VLEN-256)** | **2566** | **1401** | **401** |
| 40 MHz, 4 threads | X100 (VLEN-256) | 5231 | 2622 | 858 |
| 100 MHz, 4 threads | X100 (VLEN-256) | 11532 | 5648 | 2053 |
| 20 MHz, 1 thread | A100 (VLEN-1024) | 19009 | 9501 | 2643 |
| 40 MHz, 1 thread | A100 (VLEN-1024) | 40077 | 20362 | 5393 |
| 100 MHz, 1 thread | A100 (VLEN-1024) | 95758 | 52070 | 14227 |

---

## Repository Layout

- `k3port/` - Modular RVV 1.0 kernels (`dft/`, `fe/`, `crc/`, `k3rt/`), on-board build harness, and raw `results/`
- `oai-patch/` - RVV 1.0 LDPC decoder patches against upstream OpenAirInterface (`dfb296a`)
- `benchmarks/` - Raw LDPC, roofline (`roofline_rvv_bench.c`), and `X100` vs. `A100` cycle logs
- `docs/BENCH_X100_VS_A100.md` - Detailed cluster comparison notes
- `survey/` - Board topology, cache/TCM, and vector-length probe outputs
- `roofline_rvv_bench.c`, `vsmoke.c` - Standalone RVV 1.0 microbenchmarks

---

## 中文简介

本仓库开源了进迭时空 **SpacemiT K3**（8 核 `X100` VLEN-256 @ 2.2 GHz + 8 核 `A100` VLEN-1024 @ 1.8 GHz）运行 **OpenAirInterface 5G NR 物理层（L1）** 的实测基线、FFTW 加速 DFT 动态库（`libdfts_spacemit.so`）、RVV 1.0 前端算子（信道补偿 / 16QAM LLR / 接收旋转）、`Zbc` 无进位乘法 CRC 算子以及异构簇线程隔离运行时 `libk3rt`。在 20 MHz、4 核 `X100`、`BLER = 0` 条件下，上行整链处理时延由 **2566 us 降至 1401 us**。

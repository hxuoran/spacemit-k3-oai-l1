# SpacemiT K3 × OAI LDPC RVV — ask GPT Astra for a full optimization plan

## Goal

Produce a **prioritized, exhaustive optimization plan** so SpacemiT K3 can fully use HMP A100 (VLEN=1024) + X100 (VLEN=256) for OAI NR LDPC decode. Focus on what we can implement in software next; do not invent nonexistent FEC hardware.

## Hardware (board hostname `k3`)

- SpacemiT K3: 8×X100 (VLEN=256, ~2.2 GHz) + 8×A100 (VLEN=1024, ~1.8 GHz)
- A100 only schedulable after `/proc/set_ai_thread` then affinity cpu8–15 (HMP)
- Bianbu 4.0.4, GCC 15, RVV intrinsics OK (`-march=rv64gcv_zvl256b`)
- No 5G FEC ASIC/VPU usable for LDPC (VPU is video)

## Current software state (`libldpc_spacemit.so`)

Already done under `NR_LDPC_SPACEMIT_RVV`:

1. **cnProc** 2-pass min-sum — RVV `e8m1` + `vsetvl` (`nrLDPC_cnProc_rvv.h`)
2. **bnProcPc / bnProc** — RVV widen-add / saturating sub (`nrLDPC_bnProc_rvv.h`)
3. **HMP bind** in `LDPCinit` (`spacemit_hmp.c`); `SPACEMIT_NO_HMP=1` to stay on X100

Still SIMDe / scalar memcpy:

- `nrLDPC_cn2bnProcBuf_*` / `nrLDPC_bn2cnProcBuf_*` — dominated by `nrLDPC_circ_memcpy` / `inv_circ_memcpy` (byte circular shift of length Z≤384)
- Other mPass: `llr2llrProcBuf`, `llr2CnProcBuf`, `llrRes2llrOut`
- Hard decision `nrLDPC_llr2bit` / packed
- Encoder path (secondary for this task)

## Measured on k3 (BG1, K'=8448, Z=384, maxIter=5, mean iters≈4)

| Config | Decode mean | cnProc/iter | cn2bn/iter | bn2cn |
|---|---|---|---|---|
| SIMDe @ X100 | ~2147 µs | ~101 µs | ~27 µs | ~24 µs |
| RVV cn only @ X100 | ~1890 µs | ~55 µs | ~27 µs | ~24 µs |
| RVV cn+bn @ X100 | **~893 µs** | ~56 µs | ~27 µs | ~24 µs |
| RVV cn+bn @ A100 | **~1640 µs** | ~50 µs | ~42 µs | ~59 µs |

Notes:

- A100 cnProc slightly faster than X100, but **memcpy-heavy stages slower** on A100 → whole decode worse than X100.
- Large residual vs profiled cn/cn2bn/bn2cn: `bnProc*` profiler macros inconsistently enabled; after bn RVV the residual shrank a lot on X100.
- cnProc VL scaling X100→A100 only ~1.12× despite 4× VL → likely memory/layout bound.
- Industry anchors (same class CB): AVX ~31 µs / ~270 Mbps; OAI old C ~178 µs; GPU low-lat ~87 µs; ACC100 ~25 µs / multi-Gbps. We are ~10–30× slower than good AVX/ACC.

## Code pointers (sync disk)

- `oai-patch/openair1/PHY/CODING/nrLDPC_decoder_spacemit/nrLDPC_cnProc_rvv.h`
- `oai-patch/openair1/PHY/CODING/nrLDPC_decoder_spacemit/nrLDPC_bnProc_rvv.h`
- `oai-patch/common/utils/spacemit_hmp.{c,h}`
- `oai-patch/scripts/apply_spacemit_ldpc_patch.py`, `apply_bnproc_rvv.py`
- Notes: `../NOTES_261111_feasibility.md`

On board OAI tree: `/opt/oai/openairinterface5g` (develop). Hot mPass in `openair1/PHY/CODING/nrLDPC_decoder/nrLDPC_mPass.h`.

## What we need from you

Write a **concrete optimization roadmap** for the implementing agent:

1. Rank all plausible wins (algorithm, kernel RVV, memory layout, Z-circ shift, LMUL/LMUL2, prefetch, multi-thread CB, early termination, A100-only vs hybrid, encoder, build flags).
2. For each item: expected impact (µs or ×), risk, dependency, whether it needs A100.
3. Specify **exact next implementation steps** (file/function level) for the top 3–5 that should be done immediately.
4. Call out dead ends (e.g. VPU) and measurement methodology (which profiler flags, which `ldpctest` args: note `-S` is n_segments not SNR span).
5. Target numbers that would mean “good enough for slot” vs “competitive with AVX software”.

Output in Chinese, structured, actionable. No need to write full code unless a kernel sketch is essential.
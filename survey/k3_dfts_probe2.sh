#!/bin/bash
# Read-only: what would it take to compile oai_dfts.c on riscv64 through SIMDe?
S=/opt/oai/openairinterface5g
F=$S/openair1/PHY/TOOLS/oai_dfts.c
echo "### oai_dfts.c head"; sed -n '1,40p' $F | cut -c1-180
echo "### oai_dfts.c tail"; tail -25 $F | cut -c1-180
echo "### intrinsic families used"
grep -oE '_mm512_[a-z0-9_]+|_mm256_[a-z0-9_]+|_mm_[a-z0-9_]+|__m512i?|__m256i?|__m128i?|__m64' $F | sed -E 's/(_mm512|_mm256|_mm)_.*/\1_*/' | sort | uniq -c
echo "### asm / cpu-specific bits"
grep -nE '__asm|asm\(|__builtin_cpu|__AVX512|__AVX2__|_mm_empty|_m_empty|__SSE|__AVX' $F | cut -c1-160 | head -30
echo "### sse_intrin.h (how non-x86 is handled)"
grep -nE '^#\s*(if|ifdef|ifndef|elif|else|endif|include|define)' $S/openair1/PHY/sse_intrin.h | cut -c1-160 | head -60
echo "### oai_dfts_neon.c guards"
grep -nE '^#\s*(if|ifdef|ifndef|elif|else|endif)' $S/openair1/PHY/TOOLS/oai_dfts_neon.c | cut -c1-160 | head -12
echo "### git status of the two files"
cd $S && git status --short openair1/PHY/TOOLS/ openair1/PHY/sse_intrin.h CMakeLists.txt
echo DFTS_PROBE2_DONE

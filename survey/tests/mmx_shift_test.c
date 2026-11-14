// k3: does SIMDe's MMX emulation keep the x86 semantics OAI's write_task_output() relies on?
// x86: _mm_srli_pi32(x, 32) == 0 and _mm_slli_pi32(x, 32) == 0 (count > 31 clears the lane).
// The shift count is read through a volatile so the compiler cannot fold it at build time,
// same as in the encoder where it is (32 - Eoffset2_bit) computed at run time.
#define SIMDE_ENABLE_NATIVE_ALIASES
#include <simde/x86/avx2.h>
#include <simde/x86/mmx.h>
#include <stdint.h>
#include <stdio.h>

int main(void)
{
  volatile int counts[] = {0, 1, 31, 32, 33, 64};
  int bad = 0;
  for (unsigned k = 0; k < sizeof(counts) / sizeof(counts[0]); k++) {
    int c = counts[k];
    __m64 x = _mm_set1_pi32((int)0xdeadbeef);
    uint32_t r = (uint32_t)_m_to_int(_mm_srli_pi32(x, c));
    uint32_t l = (uint32_t)_m_to_int(_mm_slli_pi32(x, c));
    uint32_t er = c > 31 ? 0 : 0xdeadbeefu >> c;
    uint32_t el = c > 31 ? 0 : 0xdeadbeefu << c;
    printf("count=%2d srli_pi32=%08x (x86 %08x) %s | slli_pi32=%08x (x86 %08x) %s\n", c, r, er, r == er ? "ok" : "MISMATCH", l, el,
           l == el ? "ok" : "MISMATCH");
    bad += (r != er) + (l != el);
  }
  // the exact expression pair from write_task_output with Eoffset2_bit = 0, output words = 0
  volatile uint32_t bit = 0;
  __m64 tmp64 = _mm_set1_pi32(0x12345678);
  __m64 out64 = _mm_set_pi32(0, 0);
  __m64 b = _mm_or_si64(out64, _mm_slli_pi32(tmp64, bit));
  __m64 c2 = _mm_or_si64(out64, _mm_srli_pi32(tmp64, (32 - bit)));
  uint32_t w0 = (uint32_t)_m_to_int(b), w1 = (uint32_t)_m_to_int(_mm_srli_si64(c2, 32));
  printf("encoder expr, bit offset 0: word0=%08x (want 12345678) word1=%08x (want 00000000) %s\n", w0, w1,
         (w0 == 0x12345678u && w1 == 0) ? "ok" : "MISMATCH");
  bad += !(w0 == 0x12345678u && w1 == 0);
  printf("mismatches=%d\n", bad);
  return bad != 0;
}

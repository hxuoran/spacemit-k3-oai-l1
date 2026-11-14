/* Standalone check: RVV 2-pass cnProc vs scalar reference (K3).
 * Build on board:
 *   gcc -O3 -march=rv64gcv_zvl256b -o rvv_cnproc_selftest rvv_cnproc_selftest.c
 * A100: echo $$ >/proc/set_ai_thread && taskset -c 8 ./rvv_cnproc_selftest
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <riscv_vector.h>

#include "../openair1/PHY/CODING/nrLDPC_decoder_spacemit/nrLDPC_cnProc_rvv.h"

static void cn_scalar(const int8_t *in, int8_t *out, uint32_t numBN, uint32_t nEl, uint32_t byteOff)
{
  for (uint32_t i = 0; i < nEl; i++) {
    int min1 = 127, min2 = 127;
    int8_t sx = 0;
    for (uint32_t k = 0; k < numBN; k++) {
      int8_t v = in[(size_t)k * byteOff + i];
      int a = v < 0 ? -(int)v : (int)v;
      if (a < 0)
        a = 128; /* -128 */
      sx ^= v;
      if (a < min1) {
        min2 = min1;
        min1 = a;
      } else if (a < min2) {
        min2 = a;
      }
    }
    for (uint32_t k = 0; k < numBN; k++) {
      int8_t v = in[(size_t)k * byteOff + i];
      int a = v < 0 ? -(int)v : (int)v;
      if (a < 0)
        a = 128;
      int mag = (a == min1) ? min2 : min1;
      if (mag > 127)
        mag = 127;
      int8_t other = (int8_t)(sx ^ v);
      out[(size_t)k * byteOff + i] = (other < 0) ? (int8_t)(-mag) : (int8_t)mag;
    }
  }
}

static uint64_t vlen_bits(void)
{
  uint64_t vlenb;
  __asm__ volatile("csrr %0, vlenb" : "=r"(vlenb));
  return vlenb * 8;
}

int main(void)
{
  const uint32_t numBN = 7;
  const uint32_t nEl = 384;
  const uint32_t byteOff = 512;
  size_t bytes = (size_t)numBN * byteOff;
  int8_t *in = aligned_alloc(128, bytes);
  int8_t *out_r = aligned_alloc(128, bytes);
  int8_t *out_s = aligned_alloc(128, bytes);
  if (!in || !out_r || !out_s) {
    fprintf(stderr, "alloc fail\n");
    return 1;
  }
  memset(in, 0, bytes);
  srand(1);
  for (uint32_t k = 0; k < numBN; k++)
    for (uint32_t i = 0; i < nEl; i++)
      in[(size_t)k * byteOff + i] = (int8_t)((rand() % 255) - 127);

  cn_scalar(in, out_s, numBN, nEl, byteOff);
  nrLDPC_cnProc_group_2pass_rvv(in, out_r, numBN, nEl, byteOff);

  uint32_t mism = 0;
  for (uint32_t k = 0; k < numBN; k++)
    for (uint32_t i = 0; i < nEl; i++) {
      size_t idx = (size_t)k * byteOff + i;
      if (out_r[idx] != out_s[idx]) {
        if (mism < 8)
          printf("mismatch k=%u i=%u rvv=%d ref=%d\n", k, i, out_r[idx], out_s[idx]);
        mism++;
      }
    }

  printf("VLEN=%lu bits  mismatches=%u / %u\n",
         (unsigned long)vlen_bits(),
         mism,
         numBN * nEl);
  free(in);
  free(out_r);
  free(out_s);
  return mism ? 2 : 0;
}

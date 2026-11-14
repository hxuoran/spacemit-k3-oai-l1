/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * 把 OAI 源文件整份编进自测时，--gc-sections 掉不掉的符号都在这里有定义。
 * 被测的三个函数不会调用它们。若真被调用，exit_function / 分离函数会 abort，
 * 能量函数返回 0。已写，未在本机编译。
 */
#include <stdarg.h>
#include <stdlib.h>
#include "PHY/TOOLS/tools_defs.h"

log_t *g_log = 0;
dftfunc_t dft = 0;
idftfunc_t idft = 0;

void exit_function(const char *file, const char *function, const int line, const char *s, const int assert_flag)
{
  (void)file;
  (void)function;
  (void)line;
  (void)s;
  (void)assert_flag;
  abort();
}

void logRecord_mt(const char *file, const char *func, int line, int comp, int level, const char *format, ...)
{
  (void)file;
  (void)func;
  (void)line;
  (void)comp;
  (void)level;
  (void)format;
}

void vlogRecord_mt(const char *file, const char *func, int line, int comp, int level, const char *format, va_list args)
{
  (void)file;
  (void)func;
  (void)line;
  (void)comp;
  (void)level;
  (void)format;
  (void)args;
}

void oai_mm_separate_real_imag_parts(simde__m128i *out_re, simde__m128i *out_im, simde__m128i in0, simde__m128i in1)
{
  (void)out_re;
  (void)out_im;
  (void)in0;
  (void)in1;
  abort();
}

void oai_mm256_separate_real_imag_parts(simde__m256i *out_re, simde__m256i *out_im, simde__m256i in0, simde__m256i in1)
{
  (void)out_re;
  (void)out_im;
  (void)in0;
  (void)in1;
  abort();
}

int32_t signal_energy(int32_t *p, uint32_t n)
{
  (void)p;
  (void)n;
  return 0;
}

int8_t dB_fixed(uint32_t x)
{
  (void)x;
  return 0;
}

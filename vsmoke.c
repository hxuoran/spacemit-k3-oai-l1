#include <stdio.h>
#include <stdint.h>
int main(void)
{
  uint64_t vlenb;
  printf("hi\n");
  fflush(stdout);
  __asm__ volatile("csrr %0, vlenb" : "=r"(vlenb));
  printf("vlenb=%llu\n", (unsigned long long)vlenb);
  float one = 1.f, sink = 0.f;
  __asm__ volatile(
      "vsetvli t0, zero, e32, m1, ta, ma\n\t"
      "vfmv.v.f v8, %1\n\t"
      "vfmv.f.s %0, v8\n\t"
      : "=f"(sink)
      : "f"(one)
      : "t0", "v8");
  printf("sink=%g\n", sink);
  return 0;
}

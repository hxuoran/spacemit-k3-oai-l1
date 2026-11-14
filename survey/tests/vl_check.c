// k3: which core class is this process really on? Prints the CPU it runs on and the vector
// register length it sees (X100: 32 bytes = VLEN 256, A100: 128 bytes = VLEN 1024).
// Does not touch /dev/tcm.
#define _GNU_SOURCE
#include <riscv_vector.h>
#include <sched.h>
#include <stdio.h>

int main(void)
{
  volatile unsigned long s = 0;
  for (int k = 0; k < 3; k++) {
    for (unsigned long i = 0; i < 20000000UL; i++)
      s += i;
    printf("cpu=%d vlenb=%zu (VLEN=%zu)\n", sched_getcpu(), __riscv_vsetvlmax_e8m1(), 8 * __riscv_vsetvlmax_e8m1());
  }
  return 0;
}

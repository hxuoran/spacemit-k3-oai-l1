// Minimal cyclictest-like wake-up latency probe (rt-tests is not installed on k3).
// usage: jitter <period_us> <seconds>      (pin with taskset; needs root for SCHED_FIFO)
#define _GNU_SOURCE
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>

static int cmp_u32(const void *a, const void *b)
{
  uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
  return (x > y) - (x < y);
}

int main(int argc, char **argv)
{
  int period_us = argc > 1 ? atoi(argv[1]) : 500;
  int secs = argc > 2 ? atoi(argv[2]) : 10;
  struct sched_param sp = {.sched_priority = 90};
  int fifo = sched_setscheduler(0, SCHED_FIFO, &sp) == 0;
  mlockall(MCL_CURRENT | MCL_FUTURE);

  long n = (long)secs * 1000000L / period_us;
  uint32_t *lat = malloc(n * sizeof(*lat));
  for (long i = 0; i < n; i++)
    lat[i] = 0;

  struct timespec next, now;
  clock_gettime(CLOCK_MONOTONIC, &next);
  double sum = 0;
  for (long i = 0; i < n; i++) {
    next.tv_nsec += (long)period_us * 1000L;
    while (next.tv_nsec >= 1000000000L) {
      next.tv_nsec -= 1000000000L;
      next.tv_sec++;
    }
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
    clock_gettime(CLOCK_MONOTONIC, &now);
    long d = (now.tv_sec - next.tv_sec) * 1000000000L + (now.tv_nsec - next.tv_nsec);
    if (d < 0)
      d = 0;
    lat[i] = (uint32_t)d;
    sum += d;
  }
  qsort(lat, n, sizeof(*lat), cmp_u32);
  long over50 = 0, over100 = 0, over250 = 0;
  for (long i = 0; i < n; i++) {
    over50 += lat[i] > 50000;
    over100 += lat[i] > 100000;
    over250 += lat[i] > 250000;
  }
  printf("cpu=%d fifo=%d period_us=%d samples=%ld  min=%.1f avg=%.1f p50=%.1f p99=%.1f p99.9=%.1f p99.99=%.1f max=%.1f us  >50us=%ld >100us=%ld >250us=%ld\n",
         sched_getcpu(), fifo, period_us, n, lat[0] / 1e3, sum / n / 1e3, lat[n / 2] / 1e3,
         lat[(long)(n * 0.99)] / 1e3, lat[(long)(n * 0.999)] / 1e3, lat[(long)(n * 0.9999)] / 1e3,
         lat[n - 1] / 1e3, over50, over100, over250);
  return 0;
}

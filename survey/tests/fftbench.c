// Baseline OFDM-size complex FFT timing with the distro FFTW3 (single precision).
// Shows what the stock (non-hand-vectorised) FFT costs on each K3 core class.
// build: gcc -O2 fftbench.c -lfftw3f -lm
#define _GNU_SOURCE
#include <fftw3.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double now(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec * 1e-9;
}

int main(void)
{
  static const int sizes[] = {512, 1024, 2048, 4096};
  printf("cpu=%d fftw=%s\n", sched_getcpu(), fftwf_version);
  for (unsigned s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
    int n = sizes[s];
    fftwf_complex *in = fftwf_alloc_complex(n), *out = fftwf_alloc_complex(n);
    fftwf_plan p = fftwf_plan_dft_1d(n, in, out, FFTW_FORWARD, FFTW_MEASURE);
    for (int i = 0; i < n; i++) {
      in[i][0] = (float)((i * 37) % 101) / 101.0f - 0.5f;
      in[i][1] = (float)((i * 53) % 97) / 97.0f - 0.5f;
    }
    for (int i = 0; i < 200; i++)
      fftwf_execute(p);
    int reps = 0;
    double t0 = now(), t1;
    do {
      for (int i = 0; i < 200; i++)
        fftwf_execute(p);
      reps += 200;
      t1 = now();
    } while (t1 - t0 < 0.5);
    printf("N=%4d  %.2f us/FFT  (%d reps)\n", n, (t1 - t0) / reps * 1e6, reps);
    fftwf_destroy_plan(p);
    fftwf_free(in);
    fftwf_free(out);
  }
  return 0;
}

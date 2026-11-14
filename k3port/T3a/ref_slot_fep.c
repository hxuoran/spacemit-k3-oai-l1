/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 *
 * 用 rv64gc（不开 V）编译 slot_fep_nr.c，给自测提供原函数。
 * defs_gNB.h 会拖进 openair2/nfapi，所以把它和另外几个头的 include guard 先定义掉，
 * 只留下让其余函数能通过类型检查的最小结构。那些函数不会被调用。
 * 结构体布局不必和真的 NR_DL_FRAME_PARMS 一致。
 * 已写，未在本机编译。
 *
 * 编译时加 -DSLOT_FEP_PATH=\"/opt/oai/openairinterface5g/openair1/PHY/MODULATION/slot_fep_nr.c\"
 */
#include <string.h>
#include "PHY/TOOLS/tools_defs.h"

#define __PHY_DEFS_GNB__H__
#define __PHY_DEFS_NR_COMMON__H__
#define __MODULATION_DEFS__H__
#define __NR_MODULATION_H__
#define __NR_ESTIMATION_DEFS__H__
#define __NR_PHY_COMMON__H__

#ifndef NR_NB_SC_PER_RB
#define NR_NB_SC_PER_RB 12
#endif
#ifndef NR_SYMBOLS_PER_SLOT
#define NR_SYMBOLS_PER_SLOT 14
#endif

#define RX_DFT_STATS 0
#define RX_FO_COMPENSATION_STATS 1

typedef struct {
  int dummy;
} time_stats_t;

typedef struct {
  int symbols_per_slot;
  int slots_per_frame;
  int slots_per_subframe;
  int nb_antennas_rx;
  int ofdm_symbol_size;
  int N_RB_SL;
  int N_RB_DL;
  int N_RB_UL;
  unsigned int nb_prefix_samples;
  unsigned int nb_prefix_samples0;
  int samples_per_frame;
  int samples_per_subframe;
  int numerology_index;
  int ofdm_offset_divisor;
  int samples_per_slot_wCP;
  c16_t *timeshift_symbol_rotation;
  c16_t *symbol_rotation[3];
} NR_DL_FRAME_PARMS;

typedef struct {
  int is_synchronized;
  int cont_fo_comp;
  double dl_Doppler_shift;
  double freq_offset;
  struct {
    time_stats_t cpu_time_stats[4];
  } phy_cpu_stats;
} PHY_VARS_NR_UE;

enum nr_Link { link_type_dl, link_type_ul, link_type_sl };

static inline void start_meas(time_stats_t *ts)
{
  (void)ts;
}
static inline void stop_meas(time_stats_t *ts)
{
  (void)ts;
}
static inline void start_meas_nr_ue_phy(PHY_VARS_NR_UE *ue, int id)
{
  (void)ue;
  (void)id;
}
static inline void stop_meas_nr_ue_phy(PHY_VARS_NR_UE *ue, int id)
{
  (void)ue;
  (void)id;
}
static inline uint32_t get_samples_slot_timestamp(const NR_DL_FRAME_PARMS *fp, unsigned int slot)
{
  (void)fp;
  (void)slot;
  return 0;
}
static inline uint32_t get_samples_symbol_timestamp(const NR_DL_FRAME_PARMS *fp, int slot, int symbol)
{
  (void)fp;
  (void)slot;
  (void)symbol;
  return 0;
}
static inline uint32_t get_samples_symbol_duration(const NR_DL_FRAME_PARMS *fp, int slot, int symbol, int count)
{
  (void)fp;
  (void)slot;
  (void)symbol;
  (void)count;
  return 0;
}
static inline void fftshift_inplace(c16_t *in, int nbins, int fft_size)
{
  (void)in;
  (void)nbins;
  (void)fft_size;
}
static inline void nr_fo_compensation(double fo_hz,
                                     int samples_per_subframe,
                                     unsigned int sample_offset,
                                     const c16_t *in,
                                     c16_t *out,
                                     int size)
{
  (void)fo_hz;
  (void)samples_per_subframe;
  (void)sample_offset;
  (void)in;
  (void)out;
  (void)size;
}

#ifndef SLOT_FEP_PATH
#error "compile ref_slot_fep.c with -DSLOT_FEP_PATH=\\\".../slot_fep_nr.c\\\""
#endif
/* nr_symbol_fep calls this before the definition. gcc 15 treats that as an error. */
void apply_nr_rotation_symbol_fftshifted_RX(const int symbols_per_slot,
                                            const int slots_per_subframe,
                                            const c16_t *shift_rot,
                                            c16_t *rxdataF,
                                            const c16_t *rot,
                                            const int nb_rb,
                                            const int slot,
                                            const int symbol);
#include SLOT_FEP_PATH

void k3_ref_rotate_cpx(const c16_t *x, c16_t alpha, c16_t *y, uint32_t N, uint16_t output_shift)
{
  rotate_cpx_vector(x, alpha, y, N, output_shift);
}

void k3_ref_mult_cpx(const c16_t *x1, const c16_t *x2, c16_t *y, uint32_t N, int output_shift)
{
  mult_cpx_vector(x1, x2, y, N, output_shift);
}

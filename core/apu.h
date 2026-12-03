#ifndef APU_H
#define APU_H

#include "types.h"

static const f64 PULSE_OUT[] = {
  0.0,  0.01, 0.02, 0.03, 0.04, 0.06, 0.07, 0.08, 0.09, 0.1,  0.1,
  0.11, 0.12, 0.13, 0.14, 0.15, 0.16, 0.17, 0.17, 0.18, 0.19, 0.2,
  0.2,  0.21, 0.22, 0.22, 0.23, 0.24, 0.24, 0.25, 0.26,
};

static const f64 TND_OUT[] = {
  0.0,  0.01, 0.01, 0.02, 0.03, 0.03, 0.04, 0.05, 0.05, 0.06, 0.06, 0.07, 0.08,
  0.08, 0.09, 0.1,  0.1,  0.11, 0.11, 0.12, 0.12, 0.13, 0.14, 0.14, 0.15, 0.15,
  0.16, 0.16, 0.17, 0.17, 0.18, 0.18, 0.19, 0.2,  0.2,  0.21, 0.21, 0.22, 0.22,
  0.23, 0.23, 0.24, 0.24, 0.25, 0.25, 0.26, 0.26, 0.26, 0.27, 0.27, 0.28, 0.28,
  0.29, 0.29, 0.3,  0.3,  0.31, 0.31, 0.32, 0.32, 0.32, 0.33, 0.33, 0.34, 0.34,
  0.35, 0.35, 0.35, 0.36, 0.36, 0.37, 0.37, 0.37, 0.38, 0.38, 0.39, 0.39, 0.39,
  0.4,  0.4,  0.41, 0.41, 0.41, 0.42, 0.42, 0.42, 0.43, 0.43, 0.43, 0.44, 0.44,
  0.45, 0.45, 0.45, 0.46, 0.46, 0.46, 0.47, 0.47, 0.47, 0.48, 0.48, 0.48, 0.49,
  0.49, 0.49, 0.5,  0.5,  0.5,  0.51, 0.51, 0.51, 0.52, 0.52, 0.52, 0.53, 0.53,
  0.53, 0.53, 0.54, 0.54, 0.54, 0.55, 0.55, 0.55, 0.56, 0.56, 0.56, 0.56, 0.57,
  0.57, 0.57, 0.58, 0.58, 0.58, 0.58, 0.59, 0.59, 0.59, 0.6,  0.6,  0.6,  0.6,
  0.61, 0.61, 0.61, 0.61, 0.62, 0.62, 0.62, 0.62, 0.63, 0.63, 0.63, 0.63, 0.64,
  0.64, 0.64, 0.64, 0.65, 0.65, 0.65, 0.65, 0.66, 0.66, 0.66, 0.66, 0.67, 0.67,
  0.67, 0.67, 0.68, 0.68, 0.68, 0.68, 0.68, 0.69, 0.69, 0.69, 0.69, 0.7,  0.7,
  0.7,  0.7,  0.7,  0.71, 0.71, 0.71, 0.71, 0.72, 0.72, 0.72, 0.72, 0.72, 0.73,
  0.73, 0.73, 0.73, 0.73, 0.74, 0.74, 0.74, 0.74,
};

typedef enum private_NesAPU_FrameMode {
  NES_APU_FRAME_4_STEP,
  NES_APU_FRAME_5_STEP
} private_NesAPU_FrameMode;

typedef enum private_NesAPU_Channel {
  NES_APU_CHANNEL_PULSE1,
  NES_APU_CHANNEL_PULSE2,
  NES_APU_CHANNEL_TRIANGLE,
  NES_APU_CHANNEL_NOISE,
  NES_APU_CHANNEL_DMC
} private_NesAPU_Channel;

typedef struct private_NesAPU_Envelope {
  u8 volume;
  u8 divider;
  u8 decay;

  bool start : 1;
  bool loop : 1;
  bool constant_volume : 1;
} private_NesAPU_Envelope;

typedef struct private_NesAPU_Sweep {
  u8 period;
  u8 divider;
  u8 shift;

  bool enabled : 1;
  bool negate : 1;
  bool reload : 1;
} private_NesAPU_Sweep;

typedef struct private_NesAPU_LengthCounter {
  u8   value;
  bool halt : 1;
} private_NesAPU_LengthCounter;

typedef struct private_NesAPU_Pulse {
  u8                           duty;
  u8                           sequence;
  u16                          timer_period;
  u16                          timer_counter;
  private_NesAPU_LengthCounter length;
  private_NesAPU_Envelope      envelope;
  private_NesAPU_Sweep         sweep;

  bool enabled : 1;
} private_NesAPU_Pulse;

typedef struct private_NesAPU_Triangle {
  u8                           linear_reload_value;
  u8                           linear_counter;
  u8                           sequence;
  u16                          timer_period;
  u16                          timer_counter;
  private_NesAPU_LengthCounter length;

  bool enabled : 1;
  bool control : 1;
  bool reload_flag : 1;
} private_NesAPU_Triangle;

typedef struct private_NesAPU_Noise {
  u16                          timer_period;
  u16                          timer_counter;
  u16                          shift_register;
  private_NesAPU_LengthCounter length;
  private_NesAPU_Envelope      envelope;

  bool enabled : 1;
  bool mode : 1;
} private_NesAPU_Noise;

typedef struct private_NesAPU_DMC {
  u8 output_level;
  u8 sample_buffer;

  u8 shift_register;
  u8 bits_remaining;

  u16 timer_period;
  u16 timer_counter;

  u16 sample_address;
  u16 current_address;

  u16 sample_length;
  u16 bytes_remaining;

  u16 dma_addr;
  u8  dma_val;
  u8  dma_delay;

  bool sample_buffer_empty : 1;
  bool silence : 1;

  bool enabled : 1;
  bool irq_enabled : 1;
  bool loop : 1;
  bool irq_pending : 1;

  bool dma_pending : 1;
  bool dma_active : 1;
  bool dma_ready : 1;
} private_NesAPU_DMC;

typedef struct private_NesAPU_FrameCounter {
  private_NesAPU_FrameMode mode;
  u32                      cycle;
  u8                       reset_delay;

  bool irq_inhibit : 1;
  bool irq_pending : 1;
  bool reset_pending : 1;
} private_NesAPU_FrameCounter;

typedef struct private_NesAPU_Timing {
  u64 cpu_cycles;
  u64 sample_cycles;
  u32 sample_rate;
  u32 cpu_frequency;
  f64 sample_phase;
} private_NesAPU_Timing;

typedef struct private_NesAPU_Mixer {
  f64 pulse_table[31];
  f64 tnd_table[203];
  f64 pulse_output;
  f64 tnd_output;
  f64 output;
  f64 dc_filter_input;
  f64 dc_filter_output;
  f64 high_pass_input;
  f64 high_pass_output;
  f64 low_pass_output;
} private_NesAPU_Mixer;

typedef struct NesAPU {
  GlobalMemory *memory;
  NesRegion     region;

  private_NesAPU_Pulse    pulse1;
  private_NesAPU_Pulse    pulse2;
  private_NesAPU_Triangle triangle;
  private_NesAPU_Noise    noise;
  private_NesAPU_DMC      dmc;

  private_NesAPU_FrameCounter frame_counter;
  private_NesAPU_Timing       timing;
  private_NesAPU_Mixer        mixer;

  bool even_cycle : 1;
  bool apu_enabled : 1;
} NesAPU;

NesAPU *NesAPU_new(GlobalMemory *memory);
void    NesAPU_free(NesAPU *apu);

void NesAPU_change_region(NesAPU *apu, NesRegion region);
void NesAPU_reset(NesAPU *apu);
void NesAPU_tick(NesAPU *apu);

u8 NesAPU_read_status(NesAPU *apu);

void NesAPU_write_status(NesAPU *apu, u8 val);
void NesAPU_write_frame_counter(NesAPU *apu, u8 val);
void NesAPU_write_register(NesAPU *apu, u8 reg, u8 val);

f64 NesAPU_generate_sample(NesAPU *apu);

#endif
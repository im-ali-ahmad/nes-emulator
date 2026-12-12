#ifndef APU_H
#define APU_H

#include "types.h"

typedef enum {
  NES_APU_FRAME_4_STEP,
  NES_APU_FRAME_5_STEP
} private_NesAPU_FrameMode;

typedef enum {
  NES_APU_FRAME_QUARTER = 1 << 0,
  NES_APU_FRAME_HALF    = 1 << 1,
  NES_APU_FRAME_IRQ     = 1 << 2
} private_NesAPU_FrameEventFlags;

typedef struct {
  u32 cycle;
  u8  flags;
} private_NesAPU_FrameEvent;

typedef struct {
  u32                              cpu_clock_hz;
  u16                              noise_periods[16];
  u16                              dmc_periods[16];
  const private_NesAPU_FrameEvent *frame_4_step;
  const private_NesAPU_FrameEvent *frame_5_step;
  u8                               frame_4_step_count;
  u8                               frame_5_step_count;
} private_NesAPU_RegionTiming;

typedef struct {
  u8   volume;
  u8   divider;
  u8   decay;
  bool start : 1;
  bool loop : 1;
  bool constant_volume : 1;
} private_NesAPU_Envelope;

typedef struct {
  u8   period;
  u8   divider;
  u8   shift;
  bool enabled : 1;
  bool negate : 1;
  bool reload : 1;
} private_NesAPU_Sweep;

typedef struct {
  u8   value;
  u8   reload_value;
  u8   previous_value;
  bool halt : 1;
  bool new_halt : 1;
  bool reload_pending : 1;
} private_NesAPU_LengthCounter;

typedef struct {
  u8                           duty;
  u8                           sequence;
  u16                          timer_period;
  u16                          timer_counter;
  private_NesAPU_LengthCounter length;
  private_NesAPU_Envelope      envelope;
  private_NesAPU_Sweep         sweep;
  bool                         enabled : 1;
} private_NesAPU_Pulse;

typedef struct {
  u8                           linear_reload_value;
  u8                           linear_counter;
  u8                           sequence;
  u16                          timer_period;
  u16                          timer_counter;
  private_NesAPU_LengthCounter length;
  bool                         enabled : 1;
  bool                         control : 1;
  bool                         reload_flag : 1;
} private_NesAPU_Triangle;

typedef struct {
  u16                          timer_period;
  u16                          timer_counter;
  u16                          shift_register;
  private_NesAPU_LengthCounter length;
  private_NesAPU_Envelope      envelope;
  bool                         enabled : 1;
  bool                         mode : 1;
} private_NesAPU_Noise;

typedef struct {
  u8   output_level;
  u8   sample_buffer;
  u8   shift_register;
  u8   bits_remaining;
  u8   rate_index;
  u16  timer_period;
  u16  timer_counter;
  u16  sample_address;
  u16  current_address;
  u16  sample_length;
  u16  bytes_remaining;
  u16  dma_addr;
  u8   dma_val;
  u8   dma_delay;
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

typedef struct {
  private_NesAPU_FrameMode mode;
  u32                      cycle;
  u8                       reset_delay;
  bool                     irq_inhibit : 1;
  bool                     irq_pending : 1;
  bool                     reset_pending : 1;
} private_NesAPU_FrameCounter;

typedef struct {
  u8 p1;
  u8 p2;
  u8 t;
  u8 n;
  u8 d;
} private_NesAPU_Mixer;

typedef struct NesAPU {
  GlobalMemory               *memory;
  NesRegion                   region;
  private_NesAPU_RegionTiming timing;
  private_NesAPU_Pulse        pulse1;
  private_NesAPU_Pulse        pulse2;
  private_NesAPU_Triangle     triangle;
  private_NesAPU_Noise        noise;
  private_NesAPU_DMC          dmc;
  private_NesAPU_FrameCounter frame_counter;
  private_NesAPU_Mixer        mixer;
  f64                         high_pass_input;
  f64                         high_pass_output;
  f64                         low_pass_output;
  f64                         audio_output;
  bool                        even_cycle : 1;
  bool                        apu_enabled : 1;
} NesAPU;

NesAPU *NesAPU_new(GlobalMemory *memory);
void    NesAPU_change_region(NesAPU *apu, NesRegion region);
void    NesAPU_soft_reset(NesAPU *apu);
void    NesAPU_reset(NesAPU *apu);
void    NesAPU_tick(NesAPU *apu);
u8      NesAPU_read_status(NesAPU *apu);
void    NesAPU_write_status(NesAPU *apu, u8 val);
void    NesAPU_write_frame_counter(NesAPU *apu, u8 val);
void    NesAPU_write_register(NesAPU *apu, u8 reg, u8 val);
f64     NesAPU_generate_sample(NesAPU *apu);

#endif

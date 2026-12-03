#ifndef APU_H
#define APU_H

#include "types.h"

typedef struct NesAPU {
  GlobalMemory *memory;
  NesRegion     region;

  struct apu_sample_pieces {
    u8 pulse1;
    u8 pulse2;
    u8 triangle;
    u8 noise;
    u8 dmc;
  } sample_pieces;
} NesAPU;

NesAPU *NesAPU_new(GlobalMemory *memory);
void    NesAPU_change_region(NesAPU *apu, NesRegion region);
void    NesAPU_tick(NesAPU *apu);

u8   NesAPU_read_status(NesAPU *apu);
void NesAPU_write_status(NesAPU *apu, u8 val);
void NesAPU_write_frame_counter(NesAPU *apu, u8 val);
void NesAPU_write_register(NesAPU *apu, u8 reg, u8 val);

f64 NesAPU_generate_sample(NesAPU *apu);

#endif
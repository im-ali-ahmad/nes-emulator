#ifndef PPU_H
#define PPU_H

#include "types.h"

typedef struct NesPPU {
  u8 primary_oam[256];
  u8 secondary_oam[32];

  u64 steps;

  GlobalMemory *memory;
  ReadMemory    read;
  WriteMemory   write;

  raw_frame framebuffer;

  u16 dot;
  u16 scanline;

  u8 last_bus;

  u8 control;
  u8 mask;
  u8 status;
  u8 oam_addr;
  u8 oam_data;

  u16 v;
  u16 t;
  u8  fine_x;
  u8  write_toggle;

  u8 read_buffer;

  u16 bg_pattern_shift_low;
  u16 bg_pattern_shift_high;
  u16 bg_attribute_shift_low;
  u16 bg_attribute_shift_high;

  u8 next_tile_id;
  u8 next_tile_attribute;
  u8 next_tile_pattern_low;
  u8 next_tile_pattern_high;

  u8 sprite_count;
  u8 sprite_indices[8];

  u8 sprite_pattern_low[8];
  u8 sprite_pattern_high[8];
  u8 sprite_x_counter[8];
  u8 sprite_attributes[8];

  bool vblank : 1;
  bool sprite_zero_hit : 1;
  bool sprite_overflow : 1;
  bool odd_frame : 1;
  bool rendering_enabled : 1;
  bool nmi_output : 1;
  bool nmi_occurred : 1;
  bool frame_ready : 1;
} NesPPU;

void private_NesPPU_tick_NTSC(NesPPU *ppu);
void private_NesPPU_tick_PAL(NesPPU *ppu);
void private_NesPPU_tick_DENDY(NesPPU *ppu);

void private_NesPPU_write(NesPPU *ppu, u16 addr, u8 val);
u8   private_NesPPU_read(NesPPU *ppu, u16 addr);

bool private_NesPPU_rendering(NesPPU *p);
void private_NesPPU_update_nmi(NesPPU *p);
void private_NesPPU_increment_x(NesPPU *p);
void private_NesPPU_increment_y(NesPPU *p);
void private_NesPPU_increment_v(NesPPU *p);

NesPPU *NesPPU_new(GlobalMemory *memory, ReadMemory read, WriteMemory write);
void    NesPPU_reset(NesPPU *ppu);
void    NesPPU_write_register(NesPPU *ppu, u8 reg, u8 val);
void    NesPPU_read_register(NesPPU *ppu, u8 reg, u8 *val);
void    NesPPU_tick(NesPPU *ppu, NesRegion region);

#endif
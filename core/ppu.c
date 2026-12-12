#include "cartridge/cartridge.h"
#include "mmu.h"

#include <string.h>

enum PALConstants {
  PAL_SCANLINES         = 312,
  PAL_PRERENDER         = 311,
  PAL_VBLANK            = 241,
  PAL_OAM_REFRESH_FIRST = 265,
  PAL_OAM_REFRESH_LAST  = 310,
} PALConstants;

enum NTSCConstants {
  NTSC_SCANLINES = 262,
  NTSC_PRERENDER = 261,
  NTSC_VBLANK    = 241,
} NTSCConstants;

enum DendyConstants {
  DENDY_SCANLINES = 312,
  DENDY_PRERENDER = 311,
  DENDY_VBLANK    = 291,
} DendyConstants;

enum NESConstants {
  SCREEN_WIDTH      = 256,
  SCREEN_HEIGHT     = 240,
  OAM_SPRITES       = 64,
  SECONDARY_SPRITES = 8,
} NESConstants;

NesPPU *NesPPU_new(GlobalMemory *memory, ReadMemory read, WriteMemory write) {
  NesPPU *ppu = (NesPPU *)calloc(1, sizeof(NesPPU));
  if (ppu) {
    ppu->memory = memory;
    ppu->read   = read;
    ppu->write  = write;
  }

  return ppu;
}

void NesPPU_reset(NesPPU *ppu) {
  if (!ppu) {
    return;
  }

  GlobalMemory *memory = ppu->memory;
  ReadMemory    read   = ppu->read;
  WriteMemory   write  = ppu->write;

  memset(ppu, 0, sizeof(NesPPU));
  ppu->memory = memory;
  ppu->read   = read;
  ppu->write  = write;
}

static inline u32 io_decay_period(NesRegion region) {
  return region == NTSC ? 3221591 : 3192205;
}

static inline void io_bus_tick(NesPPU *p) {
  for (u8 i = 0; i < 8; i++) {
    if (p->io_bus_decay[i] && --p->io_bus_decay[i] == 0) {
      p->last_bus &= (u8) ~(1u << i);
    }
  }
}

static inline void
io_bus_drive(NesPPU *p, u8 value, u8 mask, NesRegion region) {
  u32 decay = io_decay_period(region);

  p->last_bus = (p->last_bus & (u8)~mask) | (value & mask);

  for (u8 i = 0; i < 8; i++) {
    if (mask & (1u << i)) {
      p->io_bus_decay[i] = (value & (1u << i)) ? decay : 0;
    }
  }
}

static inline void write(NesPPU *p, u16 addr, u8 val) {
  p->last_bus_ppu = val;
  if (addr < 0x3F00) {
    p->address_bus = addr & 0x3FFF;
    Cartridge_ppu_bus_tick(p->memory->cartridge, p->address_bus);
  }

  p->write(p->memory, addr, val);
}

static inline u8 read(NesPPU *p, u16 addr) {
  if (addr < 0x3F00) {
    p->address_bus = addr & 0x3FFF;
    Cartridge_ppu_bus_tick(p->memory->cartridge, p->address_bus);
  }

  p->read(p->memory, addr, &p->last_bus_ppu);
  return p->last_bus_ppu;
}

static inline u16 pre_render_scanline(NesRegion region) {
  return region == NTSC ? NTSC_PRERENDER : PAL_PRERENDER;
}

static inline bool rendering_enabled(const NesPPU *p) {
  return (p->mask & 0x18) != 0;
}

static inline bool rendering_scanline(const NesPPU *p, NesRegion region) {
  return p->scanline < SCREEN_HEIGHT ||
         p->scanline == pre_render_scanline(region);
}

static inline bool rendering_active(const NesPPU *p, NesRegion region) {
  return rendering_enabled(p) && rendering_scanline(p, region);
}

static inline bool oam_rendering_period(const NesPPU *p, NesRegion region) {
  return rendering_active(p, region) && p->dot >= 1 && p->dot <= 320;
}

static inline void update_nmi(NesPPU *p) {
  p->nmi_output = p->vblank && !p->nmi_delay && (p->control & 0x80);
}

static inline void increment_x(NesPPU *p) {
  if ((p->v & 0x001F) == 31) {
    p->v &= ~0x001F;
    p->v ^= 0x0400;
  } else {
    p->v++;
  }
}

static inline void increment_y(NesPPU *p) {
  if ((p->v & 0x7000) != 0x7000) {
    p->v += 0x1000;
  } else {
    p->v &= ~0x7000;

    u16 y = (p->v & 0x03E0) >> 5;

    if (y == 29) {
      y = 0;
      p->v ^= 0x0800;
    } else if (y == 31) {
      y = 0;
    } else {
      y++;
    }

    p->v = (p->v & ~0x03E0) | (y << 5);
  }
}

static inline void increment_v(NesPPU *p, NesRegion region) {
  if (rendering_active(p, region)) {
    increment_x(p);
    increment_y(p);
  } else {
    p->v += (p->control & 0x04) ? 32 : 1;
    p->v &= 0x7FFF;
  }
}

void NesPPU_write_register(NesPPU *p, u8 reg, u8 val, NesRegion region) {
  io_bus_drive(p, val, 0xFF, region);

  switch (reg & 7) {
    case 0:
      if (p->vblank && !(p->control & 0x80) && (val & 0x80)) {
        p->nmi_delay = 1;
      } else if (!(val & 0x80)) {
        p->nmi_delay = 0;
      }
      p->control = val;
      p->t       = (p->t & 0xF3FF) | ((val & 0x03) << 10);
      update_nmi(p);
      break;

    case 1:
      p->mask              = val;
      p->rendering_enabled = (val & 0x18) != 0;
      break;

    case 3:
      p->oam_addr = val;
      break;

    case 4:
      if (oam_rendering_period(p, region)) {
        p->oam_data = val;
        p->oam_bus  = val;
        p->oam_addr += 4;
      } else {
        p->primary_oam[p->oam_addr++] = val;
        p->oam_data                   = val;
      }
      break;

    case 5:
      if (!p->write_toggle) {
        p->fine_x       = val & 7;
        p->t            = (p->t & 0x7FE0) | (val >> 3);
        p->write_toggle = true;
      } else {
        p->t = (p->t & 0x0C1F) | ((val & 0x07) << 12) | ((val & 0xF8) << 2);
        p->write_toggle = false;
      }
      break;

    case 6:
      if (!p->write_toggle) {
        p->t            = (p->t & 0x00FF) | ((val & 0x3F) << 8);
        p->write_toggle = true;
      } else {
        p->t            = (p->t & 0x7F00) | val;
        p->v            = p->t;
        p->write_toggle = false;
        Cartridge_ppu_bus_tick(p->memory->cartridge, p->v & 0x3FFF);
      }
      break;

    case 7:
      Cartridge_ppu_bus_tick(p->memory->cartridge, p->v & 0x3FFF);
      write(p, p->v & 0x3FFF, val);
      increment_v(p, region);
      Cartridge_ppu_bus_tick(p->memory->cartridge, p->v & 0x3FFF);
      break;

    default:
      break;
  }
}

void NesPPU_read_register(NesPPU *p, u8 reg, u8 *val, NesRegion region) {
  switch (reg & 7) {
    case 2:
      *val = (p->status & 0xE0) | (p->last_bus & 0x1F);

      p->vblank       = false;
      p->nmi_occurred = false;
      p->nmi_delay    = 0;
      p->status &= 0x7F;
      p->write_toggle = false;

      if (
        p->scanline == (region == DENDY ? DENDY_VBLANK : 241) && p->dot == 0
      ) {
        p->suppress_vblank = true;
      }

      update_nmi(p);

      io_bus_drive(p, *val, 0xE0, region);
      break;

    case 4:
      if (oam_rendering_period(p, region)) {
        *val = p->oam_bus;
      } else {
        *val = p->primary_oam[p->oam_addr];

        if ((p->oam_addr & 3) == 2) {
          *val &= 0xE3;
        }
      }

      io_bus_drive(p, *val, 0xFF, region);
      break;

    case 7: {
      u16 addr = p->v & 0x3FFF;
      Cartridge_ppu_bus_tick(p->memory->cartridge, addr);

      bool consecutive = (p->last_2007_read_step != 0) &&
                         ((p->steps - p->last_2007_read_step) <= 3);

      if (consecutive && (p->steps - p->first_2007_bus_step) <= 3) {
        *val = p->last_2007_read_val;
        io_bus_drive(p, *val, addr >= 0x3F00 ? 0x3F : 0xFF, region);
        p->last_2007_read_step = p->steps;
        break;
      }

      if (!consecutive) {
        p->first_2007_bus_step = p->steps;
      }

      if (addr >= 0x3F00) {
        u8 palette     = read(p, addr);
        *val           = (palette & 0x3F) | (p->last_bus & 0xC0);
        p->read_buffer = read(p, (addr - 0x1000) & 0x3FFF);
      } else {
        *val           = p->read_buffer;
        p->read_buffer = read(p, addr);
      }

      p->last_2007_read_val  = *val;
      p->last_2007_read_step = p->steps;

      io_bus_drive(p, *val, addr >= 0x3F00 ? 0x3F : 0xFF, region);
      increment_v(p, region);
      Cartridge_ppu_bus_tick(p->memory->cartridge, p->v & 0x3FFF);
      break;
    }

    default:
      *val = p->last_bus;
      break;
  }
}

static inline u16 sprite_target_scanline(const NesPPU *p, NesRegion region) {
  return p->scanline == (region == PAL     ? PAL_PRERENDER
                         : region == DENDY ? DENDY_PRERENDER
                                           : NTSC_PRERENDER)
           ? 0
           : p->scanline + 1;
}

static inline bool rendering_line(const NesPPU *p, NesRegion region) {
  return rendering_active(p, region);
}

static inline bool sprite_in_range(const NesPPU *p, u8 y, NesRegion region) {
  u16 row    = (u16)(sprite_target_scanline(p, region) - ((u16)y + 1));
  u16 height = (p->control & 0x20) ? 16 : 8;

  return row < height;
}

static inline u8 reverse_bits(u8 value) {
  value = (u8)(((value & 0x55) << 1) | ((value >> 1) & 0x55));
  value = (u8)(((value & 0x33) << 2) | ((value >> 2) & 0x33));
  return (u8)((value << 4) | (value >> 4));
}

static inline void shift_background(NesPPU *p) {
  p->bg_pattern_shift_low <<= 1;
  p->bg_pattern_shift_high <<= 1;
  p->bg_attribute_shift_low <<= 1;
  p->bg_attribute_shift_high <<= 1;
}

static inline void load_background_shifters(NesPPU *p) {
  p->bg_pattern_shift_low =
    (p->bg_pattern_shift_low & 0xFF00) | p->next_tile_pattern_low;

  p->bg_pattern_shift_high =
    (p->bg_pattern_shift_high & 0xFF00) | p->next_tile_pattern_high;

  p->bg_attribute_shift_low = (p->bg_attribute_shift_low & 0xFF00) |
                              ((p->next_tile_attribute & 1) ? 0xFF : 0);

  p->bg_attribute_shift_high = (p->bg_attribute_shift_high & 0xFF00) |
                               ((p->next_tile_attribute & 2) ? 0xFF : 0);
}

static inline void fetch_background(NesPPU *p) {
  u16 address;

  switch (p->dot & 7) {
    case 1:
      p->next_tile_id = read(p, (u16)(0x2000 | (p->v & 0x0FFF)));
      break;

    case 3:
      address = (u16)(0x23C0 | (p->v & 0x0C00) | ((p->v >> 4) & 0x38) |
                      ((p->v >> 2) & 0x07));

      p->next_tile_attribute = read(p, address);

      if (p->v & 0x0040) {
        p->next_tile_attribute >>= 4;
      }

      if (p->v & 0x0002) {
        p->next_tile_attribute >>= 2;
      }

      p->next_tile_attribute &= 0x03;
      break;

    case 5:
      address = (u16)(((p->control & 0x10) ? 0x1000 : 0) +
                      (u16)p->next_tile_id * 16 + ((p->v >> 12) & 7));

      p->next_tile_pattern_low = read(p, address);
      break;

    case 7:
      address = (u16)(((p->control & 0x10) ? 0x1000 : 0) +
                      (u16)p->next_tile_id * 16 + ((p->v >> 12) & 7) + 8);

      p->next_tile_pattern_high = read(p, address);
      break;

    case 0:
      load_background_shifters(p);
      increment_x(p);
      break;
  }
}

static inline u16 sprite_pattern_address(
  const NesPPU *p, u8 slot, bool high_plane, NesRegion region
) {
  u8 y          = p->secondary_oam[slot * 4];
  u8 tile       = p->secondary_oam[slot * 4 + 1];
  u8 attributes = p->secondary_oam[slot * 4 + 2];

  u8 row = (u8)(sprite_target_scanline(p, region) - ((u16)y + 1));

  if (attributes & 0x80) {
    row = ((p->control & 0x20) ? 15 : 7) - row;
  }

  u16 address;

  if (p->control & 0x20) {
    address = (u16)(((tile & 1) << 12) | ((tile & 0xFE) << 4));

    if (row & 8) {
      address += 16;
    }

    address += row & 7;
  } else {
    address =
      (u16)(((p->control & 0x08) ? 0x1000 : 0) + (u16)tile * 16 + (row & 7));
  }

  return (u16)(address + (high_plane ? 8 : 0));
}

static inline void fetch_sprites(NesPPU *p, NesRegion region) {
  u8 slot  = (u8)((p->dot - 257) >> 3);
  u8 phase = (u8)((p->dot - 257) & 7);

  u16 address;

  if (phase == 0) {
    p->sprite_fetch_y = p->secondary_oam[slot * 4];

    p->sprite_fetch_tile = p->secondary_oam[slot * 4 + 1];

    p->sprite_fetch_attributes = p->secondary_oam[slot * 4 + 2];

    p->sprite_fetch_x = p->secondary_oam[slot * 4 + 3];

    p->sprite_x_counter[slot] = p->sprite_fetch_x;

    p->sprite_attributes[slot] = p->sprite_fetch_attributes;

    p->sprite_pattern_low[slot]  = 0;
    p->sprite_pattern_high[slot] = 0;
  }

  if (phase == 0 || phase == 2) {
    read(p, (u16)(0x2000 | (p->v & 0x0FFF)));
  }

  if (phase == 4) {
    address = sprite_pattern_address(p, slot, false, region);

    p->sprite_fetch_address = address;
    p->sprite_fetch_low     = read(p, address);

    if (p->sprite_fetch_attributes & 0x40) {
      p->sprite_fetch_low = reverse_bits(p->sprite_fetch_low);
    }

    p->sprite_pattern_low[slot] = p->sprite_fetch_low;
  }

  if (phase == 6) {
    address = sprite_pattern_address(p, slot, true, region);

    p->sprite_fetch_high = read(p, address);

    if (p->sprite_fetch_attributes & 0x40) {
      p->sprite_fetch_high = reverse_bits(p->sprite_fetch_high);
    }

    p->sprite_pattern_high[slot] = p->sprite_fetch_high;
  }
}

static inline void evaluate_sprites(NesPPU *p, NesRegion region) {
  if (p->dot <= 64) {
    if (!(p->dot & 1)) {
      u8 index = (u8)((p->dot >> 1) - 1);

      p->secondary_oam[index] = 0xFF;
      p->oam_bus              = 0xFF;
    }

    return;
  }

  if (p->dot == 65) {
    p->eval_n            = 0;
    p->eval_m            = 0;
    p->eval_latch        = 0xFF;
    p->eval_sec_addr     = 0;
    p->eval_sprite_count = 0;

    p->eval_copying       = false;
    p->eval_overflow_mode = false;
    p->eval_done          = false;
    p->eval_sprite_zero   = false;
    p->sprite_zero_next   = false;
  }

  if (p->eval_done) {
    return;
  }

  if (p->dot & 1) {
    if (p->eval_n >= OAM_SPRITES) {
      p->eval_done = true;
      return;
    }

    u16 address = (u16)(p->eval_n * 4 + p->eval_m);

    p->oam_bus    = p->primary_oam[address];
    p->eval_latch = p->oam_bus;

    return;
  }

  if (!p->eval_overflow_mode) {
    if (!p->eval_copying) {
      if (!sprite_in_range(p, p->eval_latch, region)) {
        p->eval_n++;

        if (p->eval_n >= OAM_SPRITES) {
          p->eval_done = true;
        }

        return;
      }

      p->eval_copying = true;
      p->eval_m       = 1;

      p->secondary_oam[p->eval_sec_addr++] = p->eval_latch;

      p->next_sprite_indices[p->eval_sprite_count] = p->eval_n;

      p->eval_sprite_zero = (p->eval_n == 0);
      p->sprite_zero_next = p->eval_sprite_zero;

      return;
    }

    p->secondary_oam[p->eval_sec_addr++] = p->eval_latch;

    p->eval_m++;

    if (p->eval_m == 4) {
      p->eval_m = 0;
      p->eval_n++;
      p->eval_sprite_count++;
      p->eval_copying = false;

      if (p->eval_sprite_count == SECONDARY_SPRITES) {
        p->eval_overflow_mode = true;
      }

      if (p->eval_n >= OAM_SPRITES) {
        p->eval_done = true;
      }
    }

    return;
  }

  if (sprite_in_range(p, p->eval_latch, region)) {
    p->status |= 0x20;
    p->sprite_overflow = true;

    p->eval_m = (u8)((p->eval_m + 1) & 3);
    if (p->eval_m == 0) {
      p->eval_n++;
    }
  } else {
    p->eval_n++;
    p->eval_m = (u8)((p->eval_m + 1) & 3);
  }

  if (p->eval_n >= OAM_SPRITES) {
    p->eval_done = true;
  }
}

static inline void render_pixel(NesPPU *p) {
  u16  x             = p->dot - 1;
  u16  y             = p->scanline;
  bool sprite_output = (p->mask & 0x10) && (x >= 8 || (p->mask & 0x04));

  u8 bg_pixel   = 0;
  u8 bg_palette = 0;

  u8 sprite_pixel      = 0;
  u8 sprite_palette    = 0;
  u8 sprite_attributes = 0;
  u8 sprite_index      = 0xFF;

  if ((p->mask & 0x08) && (x >= 8 || (p->mask & 0x02))) {
    u16 mux = (u16)(0x8000 >> p->fine_x);

    bg_pixel = (u8)(((p->bg_pattern_shift_low & mux) != 0) |
                    (((p->bg_pattern_shift_high & mux) != 0) << 1));

    bg_palette = (u8)(((p->bg_attribute_shift_low & mux) != 0) |
                      (((p->bg_attribute_shift_high & mux) != 0) << 1));
  }

  if (p->rendering_enabled) {
    for (u8 i = 0; i < p->sprite_count; i++) {
      if (p->sprite_x_counter[i]) {
        p->sprite_x_counter[i]--;
        continue;
      }

      u8 pixel = (u8)(((p->sprite_pattern_low[i] & 0x80) != 0) |
                      (((p->sprite_pattern_high[i] & 0x80) != 0) << 1));

      p->sprite_pattern_low[i] <<= 1;
      p->sprite_pattern_high[i] <<= 1;

      if (pixel && !sprite_pixel && sprite_output) {
        sprite_pixel = pixel;

        sprite_palette = p->sprite_attributes[i] & 0x03;

        sprite_attributes = p->sprite_attributes[i];

        sprite_index = p->sprite_indices[i];
      }
    }
  }

  p->bg_pixel   = bg_pixel;
  p->bg_palette = bg_palette;

  p->sprite_pixel   = sprite_pixel;
  p->sprite_palette = sprite_palette;

  p->sprite_priority = (sprite_attributes >> 5) & 1;

  if (
    bg_pixel && sprite_pixel && sprite_index == 0 && x != 255 &&
    (p->mask & 0x18) == 0x18 && (x >= 8 || (p->mask & 0x06) == 0x06)
  ) {
    p->sprite_zero_hit = true;
    p->status |= 0x40;
  }

  u16 palette_address;

  if (sprite_pixel && (!bg_pixel || !(sprite_attributes & 0x20))) {
    palette_address = (u16)(0x3F10 + sprite_palette * 4 + sprite_pixel);
  } else if (bg_pixel) {
    palette_address = (u16)(0x3F00 + bg_palette * 4 + bg_pixel);
  } else {
    palette_address = 0x3F00;
  }

  u8 color = read(p, palette_address) & 0x3F;

  if (p->mask & 0x01) {
    color &= 0x30;
  }

  p->framebuffer[y * SCREEN_WIDTH + x] = color;
}

static inline void clear_sprite_status(NesPPU *p) {
  p->sprite_zero_hit = false;
  p->sprite_overflow = false;
  p->status &= 0x1F;
}

static inline void copy_horizontal_scroll(NesPPU *p) {
  p->v = (u16)((p->v & 0x7BE0) | (p->t & 0x041F));
}

static inline void copy_vertical_scroll(NesPPU *p) {
  p->v = (u16)((p->v & 0x041F) | (p->t & 0x7BE0));
}

static inline void load_sprite_indices(NesPPU *p) {
  p->sprite_count = p->eval_sprite_count;

  for (u8 i = 0; i < p->sprite_count; i++) {
    p->sprite_indices[i] = p->next_sprite_indices[i];
  }
}

static inline void background_pipeline(NesPPU *p, NesRegion region) {
  if ((p->dot >= 1 && p->dot <= 256) || (p->dot >= 321 && p->dot <= 336)) {
    shift_background(p);
    fetch_background(p);
  }

  if (p->dot == 256) {
    increment_y(p);
  }

  if (p->dot == 257) {
    load_background_shifters(p);
    copy_horizontal_scroll(p);
    load_sprite_indices(p);
  }

  if (
    p->scanline == (region == PAL     ? PAL_PRERENDER
                    : region == DENDY ? DENDY_PRERENDER
                                      : NTSC_PRERENDER) &&
    p->dot >= 280 && p->dot <= 304
  ) {
    copy_vertical_scroll(p);
  }

  if (p->dot == 337 || p->dot == 339) {
    read(p, (u16)(0x2000 | (p->v & 0x0FFF)));
  }
}

static inline void sprite_pipeline(NesPPU *p, NesRegion region) {
  if (p->dot >= 1 && p->dot <= 256) {
    evaluate_sprites(p, region);
    return;
  }

  if (p->dot >= 257 && p->dot <= 320) {
    fetch_sprites(p, region);

    if (p->dot == 257) {
      p->oam_addr = 0;
    }

    return;
  }
}

void NesPPU_tick(NesPPU *p, NesRegion region) {
  io_bus_tick(p);

  u16 prerender;
  u16 vblank;
  u16 scanlines;

  switch (region) {
    case NTSC:
      prerender = NTSC_PRERENDER;
      vblank    = NTSC_VBLANK;
      scanlines = NTSC_SCANLINES;
      break;

    case PAL:
      prerender = PAL_PRERENDER;
      vblank    = PAL_VBLANK;
      scanlines = PAL_SCANLINES;
      break;

    case DENDY:
      prerender = DENDY_PRERENDER;
      vblank    = DENDY_VBLANK;
      scanlines = DENDY_SCANLINES;
      break;
  }

  if (!p->steps) {
    p->scanline = prerender;
    p->dot      = 0;
  }

  p->steps++;

  if (p->nmi_delay) {
    p->nmi_delay--;

    if (!p->nmi_delay) {
      update_nmi(p);
    }
  }

  if (p->scanline == vblank && p->dot == 0) {
    if (!p->suppress_vblank) {
      p->vblank = true;
      p->status |= 0x80;
      p->nmi_occurred = true;
      p->nmi_delay    = 2;
    }

    p->suppress_vblank = false;
    update_nmi(p);
  }

  if (p->scanline == prerender && p->dot == 0) {
    p->vblank       = false;
    p->nmi_occurred = false;
    p->nmi_delay    = 0;

    clear_sprite_status(p);

    p->suppress_vblank = false;

    update_nmi(p);
  }

  p->rendering_enabled = (p->mask & 0x18) != 0;

  const bool skip_rendering = p->odd_skip_pipe2;

  p->odd_skip_pipe2 = p->odd_skip_pipe1;
  p->odd_skip_pipe1 = p->rendering_enabled;

  if (
    region == PAL && p->rendering_enabled &&
    p->scanline >= PAL_OAM_REFRESH_FIRST &&
    p->scanline <= PAL_OAM_REFRESH_LAST && p->dot != 0 && (p->dot & 1)
  ) {
    p->oam_bus = p->primary_oam[p->oam_addr];
    p->oam_addr++;
  }

  if (p->scanline < SCREEN_HEIGHT && p->dot >= 1 && p->dot <= SCREEN_WIDTH) {
    render_pixel(p);

    if (p->dot == SCREEN_WIDTH && p->scanline == SCREEN_HEIGHT - 1) {
      p->frame_ready = true;
    }
  }

  if (rendering_line(p, region)) {
    background_pipeline(p, region);
    sprite_pipeline(p, region);
  }

  if (
    region == NTSC && p->scanline == prerender && p->dot == 339 &&
    p->odd_frame && skip_rendering
  ) {
    p->dot       = 0;
    p->scanline  = 0;
    p->odd_frame = !p->odd_frame;
    return;
  }

  if (p->dot == 340) {
    p->dot = 0;
    p->scanline++;

    if (p->scanline == scanlines) {
      p->scanline  = 0;
      p->odd_frame = !p->odd_frame;
    }
  } else {
    p->dot++;
  }
}

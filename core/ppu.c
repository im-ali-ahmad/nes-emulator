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

void private_NesPPU_write(NesPPU *p, u16 addr, u8 val) {
  p->last_bus = val;
  p->write(p->memory, addr, val);
}

u8 private_NesPPU_read(NesPPU *p, u16 addr) {
  p->read(p->memory, addr, &p->last_bus);
  return p->last_bus;
}

bool private_NesPPU_rendering(NesPPU *p) {
  u16 pre_render;

  switch (p->memory->cartridge->region) {
    case NTSC:
      pre_render = 261;
      break;

    case PAL:
      pre_render = 311;
      break;

    case DENDY:
      pre_render = 311;
      break;
  }

  return (p->mask & 0x18) &&
         ((p->scanline < 240) || (p->scanline == pre_render)) &&
         (p->dot >= 1 && p->dot <= 336);
}

void private_NesPPU_update_nmi(NesPPU *p) {
  p->nmi_output = p->nmi_occurred && !p->nmi_delay && (p->control & 0x80);
}

void private_NesPPU_increment_x(NesPPU *p) {
  if ((p->v & 0x001F) == 31) {
    p->v &= ~0x001F;
    p->v ^= 0x0400;
  } else {
    p->v++;
  }
}

void private_NesPPU_increment_y(NesPPU *p) {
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

#define write private_NesPPU_write
#define read private_NesPPU_read
#define rendering private_NesPPU_rendering
#define update_nmi private_NesPPU_update_nmi
#define increment_x private_NesPPU_increment_x
#define increment_y private_NesPPU_increment_y
#define increment_v private_NesPPU_increment_v

void private_NesPPU_increment_v(NesPPU *p) {
  if (rendering(p)) {
    increment_x(p);
    increment_y(p);
  } else {
    p->v += (p->control & 0x04) ? 32 : 1;
    p->v &= 0x7FFF;
  }
}

void NesPPU_write_register(NesPPU *p, u8 reg, u8 val) {
  p->last_bus = val;

  switch (reg & 7) {
    case 0:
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
      if (rendering(p)) {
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
      }
      break;

    case 7:
      write(p, p->v & 0x3FFF, val);
      increment_v(p);
      break;

    default:
      break;
  }
}

void NesPPU_read_register(NesPPU *p, u8 reg, u8 *val) {
  switch (reg & 7) {
    case 2:
      *val = (p->status & 0xE0) | (p->last_bus & 0x1F);

      p->vblank       = false;
      p->nmi_occurred = false;
      p->nmi_delay    = 0;
      p->status &= 0x7F;
      p->write_toggle = false;

      if (p->scanline == 241 && p->dot <= 1) {
        p->suppress_vblank = true;
      }

      update_nmi(p);

      p->last_bus = *val;
      break;

    case 4:
      if (rendering(p)) {
        *val = p->oam_bus;
      } else {
        *val = p->primary_oam[p->oam_addr];
      }

      p->last_bus = *val;
      break;

    case 7: {
      u16 addr = p->v & 0x3FFF;

      if (addr >= 0x3F00) {
        u8 palette     = read(p, addr);
        *val           = (palette & 0x3F) | (p->last_bus & 0xC0);
        p->read_buffer = read(p, (addr - 0x1000) & 0x3FFF);
      } else {
        *val           = p->read_buffer;
        p->read_buffer = read(p, addr);
      }

      p->last_bus = *val;
      increment_v(p);
      break;
    }

    default:
      *val = p->last_bus;
      break;
  }
}

void NesPPU_tick(NesPPU *ppu, NesRegion region) {
  switch (region) {
    case NTSC:
      private_NesPPU_tick_NTSC(ppu);
      break;

    case PAL:
      private_NesPPU_tick_PAL(ppu);
      break;

    case DENDY:
      private_NesPPU_tick_DENDY(ppu);
      break;
  }
}

static u16 sprite_target_scanline(const NesPPU *p) {
  return p->scanline == (p->memory->cartridge->region == PAL ? PAL_PRERENDER
                         : p->memory->cartridge->region == DENDY
                           ? DENDY_PRERENDER
                           : NTSC_PRERENDER)
           ? 0
           : p->scanline + 1;
}

static bool rendering_line(const NesPPU *p) {
  return p->rendering_enabled &&
         (p->scanline < SCREEN_HEIGHT ||
          p->scanline == (p->memory->cartridge->region == PAL ? PAL_PRERENDER
                          : p->memory->cartridge->region == DENDY
                            ? DENDY_PRERENDER
                            : NTSC_PRERENDER));
}

static bool sprite_in_range(const NesPPU *p, u8 y) {
  i32 target = sprite_target_scanline(p);
  i32 row    = target - ((i32)y + 1);
  i32 height = (p->control & 0x20) ? 16 : 8;

  return row >= 0 && row < height;
}

static u8 reverse_bits(u8 value) {
  value = (u8)(((value & 0x55) << 1) | ((value >> 1) & 0x55));

  value = (u8)(((value & 0x33) << 2) | ((value >> 2) & 0x33));

  return (u8)((value << 4) | (value >> 4));
}

static void shift_background(NesPPU *p) {
  p->bg_pattern_shift_low <<= 1;
  p->bg_pattern_shift_high <<= 1;
  p->bg_attribute_shift_low <<= 1;
  p->bg_attribute_shift_high <<= 1;
}

static void load_background_shifters(NesPPU *p) {
  p->bg_pattern_shift_low =
    (p->bg_pattern_shift_low & 0xFF00) | p->next_tile_pattern_low;

  p->bg_pattern_shift_high =
    (p->bg_pattern_shift_high & 0xFF00) | p->next_tile_pattern_high;

  p->bg_attribute_shift_low = (p->bg_attribute_shift_low & 0xFF00) |
                              ((p->next_tile_attribute & 1) ? 0xFF : 0);

  p->bg_attribute_shift_high = (p->bg_attribute_shift_high & 0xFF00) |
                               ((p->next_tile_attribute & 2) ? 0xFF : 0);
}

static void fetch_background(NesPPU *p) {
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

static u16 sprite_pattern_address(const NesPPU *p, u8 slot, bool high_plane) {
  u8 y          = p->secondary_oam[slot * 4];
  u8 tile       = p->secondary_oam[slot * 4 + 1];
  u8 attributes = p->secondary_oam[slot * 4 + 2];

  i32 row = (i32)sprite_target_scanline(p) - ((i32)y + 1);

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

static void fetch_sprites(NesPPU *p) {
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
    address = sprite_pattern_address(p, slot, false);

    p->sprite_fetch_address = address;
    p->sprite_fetch_low     = read(p, address);

    if (p->sprite_fetch_attributes & 0x40) {
      p->sprite_fetch_low = reverse_bits(p->sprite_fetch_low);
    }

    p->sprite_pattern_low[slot] = p->sprite_fetch_low;
  }

  if (phase == 6) {
    address = sprite_pattern_address(p, slot, true);

    p->sprite_fetch_high = read(p, address);

    if (p->sprite_fetch_attributes & 0x40) {
      p->sprite_fetch_high = reverse_bits(p->sprite_fetch_high);
    }

    p->sprite_pattern_high[slot] = p->sprite_fetch_high;
  }
}

static void evaluate_sprites(NesPPU *p) {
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
      if (!sprite_in_range(p, p->eval_latch)) {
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

  if (sprite_in_range(p, p->eval_latch)) {
    p->status |= 0x20;
    p->sprite_overflow = true;

    p->eval_m = (u8)((p->eval_m + 1) & 3);
  }

  p->eval_n++;

  if (p->eval_n >= OAM_SPRITES) {
    p->eval_done = true;
  }
}

static void render_pixel(NesPPU *p) {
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

static void clear_sprite_status(NesPPU *p) {
  p->sprite_zero_hit = false;
  p->sprite_overflow = false;
  p->status &= 0x1F;
}

static void copy_horizontal_scroll(NesPPU *p) {
  p->v = (u16)((p->v & 0x7BE0) | (p->t & 0x041F));
}

static void copy_vertical_scroll(NesPPU *p) {
  p->v = (u16)((p->v & 0x041F) | (p->t & 0x7BE0));
}

static void load_sprite_indices(NesPPU *p) {
  p->sprite_count = p->eval_sprite_count;

  for (u8 i = 0; i < p->sprite_count; i++) {
    p->sprite_indices[i] = p->next_sprite_indices[i];
  }
}

static void background_pipeline(NesPPU *p) {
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

  if (p->scanline == (p->memory->cartridge->region == PAL ? PAL_PRERENDER
                         : p->memory->cartridge->region == DENDY
                           ? DENDY_PRERENDER
                           : NTSC_PRERENDER) && p->dot >= 280 && p->dot <= 304) {
    copy_vertical_scroll(p);
  }
}

static void sprite_pipeline(NesPPU *p) {
  if (p->dot >= 1 && p->dot <= 256) {
    evaluate_sprites(p);
    return;
  }

  if (p->dot >= 257 && p->dot <= 320) {
    fetch_sprites(p);

    if (p->dot == 257) {
      p->oam_addr = 0;
    }

    return;
  }

  if (p->dot == 337 || p->dot == 339) {
    read(p, (u16)(0x2000 | (p->v & 0x0FFF)));
  }
}

void private_NesPPU_tick_NTSC(NesPPU *p) {
  if (!p->steps) {
    p->scanline = NTSC_PRERENDER;
    p->dot      = 0;
  }

  p->steps++;

  if (p->nmi_delay) {
    p->nmi_delay--;

    if (!p->nmi_delay) {
      update_nmi(p);
    }
  }

  if (p->scanline == NTSC_VBLANK && p->dot == 1) {
    if (!p->suppress_vblank) {
      p->vblank = true;
      p->status |= 0x80;
      p->nmi_occurred = true;
      p->nmi_delay    = 2;
    }

    p->suppress_vblank = false;
    update_nmi(p);
  }

  if (p->scanline == NTSC_PRERENDER && p->dot == 1) {
    p->vblank       = false;
    p->nmi_occurred = false;
    p->nmi_delay    = 0;

    clear_sprite_status(p);

    p->suppress_vblank = false;

    update_nmi(p);
  }

  p->rendering_enabled = (p->mask & 0x18) != 0;

  if (p->scanline < SCREEN_HEIGHT && p->dot >= 1 && p->dot <= SCREEN_WIDTH) {
    render_pixel(p);

    if (p->dot == SCREEN_WIDTH && p->scanline == SCREEN_HEIGHT - 1) {
      p->frame_ready = true;
    }
  }

  if (rendering_line(p)) {
    background_pipeline(p);
    sprite_pipeline(p);
  }

  if (
    p->scanline == NTSC_PRERENDER && p->dot == 339 && p->odd_frame &&
    p->rendering_enabled
  ) {
    p->dot       = 0;
    p->scanline  = 0;
    p->odd_frame = false;
    return;
  }

  if (p->dot == 340) {
    p->dot = 0;
    p->scanline++;

    if (p->scanline == NTSC_SCANLINES) {
      p->scanline  = 0;
      p->odd_frame = !p->odd_frame;
    }
  } else {
    p->dot++;
  }
}

void private_NesPPU_tick_DENDY(NesPPU *p) {
  if (!p->steps) {
    p->scanline = DENDY_PRERENDER;
    p->dot      = 0;
  }

  p->steps++;
  if (p->nmi_delay) {
    p->nmi_delay--;
    if (!p->nmi_delay) {
      update_nmi(p);
    }
  }

  if (p->scanline == DENDY_VBLANK && p->dot == 1) {
    if (!p->suppress_vblank) {
      p->vblank = true;
      p->status |= 0x80;
      p->nmi_occurred = true;
      p->nmi_delay    = 2;
    }

    p->suppress_vblank = false;
    update_nmi(p);
  }

  if (p->scanline == DENDY_PRERENDER && p->dot == 1) {
    p->vblank       = false;
    p->nmi_occurred = false;
    p->nmi_delay    = 0;
    clear_sprite_status(p);
    p->suppress_vblank = false;
    update_nmi(p);
  }

  p->rendering_enabled = (p->mask & 0x18) != 0;
  if (p->scanline < SCREEN_HEIGHT && p->dot >= 1 && p->dot <= SCREEN_WIDTH) {
    render_pixel(p);
    if (p->dot == SCREEN_WIDTH && p->scanline == SCREEN_HEIGHT - 1) {
      p->frame_ready = true;
    }
  }

  if (rendering_line(p)) {
    background_pipeline(p);
    sprite_pipeline(p);
  }

  if (p->dot == 340) {
    p->dot = 0;
    p->scanline++;
    if (p->scanline == DENDY_SCANLINES) {
      p->scanline  = 0;
      p->odd_frame = !p->odd_frame;
    }

  } else {
    p->dot++;
  }
}

void private_NesPPU_tick_PAL(NesPPU *p) {
  if (!p->steps) {
    p->scanline = PAL_PRERENDER;
    p->dot      = 0;
  }

  p->steps++;

  if (p->nmi_delay) {
    p->nmi_delay--;

    if (!p->nmi_delay) {
      update_nmi(p);
    }
  }

  if (p->scanline == PAL_VBLANK && p->dot == 1) {
    if (!p->suppress_vblank) {
      p->vblank = true;
      p->status |= 0x80;
      p->nmi_occurred = true;
      p->nmi_delay    = 2;
    }

    p->suppress_vblank = false;
    update_nmi(p);
  }

  if (p->scanline == PAL_PRERENDER && p->dot == 1) {
    p->vblank       = false;
    p->nmi_occurred = false;
    p->nmi_delay    = 0;

    clear_sprite_status(p);

    p->suppress_vblank = false;

    update_nmi(p);
  }

  p->rendering_enabled = (p->mask & 0x18) != 0;

  if (p->rendering_enabled) {
    if (
      p->scanline < PAL_OAM_REFRESH_FIRST || p->scanline > PAL_OAM_REFRESH_LAST
    ) {
      return;
    }

    if (p->dot == 0 || !(p->dot & 1)) {
      return;
    }

    p->oam_bus = p->primary_oam[p->oam_addr];
    p->oam_addr++;
  }

  if (p->scanline < SCREEN_HEIGHT && p->dot >= 1 && p->dot <= SCREEN_WIDTH) {
    render_pixel(p);

    if (p->dot == SCREEN_WIDTH && p->scanline == SCREEN_HEIGHT - 1) {
      p->frame_ready = true;
    }
  }

  if (rendering_line(p)) {
    background_pipeline(p);
    sprite_pipeline(p);
  }

  if (p->dot == 340) {
    p->dot = 0;
    p->scanline++;

    if (p->scanline == PAL_SCANLINES) {
      p->scanline  = 0;
      p->odd_frame = !p->odd_frame;
    }
  } else {
    p->dot++;
  }
}

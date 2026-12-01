
#include "../ppu.h"

#define write private_NesPPU_write
#define read private_NesPPU_read
#define rendering private_NesPPU_rendering
#define update_nmi private_NesPPU_update_nmi
#define increment_x private_NesPPU_increment_x
#define increment_y private_NesPPU_increment_y
#define increment_v private_NesPPU_increment_v

static inline u16
sprite_pattern_address(NesPPU *p, u8 y, u8 tile, u8 attributes, u8 row) {
  u8 height = (p->control & 0x20) ? 16 : 8;

  row &= height - 1;

  if (attributes & 0x80) {
    row = height - 1 - row;
  }

  if (height == 16) {
    u16 address = (tile & 1) << 12;
    tile &= 0xFE;

    if (row >= 8) {
      tile++;
      row -= 8;
    }

    return address | ((u16)tile << 4) | row;
  }

  return ((p->control & 0x08) ? 0x1000 : 0) | ((u16)tile << 4) | row;
}

static inline void shift_background(NesPPU *p) {
  p->bg_pattern_shift_low <<= 1;
  p->bg_pattern_shift_high <<= 1;
  p->bg_attribute_shift_low <<= 1;
  p->bg_attribute_shift_high <<= 1;
}

static inline void load_background(NesPPU *p) {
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

  switch ((p->dot - 1) & 7) {
    case 0:
      load_background(p);
      p->next_tile_id = read(p, 0x2000 | (p->v & 0x0FFF));
      break;

    case 2:
      address =
        0x23C0 | (p->v & 0x0C00) | ((p->v >> 4) & 0x38) | ((p->v >> 2) & 7);

      p->next_tile_attribute = read(p, address);

      if (p->v & 0x0040) {
        p->next_tile_attribute >>= 4;
      }

      if (p->v & 0x0002) {
        p->next_tile_attribute >>= 2;
      }

      p->next_tile_attribute &= 3;
      break;

    case 4:
      address = ((p->control & 0x10) ? 0x1000 : 0) |
                ((u16)p->next_tile_id << 4) | ((p->v >> 12) & 7);

      p->next_tile_pattern_low = read(p, address);
      break;

    case 6:
      address = ((p->control & 0x10) ? 0x1000 : 0) |
                ((u16)p->next_tile_id << 4) | ((p->v >> 12) & 7) | 8;

      p->next_tile_pattern_high = read(p, address);
      break;

    case 7:
      increment_x(p);
      break;
  }
}

static inline void evaluate_sprites(NesPPU *p) {
  u8 target = p->scanline == 261 ? 0 : (u8)(p->scanline + 1);
  u8 height = (p->control & 0x20) ? 16 : 8;

  if (p->dot <= 64) {
    if (p->dot & 1) {
      p->oam_bus = 0xFF;
    } else {
      p->secondary_oam[(p->dot >> 1) - 1] = 0xFF;

      if (p->dot == 64) {
        p->eval_n             = 0;
        p->eval_m             = 0;
        p->eval_sec_addr      = 0;
        p->eval_sprite_count  = 0;
        p->eval_done          = false;
        p->eval_copying       = false;
        p->eval_overflow_mode = false;
        p->eval_sprite_zero   = false;
      }
    }

    return;
  }

  if (p->dot > 256 || p->eval_done) {
    return;
  }

  if (p->dot & 1) {
    if (p->eval_n < 64) {
      p->eval_latch = p->primary_oam[p->eval_n * 4 + p->eval_m];
      p->oam_bus    = p->eval_latch;
    } else {
      p->eval_latch = 0xFF;
    }

    return;
  }

  if (p->eval_n >= 64) {
    p->eval_done = true;
    return;
  }

  if (p->eval_sec_addr < 32) {
    if (p->eval_m == 0) {
      u8 row = (u8)(target - p->eval_latch - 1);

      if (row < height) {
        p->secondary_oam[p->eval_sec_addr++] = p->eval_latch;
        p->eval_copying                      = true;

        if (p->eval_n == 0) {
          p->eval_sprite_zero = true;
        }

        p->eval_m = 1;
      } else {
        p->eval_n++;
      }
    } else {
      p->secondary_oam[p->eval_sec_addr++] = p->eval_latch;
      p->eval_m++;

      if (p->eval_m == 4) {
        p->eval_m = 0;
        p->eval_n++;
        p->eval_sprite_count++;
      }
    }
  } else {
    u8 row = (u8)(target - p->eval_latch - 1);

    if (row < height) {
      p->sprite_overflow = true;
      p->status |= 0x20;
      p->eval_m = (p->eval_m + 1) & 3;
    }

    p->eval_n++;
  }
}

static inline void fetch_sprites(NesPPU *p) {
  u8 slot  = (p->dot - 257) >> 3;
  u8 phase = (p->dot - 257) & 7;

  if (slot >= 8) {
    return;
  }

  if (phase == 0) {
    p->sprite_pattern_low[slot]  = 0;
    p->sprite_pattern_high[slot] = 0;
    p->sprite_x_counter[slot]    = 0xFF;
    p->sprite_attributes[slot]   = 0xFF;
    p->sprite_indices[slot]      = 0xFF;
  }

  if (phase == 1) {
    p->sprite_fetch_y          = p->secondary_oam[slot * 4];
    p->sprite_fetch_tile       = p->secondary_oam[slot * 4 + 1];
    p->sprite_fetch_attributes = p->secondary_oam[slot * 4 + 2];
    p->sprite_fetch_x          = p->secondary_oam[slot * 4 + 3];

    p->sprite_x_counter[slot]  = p->sprite_fetch_x;
    p->sprite_attributes[slot] = p->sprite_fetch_attributes;
    p->sprite_indices[slot]    = slot;
  }

  if (phase == 4) {
    u8 target = p->scanline == 261 ? 0 : (u8)(p->scanline + 1);
    u8 row    = (u8)(target - p->sprite_fetch_y - 1);

    u16 address = sprite_pattern_address(
      p,
      p->sprite_fetch_y,
      p->sprite_fetch_tile,
      p->sprite_fetch_attributes,
      row
    );

    p->sprite_fetch_address = address;
    p->sprite_fetch_low     = read(p, address);
  }

  if (phase == 6) {
    p->sprite_fetch_high = read(p, p->sprite_fetch_address + 8);

    if (p->sprite_fetch_attributes & 0x40) {
      u8 value            = p->sprite_fetch_low;
      value               = (value & 0xF0) >> 4 | (value & 0x0F) << 4;
      value               = (value & 0xCC) >> 2 | (value & 0x33) << 2;
      p->sprite_fetch_low = (value & 0xAA) >> 1 | (value & 0x55) << 1;

      value                = p->sprite_fetch_high;
      value                = (value & 0xF0) >> 4 | (value & 0x0F) << 4;
      value                = (value & 0xCC) >> 2 | (value & 0x33) << 2;
      p->sprite_fetch_high = (value & 0xAA) >> 1 | (value & 0x55) << 1;
    }

    p->sprite_pattern_low[slot]  = p->sprite_fetch_low;
    p->sprite_pattern_high[slot] = p->sprite_fetch_high;
  }
}

static inline void render_pixel(NesPPU *p) {
  if (p->dot < 1 || p->dot > 256 || p->scanline >= 240) {
    return;
  }

  u8 x          = p->dot - 1;
  u8 bg         = 0;
  u8 bg_palette = 0;

  if ((p->mask & 0x08) && (x >= 8 || (p->mask & 0x02))) {
    u16 mask = 0x8000 >> p->fine_x;

    bg = ((p->bg_pattern_shift_low & mask) != 0) |
         (((p->bg_pattern_shift_high & mask) != 0) << 1);

    bg_palette = ((p->bg_attribute_shift_low & mask) != 0) |
                 (((p->bg_attribute_shift_high & mask) != 0) << 1);
  }

  u8   sprite          = 0;
  u8   sprite_palette  = 0;
  u8   sprite_priority = 0;
  bool sprite_zero     = false;

  if ((p->mask & 0x10) && (x >= 8 || (p->mask & 0x04))) {
    for (u8 i = 0; i < p->sprite_count; i++) {
      if (p->sprite_x_counter[i]) {
        continue;
      }

      u8 pixel = ((p->sprite_pattern_low[i] & 0x80) != 0) |
                 (((p->sprite_pattern_high[i] & 0x80) != 0) << 1);

      if (!pixel) {
        continue;
      }

      sprite          = pixel;
      sprite_palette  = p->sprite_attributes[i] & 3;
      sprite_priority = (p->sprite_attributes[i] >> 5) & 1;
      sprite_zero     = p->sprite_indices[i] == 0;
      break;
    }
  }

  u8 color;

  if (bg && sprite) {
    if (sprite_zero && x != 255 && (p->mask & 0x18) == 0x18) {
      p->sprite_zero_hit = true;
      p->status |= 0x40;
    }

    if (sprite_priority) {
      color = read(p, 0x3F00 + bg_palette * 4 + bg);
    } else {
      color = read(p, 0x3F10 + sprite_palette * 4 + sprite);
    }
  } else if (sprite) {
    color = read(p, 0x3F10 + sprite_palette * 4 + sprite);
  } else if (bg) {
    color = read(p, 0x3F00 + bg_palette * 4 + bg);
  } else {
    color = read(p, 0x3F00);
  }

  if (p->mask & 1) {
    color &= 0x30;
  }

  p->framebuffer[p->scanline * 256 + x] = color & 0x3F;

  p->bg_pixel        = bg;
  p->bg_palette      = bg_palette;
  p->sprite_pixel    = sprite;
  p->sprite_palette  = sprite_palette;
  p->sprite_priority = sprite_priority;
}

void private_NesPPU_tick_NTSC(NesPPU *p) {
  bool active = rendering(p);

  p->steps++;

  if (p->scanline == 241 && p->dot == 1) {
    if (!p->suppress_vblank) {
      p->vblank       = true;
      p->nmi_occurred = true;
      p->status |= 0x80;
      update_nmi(p);
    }

    p->frame_ready = true;
  }

  if (p->scanline == 261 && p->dot == 1) {
    p->vblank          = false;
    p->sprite_zero_hit = false;
    p->sprite_overflow = false;
    p->nmi_occurred    = false;
    p->status &= 0x1F;
    p->suppress_vblank = false;
    update_nmi(p);
  }

  if (p->scanline < 240 && p->dot >= 1 && p->dot <= 256) {
    render_pixel(p);
  }

  if (active) {
    if ((p->dot >= 1 && p->dot <= 256) || (p->dot >= 321 && p->dot <= 336)) {
      shift_background(p);
      fetch_background(p);
    }

    if (p->dot >= 1 && p->dot <= 256) {
      evaluate_sprites(p);
    }

    if (p->dot >= 257 && p->dot <= 320) {
      fetch_sprites(p);
    }

    if (p->dot == 256) {
      increment_y(p);
    }

    if (p->dot == 257) {
      load_background(p);
      p->v = (p->v & ~0x041F) | (p->t & 0x041F);
    }

    if (p->scanline == 261 && p->dot >= 280 && p->dot <= 304) {
      p->v = (p->v & ~0x7BE0) | (p->t & 0x7BE0);
    }

    if (p->dot == 337 || p->dot == 339) {
      read(p, 0x2000 | (p->v & 0x0FFF));
    }
  }

  if (p->dot == 257) {
    p->oam_addr = 0;
  }

  if (p->scanline < 240 && p->dot == 320) {
    p->sprite_count = p->eval_sprite_count > 8 ? 8 : p->eval_sprite_count;

    for (u8 i = 0; i < 8; i++) {
      if (i >= p->sprite_count) {
        p->sprite_pattern_low[i]  = 0;
        p->sprite_pattern_high[i] = 0;
      }
    }
  }

  for (u8 i = 0; i < p->sprite_count; i++) {
    if (p->dot >= 1 && p->dot <= 256) {
      if (p->sprite_x_counter[i]) {
        p->sprite_x_counter[i]--;
      } else {
        p->sprite_pattern_low[i] <<= 1;
        p->sprite_pattern_high[i] <<= 1;
      }
    }
  }

  p->suppress_vblank = false;

  if (p->scanline == 261 && p->dot == 339 && p->odd_frame && active) {
    p->dot         = 0;
    p->scanline    = 0;
    p->odd_frame   = !p->odd_frame;
    p->frame_ready = true;
    return;
  }

  if (++p->dot > 340) {
    p->dot = 0;

    if (++p->scanline > 261) {
      p->scanline  = 0;
      p->odd_frame = !p->odd_frame;
    }
  }
}

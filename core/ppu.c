#include "mmu.h"

#include <string.h>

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
  p->nmi_output =
    p->nmi_occurred && !p->nmi_delay && (p->control & 0x80);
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
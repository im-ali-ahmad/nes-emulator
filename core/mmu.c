#include "mmu.h"

#include <string.h>

static const u8 powerup_palette[32] = {
  0x09, 0x01, 0x00, 0x01, 0x00, 0x02, 0x02, 0x0D, 0x08, 0x10, 0x08,
  0x24, 0x00, 0x00, 0x04, 0x2C, 0x09, 0x01, 0x34, 0x03, 0x00, 0x04,
  0x00, 0x14, 0x08, 0x3A, 0x00, 0x02, 0x00, 0x20, 0x2C, 0x08,
};

static void read_cpu(GlobalMemory *m, u16 addr, u8 *val) {
  if (addr <= 0x1FFF) {
    *val = m->cpu_ram[addr & 0x7FF];
  } else if (addr <= 0x3FFF) {
    NesPPU_read_register(
      m->ppu, (addr - 0x2000) & 7, val, m->cartridge->region
    );
  } else if (addr == 0x4015) {
    *val = (NesAPU_read_status(m->apu) & ~0x20) | (m->cpu->last_bus & 0x20);
  } else if (addr == 0x4016 || addr == 0x4017) {
    u8 i = addr - 0x4016;
    *val = (m->cpu->last_bus & 0xE0) | (m->controllers[i][1] & 1);
    if (m->controllers[i][2]) {
      *val = (m->cpu->last_bus & 0xE0) | (m->controllers[i][0] & 1);
    } else if (m->cpu->steps - m->last_joy_read_step[i] > 1) {
      m->controllers[i][1] = (m->controllers[i][1] >> 1) | 0x80;
    }
    m->last_joy_read_step[i] = m->cpu->steps;
  } else if (addr >= 0x4020) {
    Cartridge_read_cpu(m->cartridge, addr, val);
  }
}

static void write_cpu(GlobalMemory *m, u16 addr, const u8 val) {
  if (addr <= 0x1FFF) {
    m->cpu_ram[addr & 0x7FF] = val;
  } else if (addr <= 0x3FFF) {
    bool nmi_output = m->ppu->nmi_output;
    NesPPU_write_register(
      m->ppu, (addr - 0x2000) & 7, val, m->cartridge->region
    );
    if (!nmi_output && m->ppu->nmi_output) {
      m->cpu->nmi_edge_deferred = true;
    }
  } else if (addr <= 0x4013) {
    NesAPU_write_register(m->apu, addr - 0x4000, val);
  } else if (addr == 0x4014) {
    m->cpu->oamdma_pending = true;
    m->cpu->oamdma_addr    = val << 8;
  } else if (addr == 0x4015) {
    NesAPU_write_status(m->apu, val);
  } else if (addr == 0x4016) {
    for (u8 i = 0; i < 2; i++) {
      u8 strobe = val & 1;
      if (m->controllers[i][2] && !strobe) {
        m->controllers[i][1] = m->controllers[i][0];
      }
      m->controllers[i][2] = strobe;
    }
  } else if (addr == 0x4017) {
    NesAPU_write_frame_counter(m->apu, val);
  } else if (addr >= 0x4020) {
    Cartridge_write_cpu(m->cartridge, addr, val);
  }
}

static inline void tick_ppu(GlobalMemory *m) {
  bool nmi_output = m->ppu->nmi_output;
  NesPPU_tick(m->ppu, m->cartridge->region);

  if (!nmi_output && m->ppu->nmi_output) {
    m->cpu->nmi_edge_deferred = true;
  }
  m->cpu->nmi_line = m->ppu->nmi_output;

  if (m->ppu->frame_ready) {
    m->ppu->frame_ready = false;
    m->on_frame_ready(m->emulator, m->ppu->framebuffer);
  }
}

static void clock(GlobalMemory *m) {
  Cartridge_cpu_step(m->cartridge);

  if (m->cpu->dmcdma_ready) {
    m->apu->dmc.dma_val   = m->cpu->dmcdma_val;
    m->apu->dmc.dma_ready = true;
    m->cpu->dmcdma_ready  = false;
  }

  NesAPU_tick(m->apu);

  m->cpu->dmcdma_pending = m->apu->dmc.dma_pending;
  m->cpu->dmcdma_addr    = m->apu->dmc.dma_addr;

  f64 current_sample = NesAPU_generate_sample(m->apu);
  f64 remaining      = 1.0;
  f64 phase          = m->audio_accum;

  while (phase + remaining >= m->steps_per_sample) {
    remaining -= m->steps_per_sample - phase;
    f64 fraction = 1.0 - remaining;
    f64 sample   = m->audio_previous_sample +
                   (current_sample - m->audio_previous_sample) * fraction;
    m->on_audio_ready(m->emulator, sample);
    phase = 0.0;
  }

  m->audio_accum           = phase + remaining;
  m->audio_previous_sample = current_sample;

  tick_ppu(m);
  tick_ppu(m);
  tick_ppu(m);

  if (m->cartridge->region == PAL) {
    if (++m->ppu_bursts == 5) {
      tick_ppu(m);
      m->ppu_bursts = 0;
    }
  }

  m->cpu->irq_line = Cartridge_irqLine(m->cartridge) ||
                     m->apu->frame_counter.irq_pending ||
                     m->apu->dmc.irq_pending;
}

static u16 mirror_nt(u16 addr, NesMirroring mirror) {
  addr = (addr - 0x2000) & 0xFFF;

  switch (mirror) {
    case HORIZONTAL:
      return (addr & 0x800) ? (addr & 0x3FF) + 0x400 : addr & 0x3FF;
    case VERTICAL:
      return addr & 0x7FF;
    case FOURSCREEN:
      return addr;
    case SINGLE0:
      return addr & 0x3FF;
    case SINGLE1:
      return (addr & 0x3FF) + 0x400;
  }
}

static inline u8 mirror_pal(u16 addr) {
  addr = (addr - 0x3F00) & 0x1F;

  switch (addr) {
    case 0x10:
    case 0x14:
    case 0x18:
    case 0x1C:
      return addr - 0x10;

    default:
      return addr;
  }
}

static void read_ppu(GlobalMemory *m, u16 addr, u8 *val) {
  addr &= 0x3FFF;

  if (addr < 0x2000) {
    Cartridge_read_ppu(m->cartridge, addr, val);
  } else if (addr < 0x3F00) {
    *val = m->ppu_ram[mirror_nt(addr, m->cartridge->mirror)];
  } else {
    *val = m->ppu_pal[mirror_pal(addr)];
  }
}

static void write_ppu(GlobalMemory *m, u16 addr, const u8 val) {
  addr &= 0x3FFF;

  if (addr < 0x2000) {
    Cartridge_write_ppu(m->cartridge, addr, val);
  } else if (addr < 0x3F00) {
    m->ppu_ram[mirror_nt(addr, m->cartridge->mirror)] = val;
  } else {
    m->ppu_pal[mirror_pal(addr)] = val & 0x3F;
  }
}

GlobalMemory *GlobalMemory_new(
  struct MainEmulator *emu,
  u16                  audio_rate,
  AudioCallback        on_audio_ready,
  FrameCallback        on_frame_ready
) {
  if (!(emu && audio_rate && on_audio_ready && on_frame_ready)) {
    return NULL;
  }

  GlobalMemory *mem = (GlobalMemory *)calloc(1, sizeof(GlobalMemory));

  if (mem) {
    mem->cpu       = NesCPU_new(mem, read_cpu, write_cpu, clock);
    mem->ppu       = NesPPU_new(mem, read_ppu, write_ppu);
    mem->apu       = NesAPU_new(mem);
    mem->emulator  = emu;
    mem->cartridge = NULL;

    mem->audio_rate     = audio_rate;
    mem->on_audio_ready = on_audio_ready;
    mem->on_frame_ready = on_frame_ready;

    memcpy(mem->ppu_pal, powerup_palette, sizeof(powerup_palette));

    if (!(mem->cpu && mem->ppu && mem->apu)) {
      goto fail;
    }

    return mem;
  }

  goto fail;

fail:
  GlobalMemory_dump(mem);
  return NULL;
}

static inline bool validate_memory(GlobalMemory *m) {
  return m && m->cpu && m->ppu && m->apu && m->emulator;
}

void GlobalMemory_load_NesCartridge(GlobalMemory *mem, NesCartridge *cart) {
  if (validate_memory(mem) && cart && mem->audio_rate) {
    if (mem->cartridge && mem->cartridge != cart) {
      NesCartridge_dump(mem->cartridge);
    }

    mem->cartridge = cart;
    NesAPU_change_region(mem->apu, cart->region);
    memset(mem->cpu_ram, 0, sizeof(mem->cpu_ram));
    memset(mem->ppu_ram, 0, sizeof(mem->ppu_ram));
    memcpy(mem->ppu_pal, powerup_palette, sizeof(powerup_palette));
    memset(mem->controllers, 0, sizeof(mem->controllers));
    memset(mem->last_joy_read_step, 0, sizeof(mem->last_joy_read_step));

    NesPPU_reset(mem->ppu);
    NesAPU_reset(mem->apu);

    NesCPU_power_on(mem->cpu);

    mem->audio_accum           = 0.0;
    mem->audio_previous_sample = 0.0;
    mem->ppu_bursts            = 0;

    f64 cpu_speed;
    switch (cart->region) {
      case NTSC:
        cpu_speed = 236250000.0 / 132.0;
        break;

      case PAL:
        cpu_speed = 26601712.5 / 16.0;
        break;

      case DENDY:
        cpu_speed = 26601712.5 / 15.0;
        break;
    }

    mem->steps_per_sample = cpu_speed / (f64)mem->audio_rate;
  }
}

bool GlobalMemory_soft_reset(GlobalMemory *mem) {
  if (!validate_memory(mem) || !mem->cartridge) {
    return false;
  }

  NesCPU_reset(mem->cpu);
  NesAPU_soft_reset(mem->apu);
  return true;
}

bool GlobalMemory_hard_reset(GlobalMemory *mem) {
  if (
    !validate_memory(mem) || !mem->cartridge ||
    !NesCartridge_reset_mapper(mem->cartridge)
  ) {
    return false;
  }

  memset(mem->cpu_ram, 0, sizeof(mem->cpu_ram));
  memset(mem->ppu_ram, 0, sizeof(mem->ppu_ram));
  memcpy(mem->ppu_pal, powerup_palette, sizeof(powerup_palette));
  memset(mem->controllers, 0, sizeof(mem->controllers));
  memset(mem->last_joy_read_step, 0, sizeof(mem->last_joy_read_step));
  if (mem->cartridge->prg.ram.content) {
    memset(
      mem->cartridge->prg.ram.content,
      0,
      mem->cartridge->prg.ram.qty
    );
  }
  if (mem->cartridge->chr.ram.content) {
    memset(
      mem->cartridge->chr.ram.content,
      0,
      mem->cartridge->chr.ram.qty
    );
  }

  NesCPU_power_on(mem->cpu);
  NesPPU_reset(mem->ppu);
  NesAPU_reset(mem->apu);

  mem->audio_accum           = 0.0;
  mem->audio_previous_sample = 0.0;
  mem->ppu_bursts            = 0;
  return true;
}

bool GlobalMemory_unload_NesCartridge(GlobalMemory *mem) {
  if (!validate_memory(mem)) {
    return false;
  }

  if (mem->cartridge) {
    NesCartridge_dump(mem->cartridge);
    mem->cartridge = NULL;
  }

  memset(mem->cpu_ram, 0, sizeof(mem->cpu_ram));
  memset(mem->ppu_ram, 0, sizeof(mem->ppu_ram));
  memcpy(mem->ppu_pal, powerup_palette, sizeof(powerup_palette));
  memset(mem->controllers, 0, sizeof(mem->controllers));
  memset(mem->last_joy_read_step, 0, sizeof(mem->last_joy_read_step));

  NesCPU_power_on(mem->cpu);
  NesPPU_reset(mem->ppu);
  NesAPU_reset(mem->apu);

  mem->audio_accum           = 0.0;
  mem->audio_previous_sample = 0.0;
  mem->steps_per_sample      = 0.0;
  mem->ppu_bursts            = 0;
  return true;
}

void GlobalMemory_dump(GlobalMemory *mem) {
  if (mem) {
    if (mem->cartridge) {
      NesCartridge_dump(mem->cartridge);
      mem->cartridge = NULL;
    }

    if (mem->cpu) {
      free(mem->cpu);
      mem->cpu = NULL;
    }

    if (mem->ppu) {
      free(mem->ppu);
      mem->ppu = NULL;
    }

    if (mem->apu) {
      free(mem->apu);
      mem->apu = NULL;
    }

    mem->emulator       = NULL;
    mem->on_audio_ready = NULL;
    mem->on_frame_ready = NULL;
    mem->audio_rate     = 0;
    free(mem);
  }
}

void GlobalMemory_run(GlobalMemory *mem) {
  if (validate_memory(mem) && mem->cartridge) {
    NesCPU_execute(mem->cpu);
  }
}

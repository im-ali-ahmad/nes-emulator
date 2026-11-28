#include "mmu.h"

static void read_cpu(GlobalMemory *m, u16 addr, u8 *val) {
	if (addr <= 0x1FFF) {
		*val = m->cpu_ram[addr & 0x7FF];
	} else if (addr <= 0x3FFF) {
		NesPPU_read_register(m->ppu, (addr - 0x2000) & 7, val);
	} else if (addr == 0x4015) { // APU STATUS
	} else if (addr == 0x4016 || addr == 0x4017) {
		*val = m->cpu->last_bus & 0xE0;
		u8 i = addr - 0x4016;
		if (m->controllers[i][2]) {
			*val |= (m->controllers[i][0] & 1);
		} else {
			*val |= (m->controllers[i][1] & 1);
			m->controllers[i][1] = (m->controllers[i][1] >> 1) | 0x80;
		}
	} else if (addr >= 0x4020) { // HANDLE CARTRIDGE
	}
}

static void write_cpu(GlobalMemory *m, u16 addr, const u8 val) {
	if (addr <= 0x1FFF) {
		m->cpu_ram[addr & 0x7FF] = val;
	} else if (addr <= 0x3FFF) {
		NesPPU_write_register(m->ppu, (addr - 0x2000) & 7, val);
	} else if (addr <= 0x4013) {
	} else if (addr == 0x4014) {
		m->cpu->oamdma_pending = true;
		m->cpu->oamdma_addr		 = val << 8;
	} else if (addr == 0x4015) { // APU STATUS
	} else if (addr == 0x4016) {
		for (u8 i = 0; i < 2; i++) {
			u8 strobe = val & 1;
			if (m->controllers[i][2] && !strobe) {
				m->controllers[i][1] = m->controllers[i][0];
			}
			m->controllers[i][2] = strobe;
		}
	} else if (addr == 0x4017) { // APU FRAME COUNTER
	} else if (addr >= 0x4020) { // CARTRIDGE
	}
}

static inline void tick_ppu(GlobalMemory *m) {
	NesPPU_tick(m->ppu, m->cartridge->region);
	bool line = m->ppu->nmi_output;
	if (line && !m->cpu->nmi_line)
		m->cpu->nmi_pending = true;
	m->cpu->nmi_line = line;
}

static void clock(GlobalMemory *m) {
	// TICK APU

	tick_ppu(m);
	tick_ppu(m);
	tick_ppu(m);

	if (++m->ppu_bursts == 5 && m->cartridge->region == PAL) {
		tick_ppu(m);
		m->ppu_bursts = 0;
	}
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

	if (addr >= 0x1FFF) { // HANDLE CARTRIDGE
	} else if (addr >= 0x3EFF) {
		*val = m->ppu_ram[mirror_nt(addr, m->cartridge->mirror)];
	} else {
		*val = m->ppu_pal[mirror_pal(addr)];
	}
}

static void write_ppu(GlobalMemory *m, u16 addr, const u8 val) {
	if (addr >= 0x1FFF) { // HANDLE CARTRIDGE
	} else if (addr >= 0x3EFF) {
		m->ppu_ram[mirror_nt(addr, m->cartridge->mirror)] = val;
	} else {
		m->ppu_pal[mirror_pal(addr)] = val & 0x3F;
	}
}

GlobalMemory *GlobalMemory_new(MainEmulator *emu) {
	if (!emu) {
		return NULL;
	}

	GlobalMemory *mem = (GlobalMemory *)calloc(1, sizeof(GlobalMemory));

	if (mem) {
		mem->cpu			 = NesCPU_new(mem, read_cpu, write_cpu, clock);
		mem->ppu			 = NesPPU_new(mem, read_ppu, write_ppu);
		mem->emulator	 = emu;
		mem->cartridge = NULL;

		if (!(mem->cpu && mem->ppu)) {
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
	return m && m->cpu && m->ppu && m->emulator;
}

void GlobalMemory_load_NesCartridge(GlobalMemory *mem, NesCartridge *cart) {
	if (validate_memory(mem) && cart) {
		mem->cartridge = cart;

		mem->cpu->steps = 0;
		NesPPU_reset(mem->ppu);
	}
}

void GlobalMemory_dump(GlobalMemory *mem) {
	if (validate_memory(mem)) {
		mem->cpu ? free(mem->cpu) : 0;
		mem->ppu ? free(mem->ppu) : 0;
		free(mem);
	}
}

void GlobalMemory_run(
	GlobalMemory *mem,
	u16						AUDIO_RATE,
	AudioCallback on_audio_ready,
	FrameCallback on_frame_ready
) {
	if (validate_memory(mem) && mem->cartridge) {
		NesCPU_execute(mem->cpu);
		// HANLDE APU

		if (mem->ppu->frame_ready) {
			mem->ppu->frame_ready = false;
			on_frame_ready(mem->emulator, mem->ppu->framebuffer);
		}
	}
}
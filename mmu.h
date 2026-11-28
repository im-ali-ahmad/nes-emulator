#ifndef MMU_H
#define MMU_H

#include "cartridge/cartridge.h"
#include "cpu/cpu.h"
#include "ppu.h"
#include "types.h"

typedef struct MainEmulator MainEmulator;

typedef struct GlobalMemory {
	MainEmulator *emulator;

	NesCPU			 *cpu;
	NesPPU			 *ppu;
	NesCartridge *cartridge;

	u8 cpu_ram[0x800];
	u8 ppu_ram[0x1000];
	u8 ppu_pal[0x20];

	u8 controllers[2][3];

	u8 ppu_bursts;
} GlobalMemory;

typedef void (*AudioCallback)(MainEmulator *emu, f64 sample);
typedef void (*FrameCallback)(MainEmulator *emu, frame framebuffer);

GlobalMemory *GlobalMemory_new(MainEmulator *emulator);
void GlobalMemory_load_NesCartridge(GlobalMemory *mem, NesCartridge *cart);
void GlobalMemory_dump(GlobalMemory *mem);

void GlobalMemory_run(
	GlobalMemory *mem,
	u16						AUDIO_RATE,
	AudioCallback on_audio_ready,
	FrameCallback on_frame_ready
);

#endif
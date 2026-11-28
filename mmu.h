#ifndef MMU_H
#define MMU_H

#include "cartridge/cartridge.h"
#include "cpu/cpu.h"
#include "ppu.h"
#include "types.h"

typedef struct MainEmulator MainEmulator;
typedef void (*AudioCallback)(MainEmulator *emu, f64 sample);
typedef void (*FrameCallback)(MainEmulator *emu, frame framebuffer);

typedef struct GlobalMemory {
	MainEmulator *emulator;

	NesCPU			 *cpu;
	NesPPU			 *ppu;
	NesCartridge *cartridge;

	AudioCallback on_audio_ready;
	FrameCallback on_frame_ready;

	u8 cpu_ram[0x800];
	u8 ppu_ram[0x1000];
	u8 ppu_pal[0x20];

	u8 controllers[2][3];

	f64 audio_accum;
	f64 steps_per_sample;
	u16 audio_rate;
	u8	ppu_bursts;
} GlobalMemory;

GlobalMemory *GlobalMemory_new(
	MainEmulator *emulator,
	u16						audio_rate,
	AudioCallback on_audio_ready,
	FrameCallback on_frame_ready
);

void GlobalMemory_load_NesCartridge(GlobalMemory *mem, NesCartridge *cart);
void GlobalMemory_dump(GlobalMemory *mem);
void GlobalMemory_run(GlobalMemory *mem);

#endif
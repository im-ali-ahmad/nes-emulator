#include "../ppu.h"

#define write private_NesPPU_write
#define read private_NesPPU_read

void private_NesPPU_tick_DENDY(NesPPU *p) {
	// FOR NOW, SIMPLY TICK NTSC
	private_NesPPU_tick_NTSC(p);
	// NEEDS CORRECT IMPLEMENTATION
}
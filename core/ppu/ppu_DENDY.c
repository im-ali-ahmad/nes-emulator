#include "../ppu.h"

#define write private_NesPPU_write
#define read private_NesPPU_read
#define rendering private_NesPPU_rendering
#define update_nmi private_NesPPU_update_nmi
#define increment_x private_NesPPU_increment_x
#define increment_y private_NesPPU_increment_y
#define increment_v private_NesPPU_increment_v

void private_NesPPU_tick_DENDY(NesPPU *p) {
  // FOR NOW, SIMPLY TICK NTSC
  private_NesPPU_tick_NTSC(p);
  // NEEDS CORRECT IMPLEMENTATION
}
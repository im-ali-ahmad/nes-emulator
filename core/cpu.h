#ifndef CPU_H
#define CPU_H

#include "types.h"

typedef void (*ClockMemory)(GlobalMemory *memory);

typedef enum NesCPUOAMDMAPhase {
  NES_CPU_OAM_DMA_IDLE,
  NES_CPU_OAM_DMA_HALT,
  NES_CPU_OAM_DMA_ALIGN,
  NES_CPU_OAM_DMA_GET,
  NES_CPU_OAM_DMA_PUT
} NesCPUOAMDMAPhase;

typedef enum NesCPUDMCDMAPhase {
  NES_CPU_DMC_DMA_IDLE,
  NES_CPU_DMC_DMA_HALT,
  NES_CPU_DMC_DMA_DUMMY,
  NES_CPU_DMC_DMA_ALIGN,
  NES_CPU_DMC_DMA_GET
} NesCPUDMCDMAPhase;

typedef struct NesCPU {
  u64 steps;
  u64 bus_cycles;

  GlobalMemory *memory;
  ReadMemory    read;
  WriteMemory   write;
  ClockMemory   clock;

  u16 pc;
  u8  sp;
  u8  a;
  u8  x;
  u8  y;
  u8  p;

  u8 last_bus;

  u16               oamdma_addr;
  u16               oamdma_index;
  u16               dmcdma_addr;
  u8                dmcdma_val;
  u8                oamdma_latch;
  NesCPUOAMDMAPhase oamdma_phase;
  NesCPUDMCDMAPhase dmcdma_phase;

  bool oamdma_pending : 1;
  bool oamdma_active : 1;
  bool dmcdma_pending : 1;
  bool dmcdma_active : 1;
  bool dmcdma_ready : 1;
  bool jammed : 1;
  bool halted : 1;

  bool nmi_line : 1;
  bool nmi_previous : 1;
  bool nmi_edge_detected : 1;
  bool nmi_edge_deferred : 1;
  bool nmi_pending : 1;
  bool irq_line_sampled : 1;
  bool irq_detector_pending : 1;
  bool irq_sampled : 1;
  bool irq_line : 1;
  bool interrupt_pending : 1;
  bool reset_pending : 1;
} NesCPU;

NesCPU *NesCPU_new(
  GlobalMemory *memory, ReadMemory read, WriteMemory write, ClockMemory clock
);
void NesCPU_power_on(NesCPU *cpu);
void NesCPU_reset(NesCPU *cpu);
void NesCPU_execute(NesCPU *cpu);

#endif

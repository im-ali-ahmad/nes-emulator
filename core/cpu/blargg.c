#include "cpu.h"

#include <stdio.h>
#include <stdlib.h>

const u8 PRG[] = {
#embed "../../assets/blargg/all_instr.prg"
};

_Static_assert(sizeof(PRG) == 0x40000, "Invalid PRG size");

static u8 RAM[0x800];
static u8 PRG_RAM[0x2000];

static u8 MMC1_SHIFT   = 0x10;
static u8 MMC1_CONTROL = 0x0C;
static u8 MMC1_CHR0;
static u8 MMC1_CHR1;
static u8 MMC1_PRG;

static u8 prg_bank(u16 addr) {
  u8 mode = (MMC1_CONTROL >> 2) & 3;

  if (mode < 2)
    return (MMC1_PRG & 0x0E) + (addr >= 0xC000);

  if (mode == 2)
    return addr < 0xC000 ? 0 : MMC1_PRG & 0x0F;

  return addr < 0xC000 ? MMC1_PRG & 0x0F : 0x0F;
}

static void read(GlobalMemory *_, u16 addr, u8 *val) {
  if (addr <= 0x1FFF) {
    *val = RAM[addr & 0x07FF];
  } else if (addr >= 0x6000 && addr <= 0x7FFF) {
    if (!(MMC1_PRG & 0x10))
      *val = PRG_RAM[addr & 0x1FFF];
  } else if (addr >= 0x8000) {
    u32 bank   = prg_bank(addr);
    u32 offset = bank * 0x4000 + (addr & 0x3FFF);
    *val       = PRG[offset];
  }
}

static void write(GlobalMemory *_, u16 addr, u8 val) {
  if (addr <= 0x1FFF) {
    RAM[addr & 0x07FF] = val;
  } else if (addr >= 0x6000 && addr <= 0x7FFF) {
    if (!(MMC1_PRG & 0x10))
      PRG_RAM[addr & 0x1FFF] = val;
  } else if (addr >= 0x8000) {
    if (val & 0x80) {
      MMC1_SHIFT = 0x10;
      MMC1_CONTROL |= 0x0C;
      return;
    }

    bool complete = MMC1_SHIFT & 1;
    MMC1_SHIFT    = (MMC1_SHIFT >> 1) | ((val & 1) << 4);

    if (complete) {
      switch ((addr >> 13) & 3) {
        case 0:
          MMC1_CONTROL = MMC1_SHIFT;
          break;
        case 1:
          MMC1_CHR0 = MMC1_SHIFT;
          break;
        case 2:
          MMC1_CHR1 = MMC1_SHIFT;
          break;
        case 3:
          MMC1_PRG = MMC1_SHIFT;
          break;
      }

      MMC1_SHIFT = 0x10;
    }
  }
}

static void clock(GlobalMemory *_) {}

static u8 peek(u16 addr) {
  u8 val = 0;
  read(NULL, addr, &val);
  return val;
}

static bool has_result(void) {
  return peek(0x6001) == 0xDE && peek(0x6002) == 0xB0 && peek(0x6003) == 0x61;
}

static void print_result(void) {
  for (u16 addr = 0x6004; addr < 0x8000; addr++) {
    u8 ch = peek(addr);

    if (!ch)
      break;

    putchar(ch);
  }

  putchar('\n');
}

int main(void) {
  NesCPU *cpu = NesCPU_new(NULL, read, write, clock);

  if (!cpu) {
    printf("Cannot initiate CPU.\n");
    return 1;
  }

  const u64 max_steps    = 100000000;
  u64       instructions = 0;

  while (instructions < max_steps) {
    NesCPU_execute(cpu);
    instructions++;

    if (!has_result())
      continue;

    u8 status = peek(0x6000);

    if (status == 0x80)
      continue;

    print_result();

    if (status == 0) {
      printf("\n== == == BLARGG RESULT PASSED == == ==\n");
      free(cpu);
      return 0;
    }

    printf("\nBLARGG TEST FAILED: %02X\n", status);
    free(cpu);
    return 1;
  }

  printf("BLARGG TEST TIMED OUT\n");
  printf("PC=%04X CYC=%llu\n", cpu->pc, (unsigned long long)cpu->steps);

  free(cpu);
  return 1;
}

/**
 * RUN THIS TEST
 *
 * Requires:
 * - assets/nestest/nestest.prg
 * - assets/nestest/result.bin
 *
 * - core/cpu.c
 *
 * Compile:
 * - clang -O3 -std=c23 -march=native nestest.c core/cpu.c -o nestest
 *
 * Runnning:
 * - ./nestest
 */

#include "core/cpu.h"

#include <stdio.h>
#include <stdlib.h>

const u8 PRG[] = {
#embed "assets/nestest/nestest.prg"
};

const u8 LOG_BIN[] = {
#embed "assets/nestest/result.bin"
};

static u8 RAM[0x800];

static void read(GlobalMemory *_, u16 addr, u8 *val) {
  if (addr <= 0x1FFF) {
    *val = RAM[addr & 0x7FF];
  } else if (addr >= 0x8000) {
    addr -= 0x8000;
    *val = PRG[addr & 0x3FFF];
  }
}

static u8 peek(NesCPU *c) {
  u8 val = c->last_bus;
  read(NULL, c->pc, &val);
  return val;
}

static void write(GlobalMemory *_, u16 addr, u8 val) {
  if (addr <= 0x1FFF) {
    RAM[addr & 0x7FF] = val;
  }
}

static void clock(GlobalMemory *_) {}

typedef struct NestestLog {
  u32 steps;
  u16 pc;
  u8  sp;
  u8  a;
  u8  x;
  u8  y;
  u8  p;
  u8  op;
} Log;

static Log LOG[8991];

static void initiate_log() {
  for (u16 i = 0; i < 8991; i++) {
    u32 s  = i * 12;
    LOG[i] = (Log){
      (LOG_BIN[s] << 24) | (LOG_BIN[s + 1] << 16) | (LOG_BIN[s + 2] << 8) |
        LOG_BIN[s + 3],
      (LOG_BIN[s + 4] << 8) | LOG_BIN[s + 5],
      LOG_BIN[s + 6],
      LOG_BIN[s + 7],
      LOG_BIN[s + 8],
      LOG_BIN[s + 9],
      LOG_BIN[s + 10],
      LOG_BIN[s + 11],
    };
  }
}

static bool matching(Log lhs, Log rhs) {
  return lhs.steps == rhs.steps && lhs.pc == rhs.pc && lhs.sp == rhs.sp &&
         lhs.a == rhs.a && lhs.x == rhs.x && lhs.y == rhs.y && lhs.p == rhs.p &&
         lhs.op == rhs.op;
}

int main() {
  initiate_log();
  NesCPU *cpu = NesCPU_new(NULL, read, write, clock);

  if (!cpu) {
    printf("Cannot initiate CPU.\n");
    return 1;
  }

  u8 last_op;
  for (u32 i = 0; i < 8991; i++) {
    NesCPU_execute(cpu);

    if (i == 0) {
      cpu->pc = 0xC000;
    }

    Log log = {
      cpu->steps,
      cpu->pc,
      cpu->sp,
      cpu->a,
      cpu->x,
      cpu->y,
      cpu->p,
      peek(cpu),
    };

    if (!matching(log, LOG[i])) {
      printf("Incorrect OPCode execution for opcode = %02X\n\n", last_op);
      printf(
        "Expected: PC=%04X OP=%02X A=%02X X=%02X Y=%02X SP=%02X P=%02X "
        "CYC=%u\n",
        LOG[i].pc,
        LOG[i].op,
        LOG[i].a,
        LOG[i].x,
        LOG[i].y,
        LOG[i].sp,
        LOG[i].p,
        LOG[i].steps
      );

      printf(
        "Real    : PC=%04X OP=%02X A=%02X X=%02X Y=%02X SP=%02X P=%02X "
        "CYC=%u\n",
        log.pc,
        log.op,
        log.a,
        log.x,
        log.y,
        log.sp,
        log.p,
        log.steps
      );
      return 1;
    }

    printf(
      "%04u: PC=%04X OP=%02X A=%02X X=%02X Y=%02X SP=%02X P=%02X CYC=%u\n",
      i + 1,
      log.pc,
      log.op,
      log.a,
      log.x,
      log.y,
      log.sp,
      log.p,
      log.steps
    );

    last_op = log.op;
  }

  printf("\n== == == NESTEST RESULT PASSED == == ==\n");
  free(cpu);
  return 0;
}

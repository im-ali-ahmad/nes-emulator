#ifndef MAPPER_HPP
#define MAPPER_HPP

#ifdef __cplusplus
extern "C" {
#endif

#include "../types.h"

typedef struct NesCartridge NesCartridge;

struct Mapper;
struct Mapper *Mapper_new(NesCartridge *cartridge, const char **error);

void Mapper_read_cpu(struct Mapper *mapper, u16 addr, u8 *val);
void Mapper_write_cpu(struct Mapper *mapper, u16 addr, u8 val);

void Mapper_read_ppu(struct Mapper *mapper, u16 addr, u8 *val);
void Mapper_write_ppu(struct Mapper *mapper, u16 addr, u8 val);
void Mapper_ppu_bus_tick(struct Mapper *mapper, u16 addr);

bool Mapper_irqLine(struct Mapper *mapper);
void Mapper_notifyScanline(struct Mapper *mapper);
void Mapper_latch(struct Mapper *mapper, u8 val);

void Mapper_cpu_step(struct Mapper *mapper);
void Mapper_dump(struct Mapper *mapper);

#ifdef __cplusplus
}
#endif

#endif

#include "mappers/axrom.cpp"
#include "mappers/base_mapper.hpp"
#include "mappers/cnrom.cpp"
#include "mappers/mmc1.cpp"
#include "mappers/mmc3.cpp"
#include "mappers/mmc5.cpp"
#include "mappers/nrom.cpp"
#include "mappers/unrom.cpp"
#include "mappers/vrc2a.cpp"

#include <stdio.h>

static class Mapper *cast(struct Mapper *mapper) {
  return reinterpret_cast<class Mapper *>(mapper);
}

struct Mapper *Mapper_new(NesCartridge *cartridge, const char **error) {
  switch (cartridge->mapper_id) {
    case 0x000:
      return (struct Mapper *)(new NROM(cartridge));

    case 0x001:
      return (struct Mapper *)(new MMC1(cartridge));

    case 0x002:
      return (struct Mapper *)(new UNROM(cartridge, cartridge->submapper_id));

    case 0x003:
      return (struct Mapper *)(new CNROM(cartridge, cartridge->submapper_id));

    case 0x004:
      return (struct Mapper *)(new MMC3(cartridge, cartridge->submapper_id));

    case 0x005:
      return (struct Mapper *)(new MMC5(cartridge, cartridge->submapper_id));

    case 0x007:
      return (struct Mapper *)(new AxROM(cartridge, cartridge->submapper_id));

    case 0x16:
      return (struct Mapper *)(new VRC2A(cartridge, cartridge->submapper_id));

    default:
      if (error) {
        static char error_buffer[64];
        snprintf(
          error_buffer,
          sizeof(error_buffer),
          "Mapper 0x%03X not supported.",
          cartridge->mapper_id
        );
        *error = error_buffer;
      }
      return NULL;
  }
}

void Mapper_read_cpu(struct Mapper *mapper, u16 addr, u8 *val) {
  cast(mapper)->read_cpu(addr, val);
}

void Mapper_write_cpu(struct Mapper *mapper, u16 addr, u8 val) {
  cast(mapper)->write_cpu(addr, val);
}

void Mapper_read_ppu(struct Mapper *mapper, u16 addr, u8 *val) {
  cast(mapper)->read_ppu(addr, val);
}

void Mapper_write_ppu(struct Mapper *mapper, u16 addr, u8 val) {
  cast(mapper)->write_ppu(addr, val);
}

void Mapper_ppu_bus_tick(struct Mapper *mapper, u16 addr) {
  cast(mapper)->ppu_bus_tick(addr);
}

bool Mapper_irqLine(struct Mapper *mapper) {
  return cast(mapper)->irqLine();
}

void Mapper_notifyScanline(struct Mapper *mapper) {
  cast(mapper)->notifyScanline();
}

void Mapper_latch(struct Mapper *mapper, u8 val) {
  cast(mapper)->latch(val);
}

void Mapper_cpu_step(struct Mapper *mapper) {
  cast(mapper)->cpu_step();
}

void Mapper_dump(struct Mapper *mapper) {
  delete cast(mapper);
}

#ifndef BASE_MAPPER_HPP
#define BASE_MAPPER_HPP

#include "../cartridge.h"

class Mapper {
protected:
  NesCartridge *cart;

  void change_mirror(NesMirroring mirror) {
    cart->mirror =
      cart->mirror == NesMirroring::FOURSCREEN ? cart->mirror : mirror;
  }

  static void
  read_memory(Memory ram, Memory nvram, size_t addr, size_t window, u8 *val) {
    size_t ram_size   = ram.content ? ram.qty : 0;
    size_t nvram_size = nvram.content ? nvram.qty : 0;
    size_t total      = ram_size + nvram_size;

    if (!total)
      return;

    addr %= total;

    if (addr < ram_size) {
      *val = ram.content[addr];
    } else {
      *val = nvram.content[addr - ram_size];
    }
  }

  static void
  write_memory(Memory ram, Memory nvram, size_t addr, size_t window, u8 val) {
    size_t ram_size   = ram.content ? ram.qty : 0;
    size_t nvram_size = nvram.content ? nvram.qty : 0;
    size_t total      = ram_size + nvram_size;

    if (!total)
      return;

    addr %= total;

    if (addr < ram_size) {
      ram.content[addr] = val;
    } else {
      nvram.content[addr - ram_size] = val;
    }
  }

public:
  Mapper(NesCartridge *cartridge)
      : cart(cartridge) {}

  virtual ~Mapper() = default;

  virtual void read_cpu(u16 addr, u8 *val) = 0;
  virtual void write_cpu(u16 addr, u8 val) = 0;

  virtual void read_ppu(u16 addr, u8 *val) = 0;
  virtual void write_ppu(u16 addr, u8 val) = 0;
  virtual void ppu_bus_tick(u16 addr) { (void)addr; }

  virtual bool irqLine()        = 0;
  virtual void notifyScanline() = 0;
  virtual void latch(u8 val)    = 0;

  virtual void cpu_step() = 0;
};

#endif

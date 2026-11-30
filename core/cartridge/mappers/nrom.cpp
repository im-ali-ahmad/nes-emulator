#ifndef NROM_CPP
#define NROM_CPP

#include "base_mapper.hpp"

class NROM : public Mapper {
  size_t prg_mask;

public:
  NROM(NesCartridge *cartridge)
      : Mapper(cartridge)
      , prg_mask(cartridge->prg.rom.qty - 1) {}

  ~NROM() override = default;

  void read_cpu(u16 addr, u8 *val) override {
    if (addr >= 0x8000) {
      *val = cart->prg.rom.content[addr & prg_mask];
      return;
    }

    if (addr >= 0x6000) {
      read_memory(cart->prg.ram, cart->prg.nvram, addr - 0x6000, 0x2000, val);
    }
  }

  void write_cpu(u16 addr, u8 val) override {
    if (addr >= 0x6000 && addr < 0x8000) {
      write_memory(cart->prg.ram, cart->prg.nvram, addr - 0x6000, 0x2000, val);
    }
  }

  void read_ppu(u16 addr, u8 *val) override {
    if (addr >= 0x2000)
      return;

    if (cart->chr.rom.content) {
      *val = cart->chr.rom.content[addr % cart->chr.rom.qty];
      return;
    }

    read_memory(cart->chr.ram, cart->chr.nvram, addr, 0x2000, val);
  }

  void write_ppu(u16 addr, u8 val) override {
    if (addr >= 0x2000)
      return;

    if (cart->chr.rom.content)
      return;

    write_memory(cart->chr.ram, cart->chr.nvram, addr, 0x2000, val);
  }

  bool irqLine() override { return false; }
  void notifyScanline() override {}
  void latch(u8 val) override {}

private:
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
};

#endif
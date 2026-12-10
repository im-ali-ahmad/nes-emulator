#ifndef UNROM_CPP
#define UNROM_CPP

#include "base_mapper.hpp"

class UNROM : public Mapper {
  size_t prg_bank_count;
  u8     bank_select;
  bool   bus_conflicts;

public:
  UNROM(NesCartridge *cartridge, u8 submapper)
      : Mapper(cartridge)
      , prg_bank_count(cartridge->prg.rom.qty / 0x4000)
      , bank_select(0)
      , bus_conflicts(submapper == 2) {}

  ~UNROM() override = default;

  void read_cpu(u16 addr, u8 *val) override {
    if (addr >= 0x8000) {
      *val = read_prg(addr);
      return;
    }

    if (addr >= 0x6000) {
      read_memory(&cart->prg.ram, &cart->prg.nvram, addr - 0x6000, 0x2000, val);
    }
  }

  void write_cpu(u16 addr, u8 val) override {
    if (addr >= 0x8000) {
      if (bus_conflicts) {
        val &= read_prg(addr);
      }

      bank_select = val;
      return;
    }

    if (addr >= 0x6000) {
      write_memory(
        &cart->prg.ram, &cart->prg.nvram, addr - 0x6000, 0x2000, val
      );
    }
  }

  void read_ppu(u16 addr, u8 *val) override {
    if (addr >= 0x2000) {
      return;
    }

    if (cart->chr.rom.content && cart->chr.rom.qty) {
      *val = cart->chr.rom.content[addr % cart->chr.rom.qty];
      return;
    }

    read_memory(&cart->chr.ram, &cart->chr.nvram, addr, 0x2000, val);
  }

  void write_ppu(u16 addr, u8 val) override {
    if (addr >= 0x2000) {
      return;
    }

    if (cart->chr.rom.content) {
      return;
    }

    write_memory(&cart->chr.ram, &cart->chr.nvram, addr, 0x2000, val);
  }

  bool irqLine() override { return false; }
  void notifyScanline() override {}
  void latch(u8 val) override {}
  void cpu_step() override {}

private:
  u8 read_prg(u16 addr) const {
    if (!prg_bank_count) {
      return 0xFF;
    }

    size_t bank =
      addr < 0xC000 ? bank_select % prg_bank_count : prg_bank_count - 1;

    size_t offset = bank * 0x4000 + (addr & 0x3FFF);

    return cart->prg.rom.content[offset];
  }

  static void
  read_memory(Memory *ram, Memory *nvram, size_t addr, size_t window, u8 *val) {
    size_t ram_size   = ram->content ? ram->qty : 0;
    size_t nvram_size = nvram->content ? nvram->qty : 0;
    size_t total      = ram_size + nvram_size;

    if (!total || !window) {
      return;
    }

    addr %= window;
    addr %= total;

    if (addr < ram_size) {
      *val = ram->content[addr];
    } else {
      *val = nvram->content[addr - ram_size];
    }
  }

  static void
  write_memory(Memory *ram, Memory *nvram, size_t addr, size_t window, u8 val) {
    size_t ram_size   = ram->content ? ram->qty : 0;
    size_t nvram_size = nvram->content ? nvram->qty : 0;
    size_t total      = ram_size + nvram_size;

    if (!total || !window) {
      return;
    }

    addr %= window;
    addr %= total;

    if (addr < ram_size) {
      ram->content[addr] = val;
    } else {
      nvram->content[addr - ram_size] = val;
    }
  }
};

#endif

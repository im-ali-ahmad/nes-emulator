#ifndef CNROM_CPP
#define CNROM_CPP

#include "base_mapper.hpp"

class CNROM : public Mapper {
  size_t prg_mask;
  size_t chr_banks;
  u8     chr_bank = 0;
  bool   bus_conflicts;

public:
  CNROM(NesCartridge *cartridge, u8 submapper)
      : Mapper(cartridge)
      , prg_mask(cartridge->prg.rom.qty - 1)
      , chr_banks(
          cartridge->chr.rom.qty > 0 ? cartridge->chr.rom.qty / 0x2000 : 1
        )
      , bus_conflicts(submapper != 1) {}

  ~CNROM() override = default;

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
    if (addr >= 0x8000) {
      u8 effective =
        bus_conflicts ? (val & cart->prg.rom.content[addr & prg_mask]) : val;
      chr_bank = effective % chr_banks;
      return;
    }

    if (addr >= 0x6000) {
      write_memory(cart->prg.ram, cart->prg.nvram, addr - 0x6000, 0x2000, val);
    }
  }

  void read_ppu(u16 addr, u8 *val) override {
    if (addr >= 0x2000)
      return;

    if (cart->chr.rom.content) {
      size_t offset = static_cast<size_t>(chr_bank) * 0x2000 + addr;
      *val          = cart->chr.rom.content[offset % cart->chr.rom.qty];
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
  void cpu_step() override {}
};

#endif

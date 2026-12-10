
#ifndef MMC1_CPP
#define MMC1_CPP

#include "base_mapper.hpp"

class MMC1 : public Mapper {
  u8 shift_register = 0x10;
  u8 control        = 0x0C;
  u8 chr_bank_0     = 0;
  u8 chr_bank_1     = 0;
  u8 prg_bank       = 0;

  u8 write_inhibit = 0;

  size_t prg_bank_count;
  size_t chr_bank_count;
  size_t prg_ram_bank_count;
  size_t chr_memory_size;
  size_t prg_ram_size;

  bool chr_is_ram;
  bool extended_prg;
  bool extended_ram;

  static constexpr size_t PRG_BANK_SIZE = 0x4000;
  static constexpr size_t CHR_BANK_SIZE = 0x1000;
  static constexpr size_t RAM_BANK_SIZE = 0x2000;

  size_t prg_outer_bank() const {
    return extended_prg ? ((chr_bank_0 >> 4) & 1) * 16 : 0;
  }

  size_t selected_prg_bank() const {
    return (prg_outer_bank() | (prg_bank & 0x0F)) % prg_bank_count;
  }

  size_t selected_ram_bank() const {
    if (!extended_ram || prg_ram_bank_count <= 1)
      return 0;

    return ((chr_bank_0 >> 2) & 3) % prg_ram_bank_count;
  }

  size_t selected_chr_bank(u16 addr) const {
    size_t bank;

    if (control & 0x10) {
      bank = addr < 0x1000 ? chr_bank_0 : chr_bank_1;
    } else {
      bank = (chr_bank_0 & 0x1E) + (addr >= 0x1000 ? 1 : 0);
    }

    if (extended_prg)
      bank &= 0x0F;

    return bank % chr_bank_count;
  }

  size_t chr_offset(u16 addr) const {
    return selected_chr_bank(addr) * CHR_BANK_SIZE + (addr & 0x0FFF);
  }

  size_t prg_offset(u16 addr) const {
    size_t bank = selected_prg_bank();

    switch ((control >> 2) & 3) {
      case 0:
      case 1:
        bank &= ~size_t(1);
        bank = (bank + (addr >= 0xC000 ? 1 : 0)) % prg_bank_count;
        break;

      case 2:
        bank = addr < 0xC000 ? prg_outer_bank() % prg_bank_count : bank;
        break;

      case 3:
        bank = addr < 0xC000
                 ? bank
                 : (prg_outer_bank() + prg_bank_count - 1) % prg_bank_count;
        break;
    }

    return bank * PRG_BANK_SIZE + (addr & 0x3FFF);
  }

  void update_mirroring() {
    switch (control & 3) {
      case 0:
        change_mirror(NesMirroring::SINGLE0);
        break;
      case 1:
        change_mirror(NesMirroring::SINGLE1);
        break;
      case 2:
        change_mirror(NesMirroring::VERTICAL);
        break;
      case 3:
        change_mirror(NesMirroring::HORIZONTAL);
        break;
    }
  }

  void write_register(u16 addr, u8 value) {
    if (value & 0x80) {
      shift_register = 0x10;
      control |= 0x0C;
      update_mirroring();
      return;
    }

    bool complete = shift_register & 1;

    shift_register >>= 1;
    shift_register |= (value & 1) << 4;

    if (!complete)
      return;

    u8 result = shift_register & 0x1F;

    switch ((addr >> 13) & 3) {
      case 0:
        control = result;
        update_mirroring();
        break;

      case 1:
        chr_bank_0 = result;
        break;

      case 2:
        chr_bank_1 = result;
        break;

      case 3:
        prg_bank = result;
        break;
    }

    shift_register = 0x10;
  }

  void read_prg_ram(u16 addr, u8 *val) {
    if (prg_bank & 0x10)
      return;

    if (!prg_ram_size)
      return;

    size_t offset = selected_ram_bank() * RAM_BANK_SIZE + (addr & 0x1FFF);

    offset %= prg_ram_size;

    read_memory(cart->prg.ram, cart->prg.nvram, offset, prg_ram_size, val);
  }

  void write_prg_ram(u16 addr, u8 val) {
    if (prg_bank & 0x10)
      return;

    if (!prg_ram_size)
      return;

    size_t offset = selected_ram_bank() * RAM_BANK_SIZE + (addr & 0x1FFF);

    offset %= prg_ram_size;

    write_memory(cart->prg.ram, cart->prg.nvram, offset, prg_ram_size, val);
  }

public:
  MMC1(NesCartridge *cartridge)
      : Mapper(cartridge)
      , prg_bank_count(cartridge->prg.rom.qty / PRG_BANK_SIZE)
      , chr_bank_count(
          ((cartridge->chr.rom.content && cartridge->chr.rom.qty)
             ? cartridge->chr.rom.qty
             : cartridge->chr.ram.qty + cartridge->chr.nvram.qty) /
          CHR_BANK_SIZE
        )
      , prg_ram_bank_count(
          (cartridge->prg.ram.content ? cartridge->prg.ram.qty : 0) +
          (cartridge->prg.nvram.content ? cartridge->prg.nvram.qty : 0)
        )
      , chr_memory_size(
          (cartridge->chr.rom.content && cartridge->chr.rom.qty)
            ? cartridge->chr.rom.qty
            : cartridge->chr.ram.qty + cartridge->chr.nvram.qty
        )
      , prg_ram_size(
          (cartridge->prg.ram.content ? cartridge->prg.ram.qty : 0) +
          (cartridge->prg.nvram.content ? cartridge->prg.nvram.qty : 0)
        )
      , chr_is_ram(!(cartridge->chr.rom.content && cartridge->chr.rom.qty))
      , extended_prg(cartridge->prg.rom.qty > 0x40000)
      , extended_ram(
          cartridge->prg.ram.qty + cartridge->prg.nvram.qty > 0x2000
        ) {
    if (!prg_bank_count)
      prg_bank_count = 1;

    if (!chr_bank_count)
      chr_bank_count = 1;

    prg_ram_bank_count = (prg_ram_size + RAM_BANK_SIZE - 1) / RAM_BANK_SIZE;

    if (!prg_ram_bank_count)
      prg_ram_bank_count = 1;

    update_mirroring();
  }

  ~MMC1() override = default;

  void read_cpu(u16 addr, u8 *val) override {
    if (addr >= 0x8000) {
      *val = cart->prg.rom.content[prg_offset(addr)];
      return;
    }

    if (addr >= 0x6000)
      read_prg_ram(addr, val);
  }

  void write_cpu(u16 addr, u8 val) override {
    if (addr >= 0x8000) {
      if (write_inhibit) {
        write_inhibit = 0;
        return;
      }

      write_inhibit = 2;
      write_register(addr, val);
      return;
    }

    if (addr >= 0x6000)
      write_prg_ram(addr, val);
  }

  void read_ppu(u16 addr, u8 *val) override {
    if (addr >= 0x2000 || !chr_memory_size)
      return;

    size_t offset = chr_offset(addr);

    if (!chr_is_ram) {
      *val = cart->chr.rom.content[offset % cart->chr.rom.qty];
      return;
    }

    read_memory(cart->chr.ram, cart->chr.nvram, offset, chr_memory_size, val);
  }

  void write_ppu(u16 addr, u8 val) override {
    if (addr >= 0x2000 || !chr_is_ram || !chr_memory_size)
      return;

    write_memory(
      cart->chr.ram, cart->chr.nvram, chr_offset(addr), chr_memory_size, val
    );
  }

  bool irqLine() override { return false; }

  void notifyScanline() override {}

  void latch(u8 val) override {}

  void cpu_step() override {
    if (write_inhibit)
      write_inhibit--;
  }
};

#endif

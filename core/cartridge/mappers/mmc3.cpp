#ifndef MMC3_CPP
#define MMC3_CPP

#include "base_mapper.hpp"

class MMC3 : public Mapper {
  static constexpr size_t PRG_BANK_SIZE = 0x2000;
  static constexpr size_t CHR_BANK_SIZE = 0x0400;

  static constexpr size_t MMC6_RAM_SIZE  = 0x0400;
  static constexpr u8     IRQ_A12_FILTER = 3;

  u8 bank_select       = 0;
  u8 bank_registers[8] = {};

  u8 mirroring   = 0;
  u8 ram_protect = 0;

  u8 irq_latch   = 0;
  u8 irq_counter = 0;

  bool irq_reload  = false;
  bool irq_enabled = false;
  bool irq_pending = false;

  bool a12_high       = false;
  u8   a12_low_cycles = 0;

  size_t prg_bank_count;
  size_t chr_bank_count;
  size_t chr_memory_size;

  bool chr_is_ram;
  bool mmc6;
  u8   mmc6_ram[MMC6_RAM_SIZE] = {};

  size_t prg_offset(u16 addr) const {
    size_t bank = 0;
    size_t slot = (addr - 0x8000) / PRG_BANK_SIZE;

    size_t last        = prg_bank_count - 1;
    size_t second_last = prg_bank_count > 1 ? prg_bank_count - 2 : 0;

    if (!(bank_select & 0x40)) {
      switch (slot) {
        case 0:
          bank = bank_registers[6] & 0x3F;
          break;
        case 1:
          bank = bank_registers[7] & 0x3F;
          break;
        case 2:
          bank = second_last;
          break;
        default:
          bank = last;
          break;
      }
    } else {
      switch (slot) {
        case 0:
          bank = second_last;
          break;
        case 1:
          bank = bank_registers[7] & 0x3F;
          break;
        case 2:
          bank = bank_registers[6] & 0x3F;
          break;
        default:
          bank = last;
          break;
      }
    }

    return (bank % prg_bank_count) * PRG_BANK_SIZE +
           (addr & (PRG_BANK_SIZE - 1));
  }

  size_t chr_offset(u16 addr) const {
    size_t slot = (addr & 0x1FFF) / CHR_BANK_SIZE;

    if (bank_select & 0x80)
      slot ^= 4;

    size_t bank;

    if (slot < 2) {
      bank = (bank_registers[0] & 0xFE) + slot;
    } else if (slot < 4) {
      bank = (bank_registers[1] & 0xFE) + (slot - 2);
    } else {
      bank = bank_registers[slot - 2];
    }

    return (bank % chr_bank_count) * CHR_BANK_SIZE +
           (addr & (CHR_BANK_SIZE - 1));
  }

  void update_mirroring() {
    change_mirror(
      (mirroring & 1) ? NesMirroring::HORIZONTAL : NesMirroring::VERTICAL
    );
  }

  void clock_irq() {
    if (!irq_counter || irq_reload) {
      irq_counter = irq_latch;
    } else {
      --irq_counter;
    }

    irq_reload = false;

    if (!irq_counter && irq_enabled)
      irq_pending = true;
  }

  bool ram_read_enabled() const { return (ram_protect & 0x80) != 0; }

  bool ram_write_enabled() const {
    return ram_read_enabled() && !(ram_protect & 0x40);
  }

  void read_mmc6(u16 addr, u8 *val) {
    size_t offset = (addr - 0x7000) & (MMC6_RAM_SIZE - 1);
    bool   upper  = (offset & 0x0200) != 0;
    u8     enable = upper ? 0x80 : 0x20;

    if (!(bank_select & 0x20))
      return;

    if (!(ram_protect & enable)) {
      u8 other_enable = upper ? 0x20 : 0x80;
      if (ram_protect & other_enable)
        *val = 0x00;
      return;
    }

    read_memory(cart->prg.ram, cart->prg.nvram, offset, MMC6_RAM_SIZE, val);

    if (!cart->prg.ram.content && !cart->prg.nvram.content)
      *val = mmc6_ram[offset];
  }

  void write_mmc6(u16 addr, u8 val) {
    size_t offset = (addr - 0x7000) & (MMC6_RAM_SIZE - 1);
    bool   upper  = (offset & 0x0200) != 0;
    u8     enable = upper ? 0x40 : 0x10;

    if (!(bank_select & 0x20) || !(ram_protect & enable))
      return;

    if (cart->prg.ram.content || cart->prg.nvram.content) {
      write_memory(cart->prg.ram, cart->prg.nvram, offset, MMC6_RAM_SIZE, val);
    } else {
      mmc6_ram[offset] = val;
    }
  }

public:
  MMC3(NesCartridge *cartridge, u8 submapper)
      : Mapper(cartridge)
      , prg_bank_count(
          (cartridge->prg.rom.qty + PRG_BANK_SIZE - 1) / PRG_BANK_SIZE
        )
      , chr_memory_size(
          (cartridge->chr.rom.content && cartridge->chr.rom.qty)
            ? cartridge->chr.rom.qty
            : cartridge->chr.ram.qty + cartridge->chr.nvram.qty
        )
      , chr_is_ram(!(cartridge->chr.rom.content && cartridge->chr.rom.qty))
      , mmc6(submapper == 1) {
    if (!prg_bank_count)
      prg_bank_count = 1;

    chr_bank_count = (chr_memory_size + CHR_BANK_SIZE - 1) / CHR_BANK_SIZE;

    if (!chr_bank_count)
      chr_bank_count = 1;
  }

  ~MMC3() override = default;

  void read_cpu(u16 addr, u8 *val) override {
    if (addr >= 0x8000) {
      if (cart->prg.rom.content && cart->prg.rom.qty)
        *val = cart->prg.rom.content[prg_offset(addr) % cart->prg.rom.qty];

      return;
    }

    if (mmc6) {
      if (addr >= 0x7000)
        read_mmc6(addr, val);

      return;
    }

    if (addr >= 0x6000) {
      if (!ram_read_enabled())
        return;

      read_memory(cart->prg.ram, cart->prg.nvram, addr - 0x6000, 0x2000, val);
    }
  }

  void write_cpu(u16 addr, u8 val) override {
    if (addr >= 0x8000) {
      switch (addr & 0xE001) {
        case 0x8000:
          bank_select = val;
          break;

        case 0x8001:
          bank_registers[bank_select & 7] = val;
          break;

        case 0xA000:
          mirroring = val & 1;
          update_mirroring();
          break;

        case 0xA001:
          if (!mmc6 || (bank_select & 0x20))
            ram_protect = val;
          break;

        case 0xC000:
          irq_latch = val;
          break;

        case 0xC001:
          irq_counter = 0;
          irq_reload  = true;
          break;

        case 0xE000:
          irq_enabled = false;
          irq_pending = false;
          break;

        case 0xE001:
          irq_enabled = true;
          break;
      }

      return;
    }

    if (mmc6) {
      if (addr >= 0x7000)
        write_mmc6(addr, val);

      return;
    }

    if (addr >= 0x6000) {
      if (!ram_write_enabled())
        return;

      write_memory(cart->prg.ram, cart->prg.nvram, addr - 0x6000, 0x2000, val);
    }
  }

  void read_ppu(u16 addr, u8 *val) override {
    if (addr >= 0x2000)
      return;

    if (!chr_memory_size)
      return;

    size_t offset = chr_offset(addr) % chr_memory_size;

    if (!chr_is_ram) {
      *val = cart->chr.rom.content[offset];
      return;
    }

    read_memory(cart->chr.ram, cart->chr.nvram, offset, chr_memory_size, val);
  }

  void write_ppu(u16 addr, u8 val) override {
    if (addr >= 0x2000)
      return;

    if (!chr_is_ram || !chr_memory_size)
      return;

    write_memory(
      cart->chr.ram,
      cart->chr.nvram,
      chr_offset(addr) % chr_memory_size,
      chr_memory_size,
      val
    );
  }

  bool irqLine() override { return irq_pending; }

  void ppu_bus_tick(u16 addr) override {
    bool next_a12 = (addr & 0x1000) != 0;

    if (next_a12) {
      if (!a12_high && a12_low_cycles >= IRQ_A12_FILTER)
        clock_irq();

      a12_low_cycles = 0;
    }

    a12_high = next_a12;
  }

  void notifyScanline() override {}
  void latch(u8 val) override {}

  void cpu_step() override {
    if (!a12_high && a12_low_cycles < IRQ_A12_FILTER)
      ++a12_low_cycles;
  }
};

#endif

#ifndef VRC2A_CPP
#define VRC2A_CPP

#include "base_mapper.hpp"

class VRC2A : public Mapper {
  size_t prg_banks;
  size_t chr_banks;
  u8     submapper;
  u8     prg_bank[2] = {0, 1};
  u16    chr_bank[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  u8     latch_bit   = 0;

public:
  VRC2A(NesCartridge *cartridge, u8 submapper = 0)
      : Mapper(cartridge)
      , prg_banks(
          cartridge->prg.rom.qty > 0 ? cartridge->prg.rom.qty / 0x2000 : 1
        )
      , chr_banks(
          cartridge->chr.rom.qty > 0 ? cartridge->chr.rom.qty / 0x0400 : 1
        )
      , submapper(submapper) {}

  ~VRC2A() override = default;

  void read_cpu(u16 addr, u8 *val) override {
    if (addr >= 0x8000) {
      size_t bank;
      if (addr < 0xA000) {
        bank = prg_bank[0] % prg_banks;
      } else if (addr < 0xC000) {
        bank = prg_bank[1] % prg_banks;
      } else if (addr < 0xE000) {
        bank = (prg_banks >= 2) ? (prg_banks - 2) : 0;
      } else {
        bank = prg_banks - 1;
      }
      size_t offset = bank * 0x2000 + (addr & 0x1FFF);
      *val          = cart->prg.rom.content[offset % cart->prg.rom.qty];
      return;
    }

    if (addr >= 0x6000) {
      if (cart->prg.ram.content || cart->prg.nvram.content) {
        read_memory(cart->prg.ram, cart->prg.nvram, addr - 0x6000, 0x2000, val);
      } else if (submapper == 0 || submapper == 1) {
        *val = (*val & 0xFE) | (latch_bit & 1);
      }
    }
  }

  void write_cpu(u16 addr, u8 val) override {
    if (addr >= 0x6000 && addr < 0x8000) {
      if (cart->prg.ram.content || cart->prg.nvram.content) {
        write_memory(
          cart->prg.ram, cart->prg.nvram, addr - 0x6000, 0x2000, val
        );
      } else if (submapper == 0 || submapper == 1) {
        latch_bit = val & 1;
      }
      return;
    }

    if (addr < 0x8000) {
      return;
    }

    u16 a0 = (addr >> 1) & 1;
    u16 a1 = addr & 1;
    if (submapper == 2) {
      a0 = addr & 1;
      a1 = (addr >> 1) & 1;
    }
    u16 reg = (addr & 0xF000) | (a1 << 1) | a0;

    switch (reg) {
      case 0x8000:
      case 0x8001:
      case 0x8002:
      case 0x8003:
        prg_bank[0] = val & 0x1F;
        break;

      case 0x9000:
      case 0x9001:
      case 0x9002:
      case 0x9003:
        change_mirror((val & 1) ? HORIZONTAL : VERTICAL);
        break;

      case 0xA000:
      case 0xA001:
      case 0xA002:
      case 0xA003:
        prg_bank[1] = val & 0x1F;
        break;

      case 0xB000:
      case 0xB001:
      case 0xB002:
      case 0xB003:
      case 0xC000:
      case 0xC001:
      case 0xC002:
      case 0xC003:
      case 0xD000:
      case 0xD001:
      case 0xD002:
      case 0xD003:
      case 0xE000:
      case 0xE001:
      case 0xE002:
      case 0xE003: {
        u8 slot = (((reg >> 12) - 0xB) << 1) | ((reg >> 1) & 1);
        if (reg & 1) {
          chr_bank[slot] =
            (chr_bank[slot] & 0x000F) | (static_cast<u16>(val & 0x1F) << 4);
        } else {
          chr_bank[slot] = (chr_bank[slot] & 0x01F0) | (val & 0x0F);
        }
        break;
      }
    }
  }

  void read_ppu(u16 addr, u8 *val) override {
    if (addr >= 0x2000)
      return;

    if (cart->chr.rom.content) {
      u8     slot   = addr >> 10;
      u16    raw    = (submapper == 2) ? chr_bank[slot] : (chr_bank[slot] >> 1);
      size_t bank   = raw % chr_banks;
      size_t offset = bank * 0x0400 + (addr & 0x03FF);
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

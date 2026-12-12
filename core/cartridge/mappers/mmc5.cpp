#ifndef MMC5_CPP
#define MMC5_CPP

#include "base_mapper.hpp"

#include <cstring>

class MMC5 : public Mapper {
  u8   submapper;
  u8   prg_mode        = 3;
  u8   chr_mode        = 0;
  u8   prg_ram_prot[2] = {0, 0};
  u8   exram_mode      = 0;
  u8   nt_mapping      = 0;
  u8   fill_tile       = 0;
  u8   fill_attr       = 0;
  u8   prg_regs[5]     = {0, 0, 0, 0, 0xFF};
  u16  chr_regs[12]    = {0};
  u8   chr_upper       = 0;
  bool last_chr_b      = false;
  u8   exram[1024]     = {0};
  u8   mul_a           = 0xFF;
  u8   mul_b           = 0xFF;
  u8   irq_target      = 0;
  bool irq_enabled     = false;
  bool irq_pending     = false;
  bool in_frame        = false;
  u8   scanline_count  = 0;
  u16  last_ppu_addr   = 0;
  u8   nt_match_count  = 0;
  u8   idle_ticks      = 0;
  bool is_8x16         = false;
  bool rendering       = false;
  u8   ppu_fetch_phase = 0;
  u8   ex_attr_latch   = 0;
  u8   split_mode      = 0;
  u8   split_scroll    = 0;
  u8   split_bank      = 0;
  u8   split_tile_x    = 0;
  u8   split_y         = 0;
  bool in_split        = false;
  u8   vram[2048]      = {0};

  size_t prg_rom_banks;
  size_t chr_rom_banks;

  bool prg_ram_writable() const {
    return (prg_ram_prot[0] & 0x03) == 0x02 && (prg_ram_prot[1] & 0x03) == 0x01;
  }

  void read_prg_ram(u8 bank, u16 offset, u8 *val) {
    size_t ram_size   = cart->prg.ram.content ? cart->prg.ram.qty : 0;
    size_t nvram_size = cart->prg.nvram.content ? cart->prg.nvram.qty : 0;
    size_t total      = ram_size + nvram_size;
    if (!total)
      return;
    size_t addr = (static_cast<size_t>(bank & 0x07) * 0x2000 + offset) % total;
    if (addr < ram_size) {
      *val = cart->prg.ram.content[addr];
    } else {
      *val = cart->prg.nvram.content[addr - ram_size];
    }
  }

  void write_prg_ram(u8 bank, u16 offset, u8 val) {
    if (!prg_ram_writable())
      return;
    size_t ram_size   = cart->prg.ram.content ? cart->prg.ram.qty : 0;
    size_t nvram_size = cart->prg.nvram.content ? cart->prg.nvram.qty : 0;
    size_t total      = ram_size + nvram_size;
    if (!total)
      return;
    size_t addr = (static_cast<size_t>(bank & 0x07) * 0x2000 + offset) % total;
    if (addr < ram_size) {
      cart->prg.ram.content[addr] = val;
    } else {
      cart->prg.nvram.content[addr - ram_size] = val;
    }
  }

  void map_prg_slot(
    u16 addr, u8 reg, u8 shift_bits, bool allow_ram, bool write, u8 *val
  ) {
    u16  mask   = (0x2000 << shift_bits) - 1;
    u16  offset = addr & mask;
    bool is_rom = !allow_ram || (reg & 0x80) != 0;

    if (is_rom) {
      if (write || !cart->prg.rom.content)
        return;
      size_t bank_count = prg_rom_banks >> shift_bits;
      size_t bank =
        ((reg & 0x7F) >> shift_bits) % (bank_count ? bank_count : 1);
      size_t rom_addr =
        (bank * (0x2000 << shift_bits) + offset) % cart->prg.rom.qty;
      *val = cart->prg.rom.content[rom_addr];
    } else {
      u8 ram_bank = ((reg & 0x07) & ~((1 << shift_bits) - 1)) + (offset >> 13);
      if (write) {
        write_prg_ram(ram_bank, addr & 0x1FFF, *val);
      } else {
        read_prg_ram(ram_bank, addr & 0x1FFF, val);
      }
    }
  }

  u16 resolve_chr_bank(u16 addr, bool use_b_set) const {
    u8 slot = addr >> 10;
    switch (chr_mode) {
      case 0:
        return (use_b_set ? chr_regs[11] : chr_regs[7]) * 8 + slot;
      case 1:
        if (use_b_set)
          return chr_regs[11] * 4 + (slot & 3);
        return chr_regs[(slot < 4) ? 3 : 7] * 4 + (slot & 3);
      case 2:
        if (use_b_set)
          return chr_regs[(slot & 2) ? 11 : 9] * 2 + (slot & 1);
        return chr_regs[(slot & 6) | 1] * 2 + (slot & 1);
      default:
        if (use_b_set)
          return chr_regs[8 + (slot & 3)];
        return chr_regs[slot];
    }
  }

  void read_chr_1k(u16 bank, u16 offset, u8 *val) const {
    if (cart->chr.rom.content) {
      size_t b = bank % chr_rom_banks;
      *val = cart->chr.rom.content[(b * 0x0400 + offset) % cart->chr.rom.qty];
    } else {
      read_memory(
        cart->chr.ram,
        cart->chr.nvram,
        (bank & 7) * 0x0400 + offset,
        0x2000,
        val
      );
    }
  }

  void read_nametable(u16 addr, u8 *val) {
    u8  nt  = (addr >> 10) & 3;
    u8  src = (nt_mapping >> (nt * 2)) & 3;
    u16 off = addr & 0x03FF;

    switch (src) {
      case 0:
        *val = vram[off];
        break;
      case 1:
        *val = vram[0x0400 + off];
        break;
      case 2:
        *val = (exram_mode == 0 || exram_mode == 1) ? exram[off] : 0x00;
        break;
      case 3:
        *val = (off < 0x03C0) ? fill_tile : fill_attr;
        break;
    }
  }

  void write_nametable(u16 addr, u8 val) {
    u8  nt  = (addr >> 10) & 3;
    u8  src = (nt_mapping >> (nt * 2)) & 3;
    u16 off = addr & 0x03FF;

    switch (src) {
      case 0:
        vram[off] = val;
        break;
      case 1:
        vram[0x0400 + off] = val;
        break;
      case 2:
        if (exram_mode == 0 || exram_mode == 1)
          exram[off] = val;
        break;
      case 3:
        break;
    }
  }

public:
  MMC5(NesCartridge *cartridge, u8 submapper = 0)
      : Mapper(cartridge)
      , submapper(submapper)
      , prg_rom_banks(
          cartridge->prg.rom.qty > 0 ? cartridge->prg.rom.qty / 0x2000 : 1
        )
      , chr_rom_banks(
          cartridge->chr.rom.qty > 0 ? cartridge->chr.rom.qty / 0x0400 : 1
        ) {
    (void)this->submapper;
    std::memset(exram, 0, sizeof(exram));
    std::memset(vram, 0, sizeof(vram));
  }

  ~MMC5() override = default;

  void read_cpu(u16 addr, u8 *val) override {
    if (addr >= 0x5000 && addr <= 0x5FFF) {
      if (addr >= 0x5C00) {
        if (exram_mode >= 2) {
          *val = exram[addr & 0x03FF];
        }

        return;
      }

      switch (addr) {
        case 0x5204: {
          u8 status = 0;
          if (irq_pending)
            status |= 0x80;
          if (in_frame)
            status |= 0x40;
          *val        = status;
          irq_pending = false;
          break;
        }

        case 0x5205:
          *val = static_cast<u8>(
            (static_cast<u16>(mul_a) * static_cast<u16>(mul_b)) & 0xFF
          );
          break;
        case 0x5206:
          *val = static_cast<u8>(
            (static_cast<u16>(mul_a) * static_cast<u16>(mul_b)) >> 8
          );
          break;
      }

      return;
    }

    if (addr >= 0x6000 && addr < 0x8000) {
      read_prg_ram(prg_regs[0], addr & 0x1FFF, val);
      return;
    }

    if (addr >= 0x8000) {
      switch (prg_mode) {
        case 0:
          map_prg_slot(addr, prg_regs[4], 2, false, false, val);
          break;
        case 1:
          if (addr < 0xC000)
            map_prg_slot(addr, prg_regs[2], 1, true, false, val);
          else
            map_prg_slot(addr, prg_regs[4], 1, false, false, val);
          break;
        case 2:
          if (addr < 0xC000)
            map_prg_slot(addr, prg_regs[2], 1, true, false, val);
          else if (addr < 0xE000)
            map_prg_slot(addr, prg_regs[3], 0, true, false, val);
          else
            map_prg_slot(addr, prg_regs[4], 0, false, false, val);
          break;
        default:
          if (addr < 0xA000)
            map_prg_slot(addr, prg_regs[1], 0, true, false, val);
          else if (addr < 0xC000)
            map_prg_slot(addr, prg_regs[2], 0, true, false, val);
          else if (addr < 0xE000)
            map_prg_slot(addr, prg_regs[3], 0, true, false, val);
          else
            map_prg_slot(addr, prg_regs[4], 0, false, false, val);
          break;
      }
    }
  }

  void write_cpu(u16 addr, u8 val) override {
    if (addr == 0x2000) {
      is_8x16 = (val & 0x20) != 0;
      return;
    }

    if (addr == 0x2001) {
      rendering = (val & 0x18) != 0;
      if (!rendering) {
        in_frame       = false;
        nt_match_count = 0;
      }

      return;
    }

    if (addr >= 0x5000 && addr <= 0x5FFF) {
      if (addr >= 0x5C00) {
        if (exram_mode == 2) {
          exram[addr & 0x03FF] = val;
        } else if (exram_mode == 0 || exram_mode == 1) {
          exram[addr & 0x03FF] = in_frame ? val : 0x00;
        }

        return;
      }

      switch (addr) {
        case 0x5100:
          prg_mode = val & 0x03;
          break;
        case 0x5101:
          chr_mode = val & 0x03;
          break;
        case 0x5102:
          prg_ram_prot[0] = val & 0x03;
          break;
        case 0x5103:
          prg_ram_prot[1] = val & 0x03;
          break;
        case 0x5104:
          exram_mode = val & 0x03;
          break;
        case 0x5105:
          nt_mapping = val;
          break;
        case 0x5106:
          fill_tile = val;
          break;
        case 0x5107: {
          u8 c      = val & 0x03;
          fill_attr = c | (c << 2) | (c << 4) | (c << 6);
          break;
        }

        case 0x5113:
        case 0x5114:
        case 0x5115:
        case 0x5116:
        case 0x5117:
          prg_regs[addr - 0x5113] = val;
          break;
        case 0x5120:
        case 0x5121:
        case 0x5122:
        case 0x5123:
        case 0x5124:
        case 0x5125:
        case 0x5126:
        case 0x5127:
        case 0x5128:
        case 0x5129:
        case 0x512A:
        case 0x512B: {
          u8 idx        = addr - 0x5120;
          chr_regs[idx] = (static_cast<u16>(chr_upper) << 8) | val;
          last_chr_b    = (idx >= 8);
          break;
        }

        case 0x5130:
          chr_upper = val & 0x03;
          break;
        case 0x5200:
          split_mode = val;
          break;
        case 0x5201:
          split_scroll = val;
          break;
        case 0x5202:
          split_bank = val;
          break;
        case 0x5203:
          irq_target = val;
          break;
        case 0x5204:
          irq_enabled = (val & 0x80) != 0;
          break;
        case 0x5205:
          mul_a = val;
          break;
        case 0x5206:
          mul_b = val;
          break;
      }

      return;
    }

    if (addr >= 0x6000 && addr < 0x8000) {
      write_prg_ram(prg_regs[0], addr & 0x1FFF, val);
      return;
    }

    if (addr >= 0x8000) {
      switch (prg_mode) {
        case 1:
          if (addr < 0xC000)
            map_prg_slot(addr, prg_regs[2], 1, true, true, &val);
          break;
        case 2:
          if (addr < 0xC000)
            map_prg_slot(addr, prg_regs[2], 1, true, true, &val);
          else if (addr < 0xE000)
            map_prg_slot(addr, prg_regs[3], 0, true, true, &val);
          break;
        case 3:
          if (addr < 0xA000)
            map_prg_slot(addr, prg_regs[1], 0, true, true, &val);
          else if (addr < 0xC000)
            map_prg_slot(addr, prg_regs[2], 0, true, true, &val);
          else if (addr < 0xE000)
            map_prg_slot(addr, prg_regs[3], 0, true, true, &val);
          break;
      }
    }
  }

  void ppu_bus_tick(u16 addr) override {
    addr &= 0x3FFF;
    idle_ticks = 0;
    if (addr >= 0x2000 && addr <= 0x2FFF) {
      if (addr == last_ppu_addr) {
        nt_match_count++;
        if (nt_match_count == 2) {
          if (!in_frame) {
            in_frame       = true;
            scanline_count = 0;
          } else {
            scanline_count++;
            if (scanline_count == irq_target && irq_target != 0) {
              irq_pending = true;
            }
          }

          ppu_fetch_phase = 0;
          split_tile_x    = 0;
          u16 y           = static_cast<u16>(scanline_count) + split_scroll;
          if (y >= 240)
            y -= 240;
          split_y = static_cast<u8>(y);
        }

      } else {
        nt_match_count = 0;
      }

    } else {
      nt_match_count = 0;
    }

    last_ppu_addr = addr;
  }

  void read_ppu(u16 addr, u8 *val) override {
    addr &= 0x3FFF;
    if (addr >= 0x2000) {
      u16 off = addr & 0x03FF;
      if (off < 0x03C0) {
        if (
          (split_mode & 0x80) && exram_mode <= 1 && in_frame &&
          ppu_fetch_phase < 128
        ) {
          u8   thresh = split_mode & 0x1F;
          bool right  = (split_mode & 0x40) != 0;
          in_split = right ? (split_tile_x >= thresh) : (split_tile_x < thresh);
          if (in_split) {
            u16 split_off =
              (static_cast<u16>(split_y >> 3) << 5) | (split_tile_x & 0x1F);
            *val = exram[split_off];
            split_tile_x++;
            ppu_fetch_phase++;
            return;
          }

        } else {
          in_split = false;
        }

        if (exram_mode == 1 && in_frame) {
          ex_attr_latch = exram[off];
        }

        read_nametable(addr, val);
        if (ppu_fetch_phase < 128) {
          split_tile_x++;
        }

        ppu_fetch_phase++;
      } else {
        if (in_split) {
          u16 attr_off =
            0x03C0 + ((split_y >> 5) << 3) + ((split_tile_x - 1) >> 2);
          *val = exram[attr_off];
        } else if (exram_mode == 1 && in_frame) {
          u8 pal = (ex_attr_latch >> 6) & 0x03;
          *val   = pal | (pal << 2) | (pal << 4) | (pal << 6);
        } else {
          read_nametable(addr, val);
        }

        ppu_fetch_phase++;
      }

      return;
    }

    if (in_split && ppu_fetch_phase <= 128) {
      u16 bank = static_cast<u16>(split_bank) * 4 + ((split_y & 0x07) >> 1);
      u16 off  = (addr & 0x0FF8) | (split_y & 0x07);
      read_chr_1k(bank, off, val);
      ppu_fetch_phase++;
      return;
    }

    bool is_bg_fetch =
      in_frame && is_8x16 && (ppu_fetch_phase >= 128 && ppu_fetch_phase < 160);
    if (is_bg_fetch && exram_mode == 1) {
      u16 bank = (static_cast<u16>(chr_upper) << 6) | (ex_attr_latch & 0x3F);
      read_chr_1k(bank * 4 + ((addr >> 10) & 3), addr & 0x03FF, val);
      ppu_fetch_phase++;
      return;
    }

    bool use_b = false;
    if (!in_frame) {
      use_b = last_chr_b;
    } else if (is_8x16) {
      use_b = (ppu_fetch_phase >= 128 && ppu_fetch_phase < 160);
    }

    u16 bank = resolve_chr_bank(addr, use_b);
    read_chr_1k(bank, addr & 0x03FF, val);
    if (in_frame) {
      ppu_fetch_phase++;
      if (ppu_fetch_phase >= 168) {
        ppu_fetch_phase = 0;
      }
    }
  }

  void write_ppu(u16 addr, u8 val) override {
    addr &= 0x3FFF;
    if (addr >= 0x2000) {
      write_nametable(addr, val);
      return;
    }

    if (!cart->chr.rom.content) {
      u16 bank = resolve_chr_bank(addr, last_chr_b);
      write_memory(
        cart->chr.ram,
        cart->chr.nvram,
        (bank & 7) * 0x0400 + (addr & 0x03FF),
        0x2000,
        val
      );
    }
  }

  bool irqLine() override { return irq_enabled && irq_pending; }

  void notifyScanline() override {}

  void latch(u8 val) override { (void)val; }

  void cpu_step() override {
    if (++idle_ticks >= 3) {
      in_frame       = false;
      nt_match_count = 0;
    }
  }
};
#endif

#include "cartridge.h"

#include <string.h>

#define HEADER_SIZE 16
#define TRAINER_SIZE 512
#define PRG_UNIT (16 * 1024)
#define CHR_UNIT (8 * 1024)
#define RAM_UNIT 64

static void set_error(const char **error, const char *message) {
  if (!error) {
    return;
  }

  size_t length = strlen(message) + 1;
  char  *buffer = malloc(length);

  if (buffer) {
    memcpy(buffer, message, length);
    *error = buffer;
  }
}

static bool memory_allocate(Memory *memory, size qty) {
  memory->content = NULL;
  memory->qty     = 0;

  if (!qty) {
    return true;
  }

  memory->content = calloc(qty, sizeof(u8));

  if (!memory->content) {
    return false;
  }

  memory->qty = qty;
  return true;
}

static bool memory_copy(Memory *memory, const u8 *source, size qty) {
  if (!memory_allocate(memory, qty)) {
    return false;
  }

  if (qty) {
    memcpy(memory->content, source, qty);
  }

  return true;
}

static bool decode_rom_size(u8 lsb, u8 msb, size unit, size *result) {
  if (msb != 0x0F) {
    size count = ((size)msb << 8) | lsb;

    if (count > SIZE_MAX / unit) {
      return false;
    }

    *result = count * unit;
    return true;
  }

  u8 exponent   = lsb >> 2;
  u8 multiplier = (lsb & 0x03) * 2 + 1;

  if (exponent >= sizeof(size) * 8) {
    return false;
  }

  size base = (size)1 << exponent;

  if (base > SIZE_MAX / multiplier) {
    return false;
  }

  *result = base * multiplier;
  return true;
}

static bool decode_ram_size(u8 shift, size *result) {
  if (!shift) {
    *result = 0;
    return true;
  }

  if (shift >= sizeof(size) * 8 - 6) {
    return false;
  }

  *result = (size)RAM_UNIT << shift;
  return true;
}

static bool
build_prg(NesCartridge *cart, const u8 *data, size offset, size qty) {
  return memory_copy(&cart->prg.rom, data + offset, qty);
}

static bool
build_chr(NesCartridge *cart, const u8 *data, size offset, size qty) {
  return memory_copy(&cart->chr.rom, data + offset, qty);
}

static bool
build_ram(private_NesMemory *memory, size ram_size, size nvram_size) {
  return memory_allocate(&memory->ram, ram_size) &&
         memory_allocate(&memory->nvram, nvram_size);
}

NesCartridge *NesCartridge_build(Memory rom_data, const char **error) {
  if (error) {
    *error = NULL;
  }

  if (!rom_data.content) {
    set_error(error, "Invalid ROM data.");
    return NULL;
  }

  if (rom_data.qty < HEADER_SIZE) {
    set_error(error, "ROM header is incomplete.");
    return NULL;
  }

  const u8 *data = rom_data.content;

  if (data[0] != 'N' || data[1] != 'E' || data[2] != 'S' || data[3] != 0x1A) {
    set_error(error, "Invalid iNES signature.");
    return NULL;
  }

  const u8 flags6 = data[6];
  const u8 flags7 = data[7];

  const bool nes2    = (flags7 & 0x0C) == 0x08;
  const bool trainer = (flags6 & 0x04) != 0;
  const bool battery = (flags6 & 0x02) != 0;

  size prg_size = 0;
  size chr_size = 0;

  size prg_ram_size   = 0;
  size prg_nvram_size = 0;

  size chr_ram_size   = 0;
  size chr_nvram_size = 0;

  u16 mapper_id    = 0;
  u8  submapper_id = 0;

  NesMirroring mirror = HORIZONTAL;
  NesRegion    region = NTSC;

  if (flags6 & 0x08) {
    mirror = FOURSCREEN;
  } else if (flags6 & 0x01) {
    mirror = VERTICAL;
  }

  if (nes2) {
    if (!decode_rom_size(data[4], data[9] & 0x0F, PRG_UNIT, &prg_size)) {
      set_error(error, "Invalid NES 2.0 PRG ROM size.");
      return NULL;
    }

    if (!decode_rom_size(data[5], data[9] >> 4, CHR_UNIT, &chr_size)) {
      set_error(error, "Invalid NES 2.0 CHR ROM size.");
      return NULL;
    }

    if (
      !decode_ram_size(data[10] & 0x0F, &prg_ram_size) ||
      !decode_ram_size(data[10] >> 4, &prg_nvram_size) ||
      !decode_ram_size(data[11] & 0x0F, &chr_ram_size) ||
      !decode_ram_size(data[11] >> 4, &chr_nvram_size)
    ) {
      set_error(error, "Invalid NES 2.0 RAM size.");
      return NULL;
    }

    mapper_id =
      ((flags6 >> 4) & 0x0F) | (flags7 & 0xF0) | ((data[8] & 0x0F) << 8);

    submapper_id = data[8] >> 4;

    switch (data[12] & 0x03) {
      case 0:
      case 2:
        region = NTSC;
        break;

      case 1:
        region = PAL;
        break;

      case 3:
        region = DENDY;
        break;
    }
  } else {
    prg_size = (size)data[4] * PRG_UNIT;
    chr_size = (size)data[5] * CHR_UNIT;

    if (data[12] == 0 && data[13] == 0 && data[14] == 0 && data[15] == 0) {
      mapper_id = ((flags6 >> 4) & 0x0F) | (flags7 & 0xF0);
    } else {
      mapper_id = (flags6 >> 4) & 0x0F;
    }

    prg_ram_size = (size)(data[8] ? data[8] : 1) * PRG_UNIT / 2;

    if (battery) {
      prg_nvram_size = prg_ram_size;
      prg_ram_size   = 0;
    }

    if (!chr_size) {
      chr_ram_size = CHR_UNIT;
    }

    region = (data[9] & 0x01) ? PAL : NTSC;
  }

  if (!prg_size) {
    set_error(error, "Cartridge has no PRG ROM.");
    return NULL;
  }

  size offset = HEADER_SIZE;

  if (trainer) {
    if (rom_data.qty - offset < TRAINER_SIZE) {
      set_error(error, "Cartridge trainer is incomplete.");
      return NULL;
    }

    offset += TRAINER_SIZE;
  }

  if (prg_size > rom_data.qty - offset) {
    set_error(error, "PRG ROM exceeds the available ROM data.");
    return NULL;
  }

  offset += prg_size;

  if (chr_size > rom_data.qty - offset) {
    set_error(error, "CHR ROM exceeds the available ROM data.");
    return NULL;
  }

  NesCartridge *cart = calloc(1, sizeof(NesCartridge));

  if (!cart) {
    set_error(error, "Failed to allocate cartridge.");
    return NULL;
  }

  cart->nes2        = nes2;
  cart->battery     = battery;
  cart->has_trainer = trainer;

  cart->mapper_id    = mapper_id;
  cart->submapper_id = submapper_id;

  cart->mirror = mirror;
  cart->initial_mirror = mirror;
  cart->region = region;

  offset = HEADER_SIZE;

  if (trainer) {
    if (!memory_copy(&cart->trainer, data + offset, TRAINER_SIZE)) {
      set_error(error, "Failed to allocate trainer memory.");
      goto fail;
    }

    offset += TRAINER_SIZE;
  }

  if (!build_prg(cart, data, offset, prg_size)) {
    set_error(error, "Failed to allocate PRG ROM.");
    goto fail;
  }

  offset += prg_size;

  if (!build_chr(cart, data, offset, chr_size)) {
    set_error(error, "Failed to allocate CHR ROM.");
    goto fail;
  }

  if (!build_ram(&cart->prg, prg_ram_size, prg_nvram_size)) {
    set_error(error, "Failed to allocate PRG RAM.");
    goto fail;
  }

  if (!build_ram(&cart->chr, chr_ram_size, chr_nvram_size)) {
    set_error(error, "Failed to allocate CHR RAM.");
    goto fail;
  }

  cart->mapper = Mapper_new(cart, error);
  if (!cart->mapper) {
    goto fail;
  }

  return cart;

fail:
  NesCartridge_dump(cart);
  return NULL;
}

void NesCartridge_dump(NesCartridge *cartridge) {
  if (!cartridge) {
    return;
  }

  Memory_dump(&cartridge->prg.rom);
  Memory_dump(&cartridge->prg.ram);
  Memory_dump(&cartridge->prg.nvram);

  Memory_dump(&cartridge->chr.rom);
  Memory_dump(&cartridge->chr.ram);
  Memory_dump(&cartridge->chr.nvram);

  Memory_dump(&cartridge->trainer);

  if (cartridge->mapper) {
    Mapper_dump(cartridge->mapper);
    cartridge->mapper = NULL;
  }

  free(cartridge);
}

bool NesCartridge_reset_mapper(NesCartridge *cartridge) {
  if (!cartridge || !cartridge->mapper) {
    return false;
  }

  NesMirroring current_mirror = cartridge->mirror;
  cartridge->mirror = cartridge->initial_mirror;

  struct Mapper *mapper = Mapper_new(cartridge, NULL);
  if (!mapper) {
    cartridge->mirror = current_mirror;
    return false;
  }

  Mapper_dump(cartridge->mapper);
  cartridge->mapper = mapper;
  return true;
}

void Cartridge_read_cpu(NesCartridge *c, u16 addr, u8 *val) {
  Mapper_read_cpu(c->mapper, addr, val);
}

void Cartridge_write_cpu(NesCartridge *c, u16 addr, u8 val) {
  Mapper_write_cpu(c->mapper, addr, val);
}

void Cartridge_read_ppu(NesCartridge *c, u16 addr, u8 *val) {
  Mapper_read_ppu(c->mapper, addr, val);
}

void Cartridge_write_ppu(NesCartridge *c, u16 addr, u8 val) {
  Mapper_write_ppu(c->mapper, addr, val);
}

void Cartridge_ppu_bus_tick(NesCartridge *c, u16 addr) {
  Mapper_ppu_bus_tick(c->mapper, addr);
}

bool Cartridge_irqLine(NesCartridge *c) {
  return Mapper_irqLine(c->mapper);
}

void Cartridge_notifyScanline(NesCartridge *c) {
  Mapper_notifyScanline(c->mapper);
}

void Cartridge_latch(NesCartridge *c, u8 val) {
  Mapper_latch(c->mapper, val);
}

void Cartridge_cpu_step(NesCartridge *c) {
  Mapper_cpu_step(c->mapper);
}

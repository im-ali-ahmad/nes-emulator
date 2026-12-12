#include "emulator.h"

#include "core/mmu.h"

#include <stdio.h>
#include <string.h>

const static u32 COLOR_PALETTE_NTSC[64] = {
  0xFF666666, 0xFF002A88, 0xFF1412A7, 0xFF3B00A4, 0xFF5C007E, 0xFF6E0040,
  0xFF6C0600, 0xFF561D00, 0xFF333500, 0xFF0B4800, 0xFF005200, 0xFF004F08,
  0xFF00404D, 0xFF000000, 0xFF000000, 0xFF000000, 0xFFADADAD, 0xFF155FD9,
  0xFF4240FF, 0xFF7527FE, 0xFFA01ACC, 0xFFB71E7B, 0xFFB53120, 0xFF994E00,
  0xFF6B6D00, 0xFF388700, 0xFF0C9300, 0xFF008F32, 0xFF007C8D, 0xFF000000,
  0xFF000000, 0xFF000000, 0xFFFFFEFF, 0xFF64B0FF, 0xFF9290FF, 0xFFC676FF,
  0xFFF36AFF, 0xFFFE6ECC, 0xFFFE8170, 0xFFEA9E22, 0xFFBCBE00, 0xFF88D800,
  0xFF5CE430, 0xFF45E082, 0xFF48CDDE, 0xFF4F4F4F, 0xFF000000, 0xFF000000,
  0xFFFFFEFF, 0xFFC0DFFF, 0xFFD3D2FF, 0xFFE8C8FF, 0xFFFBC2FF, 0xFFFEC4EA,
  0xFFFECCC5, 0xFFF2DAA3, 0xFFE4E4A4, 0xFFCCEB94, 0xFFB3F2AC, 0xFFA5ECB8,
  0xFFA9DFEF, 0xFFB8B8B8, 0xFF000000, 0xFF000000,
};

const static u32 COLOR_PALETTE_PAL[64] = {
  0xFF717372, 0xFF002F8E, 0xFF1015B4, 0xFF3700AF, 0xFF62008E, 0xFF750047,
  0xFF710200, 0xFF5F1C00, 0xFF3B3800, 0xFF0E4B00, 0xFF005700, 0xFF005902,
  0xFF004649, 0xFF000000, 0xFF000000, 0xFF000000, 0xFFBEBEBE, 0xFF1068E2,
  0xFF3F45FF, 0xFF772AFF, 0xFFA81CE1, 0xFFC21E89, 0xFFC23128, 0xFFA65000,
  0xFF767300, 0xFF3F8E00, 0xFF0F9D00, 0xFF00992A, 0xFF00878E, 0xFF000000,
  0xFF000000, 0xFF000000, 0xFFFFFFFF, 0xFF6AC2FF, 0xFF999EFF, 0xFFD284FF,
  0xFFFF76FF, 0xFFFF78E5, 0xFFFF8B82, 0xFFFFAA2F, 0xFFD0CD00, 0xFF99E800,
  0xFF6AF730, 0xFF4CF384, 0xFF4EE1E8, 0xFF585A57, 0xFF000000, 0xFF000000,
  0xFFFFFFFF, 0xFFCEF3FF, 0xFFE4E7FF, 0xFFF8D9FF, 0xFFFFD4FF, 0xFFFFD6FF,
  0xFFFFDCD7, 0xFFFFEAB6, 0xFFF7F6A1, 0xFFE3FFA4, 0xFFCFFFB6, 0xFFC2FFD9,
  0xFFC4FFFF, 0xFFC9C9C9, 0xFF000000, 0xFF000000,
};

const static u32 COLOR_PALETTE_DENDY[64] = {
  0xFF717372, 0xFF002F8E, 0xFF1015B4, 0xFF3700AF, 0xFF62008E, 0xFF750047,
  0xFF710200, 0xFF5F1C00, 0xFF3B3800, 0xFF0E4B00, 0xFF005700, 0xFF005902,
  0xFF004649, 0xFF000000, 0xFF000000, 0xFF000000, 0xFFBEBEBE, 0xFF1068E2,
  0xFF3F45FF, 0xFF772AFF, 0xFFA81CE1, 0xFFC21E89, 0xFFC23128, 0xFFA65000,
  0xFF767300, 0xFF3F8E00, 0xFF0F9D00, 0xFF00992A, 0xFF00878E, 0xFF000000,
  0xFF000000, 0xFF000000, 0xFFFFFFFF, 0xFF6AC2FF, 0xFF999EFF, 0xFFD284FF,
  0xFFFF76FF, 0xFFFF78E5, 0xFFFF8B82, 0xFFFFAA2F, 0xFFD0CD00, 0xFF99E800,
  0xFF6AF730, 0xFF4CF384, 0xFF4EE1E8, 0xFF585A57, 0xFF000000, 0xFF000000,
  0xFFFFFFFF, 0xFFCEF3FF, 0xFFE4E7FF, 0xFFF8D9FF, 0xFFFFD4FF, 0xFFFFD6FF,
  0xFFFFDCD7, 0xFFFFEAB6, 0xFFF7F6A1, 0xFFE3FFA4, 0xFFCFFFB6, 0xFFC2FFD9,
  0xFFC4FFFF, 0xFFC9C9C9, 0xFF000000, 0xFF000000,
};

static inline bool validate_emulator(NesEmulator *emu) {
  return emu && emu->memory && emu->memory->cpu && emu->memory->ppu &&
         emu->memory->emulator && emu->memory->on_audio_ready &&
         emu->memory->on_frame_ready && emu->memory->cpu->memory &&
         emu->memory->cpu->read && emu->memory->cpu->write &&
         emu->memory->cpu->clock && emu->memory->ppu->memory &&
         emu->memory->ppu->read && emu->memory->ppu->write &&
         emu->on_audio_ready && emu->on_frame_ready && emu->memory->apu &&
         emu->memory->apu->memory;
}

static inline bool validate_emulator_full(NesEmulator *emu) {
  return validate_emulator(emu) && emu->memory->cartridge;
}

static inline void set_error(const char **error, const char *message) {
  if (error) {
    *error = message;
  }
}

static inline bool save_data_size(NesCartridge *cartridge, size *qty) {
  size prg_size = cartridge->prg.nvram.qty;
  size chr_size = cartridge->chr.nvram.qty;

  if (prg_size > SIZE_MAX - chr_size) {
    return false;
  }

  *qty = prg_size + chr_size;
  return true;
}

static inline void audioready(NesEmulator *emu, f64 sample) {
  emu->on_audio_ready(sample);
}

static inline void frameready(NesEmulator *emu, raw_frame raw) {
  framebuffer buffer;

  for (u16 i = 0; i < 61440; i++) {
    buffer[i] = emu->palette[raw[i]];
  }

  emu->on_frame_ready(buffer);
}

NesEmulator *NesEmulator_new(
  u16           audio_sample_rate,
  OnAudioReady *on_audio_ready,
  OnFrameReady *on_frame_ready
) {
  if (!audio_sample_rate || !on_audio_ready || !on_frame_ready) {
    return NULL;
  }

  NesEmulator *emu = (NesEmulator *)calloc(1, sizeof(NesEmulator));

  if (emu) {
    emu->on_audio_ready = on_audio_ready;
    emu->on_frame_ready = on_frame_ready;
    emu->palette        = COLOR_PALETTE_NTSC;

    emu->memory =
      GlobalMemory_new(emu, audio_sample_rate, audioready, frameready);
    if (!validate_emulator(emu)) {
      goto fail;
    }
  }

  return emu;

fail:
  NesEmulator_dump(emu);
  return NULL;
}

void NesEmulator_set_button_state(
  NesEmulator *emu, bool player_2, NesButton button, bool state
) {
  if (validate_emulator_full(emu)) {
    if (state) {
      if (button == BTN_LEFT)
        NesEmulator_set_button_state(emu, player_2, BTN_RIGHT, false);

      if (button == BTN_RIGHT)
        NesEmulator_set_button_state(emu, player_2, BTN_LEFT, false);

      if (button == BTN_UP)
        NesEmulator_set_button_state(emu, player_2, BTN_DOWN, false);

      if (button == BTN_DOWN)
        NesEmulator_set_button_state(emu, player_2, BTN_UP, false);
    }

    u8 old = emu->memory->controllers[player_2 ? 1 : 0][0];
    emu->memory->controllers[player_2 ? 1 : 0][0] =
      state ? old | button : old & ~button;
  }
}

bool NesEmulator_get_button_state(
  NesEmulator *emu, bool player_2, NesButton button
) {
  if (validate_emulator_full(emu)) {
    return (emu->memory->controllers[player_2 ? 1 : 0][0] & button) != 0;
  }

  return false;
}

void NesEmulator_load_game_file(
  NesEmulator *emu, char *filename, const char **error
) {
  set_error(error, NULL);

  if (!validate_emulator(emu) || !filename) {
    set_error(error, "Invalid emulator or game file path.");
    return;
  }

  FILE *file = fopen(filename, "rb");

  if (!file) {
    set_error(error, "Failed to open game file.");
    return;
  }

  if (fseek(file, 0, SEEK_END) != 0) {
    set_error(error, "Failed to seek game file.");
    fclose(file);
    return;
  }

  long file_size = ftell(file);

  if (file_size < 0) {
    set_error(error, "Failed to determine game file size.");
    fclose(file);
    return;
  }

  if ((uintmax_t)file_size > SIZE_MAX) {
    set_error(error, "Game file is too large.");
    fclose(file);
    return;
  }

  if (fseek(file, 0, SEEK_SET) != 0) {
    set_error(error, "Failed to seek game file.");
    fclose(file);
    return;
  }

  u8 *data = malloc(file_size ? (size_t)file_size : 1);

  if (!data) {
    set_error(error, "Failed to allocate game file buffer.");
    fclose(file);
    return;
  }

  if (fread(data, 1, (size_t)file_size, file) != (size_t)file_size) {
    set_error(error, "Failed to read game file.");
    free(data);
    fclose(file);
    return;
  }

  fclose(file);
  NesEmulator_load_game_data(emu, (NesROM){data, (size)file_size}, error);
}

void NesEmulator_load_game_data(
  NesEmulator *emu, NesROM rom, const char **error
) {
  set_error(error, NULL);

  if (!validate_emulator(emu)) {
    set_error(error, "Invalid emulator.");
    free(rom.data);
    return;
  }

  NesCartridge *cartridge =
    NesCartridge_build((Memory){rom.data, rom.qty}, error);

  if (cartridge) {
    if (emu->forced_region_given) {
      cartridge->region = emu->forced_region;
    }

    GlobalMemory_load_NesCartridge(emu->memory, cartridge);

    switch (cartridge->region) {
      case NTSC:
        emu->palette    = COLOR_PALETTE_NTSC;
        emu->FRAME_RATE = 60.0988138974;
        break;

      case PAL:
        emu->palette    = COLOR_PALETTE_PAL;
        emu->FRAME_RATE = 50.0069789082;
        break;

      case DENDY:
        emu->palette    = COLOR_PALETTE_DENDY;
        emu->FRAME_RATE = 50.0069789082;
        break;
    }
  } else if (error && !*error) {
    set_error(error, "Failed to load game data.");
  }

  free(rom.data);
}

bool NesEmulator_is_jammed(NesEmulator *emu) {
  return validate_emulator_full(emu) && emu->memory->cpu->jammed;
}

void NesEmulator_force_region(NesEmulator *emu, NesRegion region) {
  if (
    validate_emulator(emu) &&
    (region == NTSC || region == PAL || region == DENDY)
  ) {
    emu->forced_region_given = true;
    emu->forced_region       = region;
  }
}

void NesEmulator_dump(NesEmulator *emu) {
  if (emu) {
    if (emu->memory) {
      GlobalMemory_dump(emu->memory);
      emu->memory = NULL;
    }

    emu->on_audio_ready = NULL;
    emu->on_frame_ready = NULL;
    emu->palette        = NULL;
    free(emu);
  }
}

bool NesEmulator_soft_reset(NesEmulator *emu) {
  return validate_emulator_full(emu) && GlobalMemory_soft_reset(emu->memory);
}

bool NesEmulator_hard_reset(NesEmulator *emu) {
  return validate_emulator_full(emu) && GlobalMemory_hard_reset(emu->memory);
}

bool NesEmulator_unload(NesEmulator *emu) {
  if (!validate_emulator(emu)) {
    return false;
  }

  if (!GlobalMemory_unload_NesCartridge(emu->memory)) {
    return false;
  }

  emu->palette    = COLOR_PALETTE_NTSC;
  emu->FRAME_RATE = 0.0;
  return true;
}

bool NesEmulator_is_loaded(NesEmulator *emu) {
  return validate_emulator_full(emu);
}

f64 NesEmulator_get_frame_rate(NesEmulator *emu) {
  return validate_emulator_full(emu) ? emu->FRAME_RATE : 0.0;
}

size NesEmulator_get_save_data_size(NesEmulator *emu) {
  if (!validate_emulator_full(emu)) {
    return 0;
  }

  size qty;
  return save_data_size(emu->memory->cartridge, &qty) ? qty : 0;
}

bool NesEmulator_get_save_data(NesEmulator *emu, u8 *data, size qty) {
  if (!validate_emulator_full(emu)) {
    return false;
  }

  NesCartridge *cartridge = emu->memory->cartridge;
  size          expected;

  if (!save_data_size(cartridge, &expected)) {
    return false;
  }

  if (qty != expected || (expected && !data)) {
    return false;
  }

  if (cartridge->prg.nvram.qty) {
    memcpy(data, cartridge->prg.nvram.content, cartridge->prg.nvram.qty);
  }

  if (cartridge->chr.nvram.qty) {
    memcpy(
      data + cartridge->prg.nvram.qty,
      cartridge->chr.nvram.content,
      cartridge->chr.nvram.qty
    );
  }

  return true;
}

bool NesEmulator_load_save_data(NesEmulator *emu, const u8 *data, size qty) {
  if (!validate_emulator_full(emu)) {
    return false;
  }

  NesCartridge *cartridge = emu->memory->cartridge;
  size          expected;

  if (!save_data_size(cartridge, &expected)) {
    return false;
  }

  if (qty != expected || (expected && !data)) {
    return false;
  }

  if (cartridge->prg.nvram.qty) {
    memcpy(cartridge->prg.nvram.content, data, cartridge->prg.nvram.qty);
  }

  if (cartridge->chr.nvram.qty) {
    memcpy(
      cartridge->chr.nvram.content,
      data + cartridge->prg.nvram.qty,
      cartridge->chr.nvram.qty
    );
  }

  return true;
}

void NesEmulator_clock(NesEmulator *emu) {
  if (validate_emulator_full(emu)) {
    GlobalMemory_run(emu->memory);
  }
}

u16 NesEmulator_get_current_mapper(NesEmulator *emulator) {
  if (validate_emulator_full(emulator)) {
    return emulator->memory->cartridge->mapper_id;
  }

  return 0;
}

#include "emulator.h"

#include "core/mmu.h"

#include <stdio.h>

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
  if (error) {
    *error = NULL;
  }

  if (validate_emulator(emu)) {
    FILE *file = fopen(filename, "rb");

    if (!file) {
      *error = "Failed to open game file.";
      return;
    }

    if (fseek(file, 0, SEEK_END) != 0) {
      *error = "Failed to seek game file.";
      fclose(file);
      return;
    }

    long file_size = ftell(file);

    if (file_size < 0) {
      *error = "Failed to determine game file size.";
      fclose(file);
      return;
    }

    rewind(file);
    u8 *data = malloc((size_t)file_size);

    if (!data && file_size > 0) {
      *error = "Failed to allocate game file buffer.";
      fclose(file);
      return;
    }

    if (fread(data, 1, (size_t)file_size, file) != (size_t)file_size) {
      *error = "Failed to read game file.";
      free(data);
      fclose(file);
      return;
    }

    fclose(file);
    size qty = (size)file_size;

    NesEmulator_load_game_data(emu, (NesROM){data, qty}, error);
  }
}

void NesEmulator_load_game_data(
  NesEmulator *emu, NesROM rom, const char **error
) {
  if (error) {
    *error = NULL;
  }

  if (validate_emulator(emu)) {
    NesCartridge *cartridge =
      NesCartridge_build((Memory){rom.data, rom.qty}, error);

    if (cartridge) {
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
    }
  }

  if (rom.data) {
    free(rom.data);
  }
}

#define BLARGG_RAM_SIZE 0x2000
#define BLARGG_STATUS_OFFSET 0
#define BLARGG_SIG0_OFFSET 1
#define BLARGG_SIG1_OFFSET 2
#define BLARGG_SIG2_OFFSET 3
#define BLARGG_TEXT_OFFSET 4

int NesEmulator_read_cpu_blargg_result(
  NesEmulator *emu, char *out_buf, size_t out_size
) {
  if (!out_buf || out_size == 0) {
    return -1;
  }

  if (
    !validate_emulator_full(emu) || !emu->memory || !emu->memory->cartridge ||
    !emu->memory->cartridge->prg.ram.content
  ) {
    snprintf(out_buf, out_size, "INVALID EMULATOR STATE");
    return -1;
  }

  const u8 *prg_ram = emu->memory->cartridge->prg.ram.content;

  if (
    prg_ram[BLARGG_SIG0_OFFSET] != 0xDE ||
    prg_ram[BLARGG_SIG1_OFFSET] != 0xB0 || prg_ram[BLARGG_SIG2_OFFSET] != 0x61
  ) {
    snprintf(out_buf, out_size, "NOT A BLARGG TEST");
    return -1;
  }

  u8 status = prg_ram[BLARGG_STATUS_OFFSET];

  if (status == 0x80) {
    snprintf(out_buf, out_size, "TEST RUNNING...");
    return status;
  }

  if (status == 0x81) {
    snprintf(out_buf, out_size, "TEST REQUIRES RESET (WAIT >= 100MS)");
    return status;
  }

  size_t max_copy      = out_size - 1;
  size_t max_ram_chars = BLARGG_RAM_SIZE - BLARGG_TEXT_OFFSET;
  if (max_copy > max_ram_chars) {
    max_copy = max_ram_chars;
  }

  size_t i = 0;
  while (i < max_copy && prg_ram[BLARGG_TEXT_OFFSET + i] != '\0') {
    out_buf[i] = (char)prg_ram[BLARGG_TEXT_OFFSET + i];
    i++;
  }

  out_buf[i] = '\0';
  return (int)status;
}

bool NesEmulator_is_jammed(NesEmulator *emu) {
  return !(validate_emulator_full(emu) && !emu->memory->cpu->jammed);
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

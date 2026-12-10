#include "emulator.h"

#include "core/mmu.h"

#include <stdio.h>

const static u32 COLOR_PALETTE_NTSC[64] = {
  0xFF545454, 0xFF001E74, 0xFF081090, 0xFF300088, 0xFF440064, 0xFF5C0030,
  0xFF540400, 0xFF3C1800, 0xFF202A00, 0xFF083A00, 0xFF004000, 0xFF003C00,
  0xFF00323C, 0xFF000000, 0xFF000000, 0xFF000000, 0xFF989698, 0xFF084CC4,
  0xFF3032EC, 0xFF5C1EE4, 0xFF8814B0, 0xFFA01464, 0xFF982220, 0xFF783C00,
  0xFF545A00, 0xFF287200, 0xFF087C00, 0xFF007628, 0xFF006678, 0xFF000000,
  0xFF000000, 0xFF000000, 0xFFECEEEC, 0xFF4C9AEC, 0xFF787CEC, 0xFFB062EC,
  0xFFE454EC, 0xFFEC58B4, 0xFFEC6A64, 0xFFD48820, 0xFFA0AA00, 0xFF74C400,
  0xFF4CD020, 0xFF38CC6C, 0xFF38B4CC, 0xFF3C3C3C, 0xFF000000, 0xFF000000,
  0xFFECEEEC, 0xFFA8CCEC, 0xFFBCBCEC, 0xFFD4B2EC, 0xFFECAEEC, 0xFFECAED4,
  0xFFECB4B0, 0xFFE4C490, 0xFFCCD278, 0xFFB4DE78, 0xFFA8E290, 0xFF98E2B4,
  0xFFA0D6E4, 0xFFA0A2A0, 0xFF000000, 0xFF000000,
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

    printf("P1: ");
    for (u8 i = 0; i < 8; i++) {
      printf("%d", (emu->memory->controllers[0][0] >> (7 - i)) & 1 ? 1 : 0);
    }

    printf("  ::  P2: ");
    for (u8 i = 0; i < 8; i++) {
      printf("%d", (emu->memory->controllers[1][0] >> (7 - i)) & 1 ? 1 : 0);
    }

    printf("\r");
    fflush(stdout);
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

void NesEmulator_run(NesEmulator *emu) {
  if (validate_emulator_full(emu)) {
    GlobalMemory_run(emu->memory);
  }
}

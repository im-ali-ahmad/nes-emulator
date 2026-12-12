#ifndef EMULATOR_H
#define EMULATOR_H

#include "core/types.h"

typedef u32 framebuffer[61440];

typedef void OnFrameReady(framebuffer buffer);
typedef void OnAudioReady(f64 sample);

typedef struct NesROM {
  u8  *data;
  size qty;
} NesROM;

typedef enum NesButton {
  BTN_A      = 0x01,
  BTN_B      = 0x02,
  BTN_SELECT = 0x04,
  BTN_START  = 0x08,
  BTN_UP     = 0x10,
  BTN_DOWN   = 0x20,
  BTN_LEFT   = 0x40,
  BTN_RIGHT  = 0x80,
} NesButton;

typedef struct MainEmulator {
  GlobalMemory *memory;
  OnAudioReady *on_audio_ready;
  OnFrameReady *on_frame_ready;
  const u32    *palette;
  f64           FRAME_RATE;

  NesRegion forced_region;
  bool      forced_region_given : 1;
} NesEmulator;

NesEmulator *NesEmulator_new(
  u16           audio_sample_rate,
  OnAudioReady *on_audio_ready,
  OnFrameReady *on_frame_ready
);

void NesEmulator_load_game_file(
  NesEmulator *emulator, char *filename, const char **error
);

void NesEmulator_load_game_data(
  NesEmulator *emulator, NesROM rom, const char **error
);

bool NesEmulator_soft_reset(NesEmulator *emulator);
bool NesEmulator_hard_reset(NesEmulator *emulator);
bool NesEmulator_unload(NesEmulator *emulator);
void NesEmulator_dump(NesEmulator *emulator);

bool NesEmulator_is_loaded(NesEmulator *emulator);
f64  NesEmulator_get_frame_rate(NesEmulator *emulator);

size NesEmulator_get_save_data_size(NesEmulator *emulator);
bool NesEmulator_get_save_data(NesEmulator *emulator, u8 *data, size qty);

bool NesEmulator_load_save_data(
  NesEmulator *emulator, const u8 *data, size qty
);

void NesEmulator_set_button_state(
  NesEmulator *emulator, bool player_2, NesButton button, bool state
);

bool NesEmulator_get_button_state(
  NesEmulator *emulator, bool player_2, NesButton button
);

void NesEmulator_force_region(NesEmulator *emulator, NesRegion region);

bool NesEmulator_is_jammed(NesEmulator *emulator);
void NesEmulator_clock(NesEmulator *emulator);
u16  NesEmulator_get_current_mapper(NesEmulator *emulator);

#endif

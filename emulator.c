#include "emulator.h"

const static u32 COLOR_PALETTE_NTSC[64];
const static u32 COLOR_PALETTE_PAL[64];
const static u32 COLOR_PALETTE_DENDY[64];

static inline bool validate_emulator(NesEmulator *emu) {
	return emu && emu->memory && emu->memory->cpu && emu->memory->ppu &&
				 emu->memory->emulator && emu->memory->on_audio_ready &&
				 emu->memory->on_frame_ready && emu->memory->cpu->memory &&
				 emu->memory->cpu->read && emu->memory->cpu->write &&
				 emu->memory->cpu->clock && emu->memory->ppu->memory &&
				 emu->memory->ppu->read && emu->memory->ppu->write &&
				 emu->on_audio_ready && emu->on_frame_ready;
	/*&& emu->memory->apu && emu->memory->apu->memory*/
}

static inline bool validate_emulator_full(NesEmulator *emu) {
	return validate_emulator(emu) && emu->memory->cartridge;
}

static inline void audioready(NesEmulator *emu, double sample) {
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
	u16						audio_sample_rate,
	OnAudioReady *on_audio_ready,
	OnFrameReady *on_frame_ready
) {
	NesEmulator *emu = (NesEmulator *)calloc(1, sizeof(NesEmulator));

	if (emu) {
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
	NesEmulator *emu, char *filename, char **error
) {
	if (validate_emulator(emu)) {
	}
}

void NesEmulator_load_game_data(NesEmulator *emu, NesROM rom, char **error) {
	if (validate_emulator(emu)) {
		if (emu->memory->cartridge) {
			NesCartridge_dump(emu->memory->cartridge);
		}

		NesCartridge *cartridge =
			NesCartridge_build((Memory){rom.data, rom.qty}, error);

		if (cartridge) {
			GlobalMemory_load_NesCartridge(emu->memory, cartridge);

			switch (cartridge->region) {
				case NTSC:
					emu->palette = COLOR_PALETTE_NTSC;
					break;

				case PAL:
					emu->palette = COLOR_PALETTE_PAL;
					break;

				case DENDY:
					emu->palette = COLOR_PALETTE_DENDY;
					break;
			}
		}
	}
}

void NesEmulator_dump(NesEmulator *emu) {
	if (emu) {
		if (emu->memory) {
			if (emu->memory->cartridge) {
				NesCartridge_dump(emu->memory->cartridge);
			}

			GlobalMemory_dump(emu->memory);
		}

		free(emu);
	}
}
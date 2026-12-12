# NES Emulator

A desktop NES emulator with a GTK 3 interface, a C/C++ emulation core,
and SDL2 audio.

## Features

- Load iNES and NES 2.0 ROMs through the graphical file picker.
- Emulate supported NROM, MMC1, UxROM, CNROM, MMC3, MMC5, AxROM, and VRC2A
  cartridges.
- Configure video scaling, image filtering, audio volume, mute, and the
  emulated NTSC, PAL, or Dendy region.
- Pause emulation, use soft or hard reset, and play with two configurable
  keyboard layouts.
- Import and export battery-backed save data.
- View the current emulation speed and cartridge mapper in the status bar.

## Linux

### Requirements

The Linux installer requires:

- A C compiler with C23 support and a C++ compiler with C++23 support.
- `pkg-config`, GTK 3 development files, and SDL2 development files.
- Bash and permission to install files under `/usr/local`.

#### On Debian or Ubuntu, install the build dependencies with:

```sh
sudo apt update
sudo apt install build-essential g++ pkg-config libgtk-3-dev libsdl2-dev
```

#### On Arch , install the build dependencies with:

```sh
sudo pacman -Syu
sudo pacman -S base-devel gtk3 sdl2
```

### Install

The installer builds and installs the shared emulator library, public headers,
and desktop application:

```sh
bash ./install-linux.sh lib
bash ./install-linux.sh exe
```

The executable installation requires the library to be installed first. The
script installs system-wide under `/usr/local` and uses `sudo`.

### Run

Launch the application:

```sh
nes
```

Choose **File → Open ROM** or click **Open ROM**, then select a `.nes` file.
Use **Preferences** to configure video, audio, region, and controls. Region
overrides take effect the next time a ROM is loaded.

## Windows

Instructions comming soon...

## MacOS

Instructions comming soon...

## Emulator library API

Applications can use the installed C API with:

```c
#include <nes/emulator.h>
```

Create an instance with `NesEmulator_new(audio_rate, on_audio, on_frame)`, then
load a cartridge using `NesEmulator_load_game_file` or
`NesEmulator_load_game_data`. The data-loading function takes ownership of
`NesROM.data` and frees it after attempting to load the ROM. Call
`NesEmulator_clock` to advance emulation.

The lifecycle and state APIs include:

- `NesEmulator_is_loaded`, `NesEmulator_get_frame_rate`, and
  `NesEmulator_get_current_mapper` for status.
- `NesEmulator_set_button_state` and `NesEmulator_get_button_state` for input.
- `NesEmulator_soft_reset` for a CPU reset sequence and APU reset, preserving
  A/X/Y, PPU state, and machine memory.
- `NesEmulator_hard_reset` for a full machine reset that clears volatile RAM
  while preserving cartridge nonvolatile RAM.
- `NesEmulator_unload` to release the cartridge while keeping the emulator
  reusable, and `NesEmulator_dump` to destroy the emulator instance.

For save data, call `NesEmulator_get_save_data_size` to obtain the exact buffer
size, then pass a buffer of that size to `NesEmulator_get_save_data` or
`NesEmulator_load_save_data`. A size of zero indicates that the loaded game has
no nonvolatile save data.

## Default keyboard controls

| Button | Player 1    | Player 2 |
| ------ | ----------- | -------- |
| A      | Q           | A        |
| B      | W           | S        |
| Select | I           | J        |
| Start  | O           | K        |
| Up     | Up arrow    | F        |
| Down   | Down arrow  | V        |
| Left   | Left arrow  | C        |
| Right  | Right arrow | B        |

Controls can be remapped in **Preferences → Controls**. Mappings are saved in
`$XDG_CONFIG_HOME/nes-gtk/keymap.ini` (usually `~/.config/nes-gtk/keymap.ini` on Linux and MacOS, and `%LOCALAPPDATA%\nes-gtk\keymap.ini` in Windows).

## Keyboard shortcuts

| Key    | Action          |
| ------ | --------------- |
| Space  | Pause or resume |
| F5     | Soft reset      |
| F6     | Hard reset      |
| Escape | Exit fullscreen |

## Battery saves

Use **File → Import battery save** and **File → Export battery save** to manage
`.sav` files. Save files contain PRG nonvolatile RAM followed by CHR
nonvolatile RAM. Imports must match the loaded cartridge's save-data size;
keep each save file with its matching ROM.

## Project layout

- [main.c](main.c) — GTK desktop application and SDL2 audio integration.
- [emulator.c](emulator.c), [emulator.h](emulator.h) — public emulator API.
- [core/](core) — CPU, PPU, APU, memory, cartridge, and mapper implementation.
- [include/](include) — headers installed for library consumers.
- [test-roms/](test-roms) — NES diagnostic ROMs.
- [assets/](assets) — test assets and recorded results.
- [install-linux.sh](install-linux.sh) — Linux library and application installer.

## License

This project is distributed under the [MIT License](LICENSE).

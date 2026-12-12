# NES Emulator

A C/C++ NES emulator with SDL2.

## Project Layout

- [core/](core) - CPU, PPU, APU, memory, cartridge, and mapper implementations
- [assets/](assets) - ROM and test data
- [test/](test) - cartridge loader test
- [include/](include) - public headers
- [nes-test-roms/](est-roms) - NES test ROMs
- [test-results.txt](assets/test-results.txt) - recorded test results

## Running

Run a ROM using its detected region, or provide an optional region override:

```sh
nes <rom.nes> [pal|ntsc|dendy]
```

## Emulator API

Create an instance with `NesEmulator_new`, load a ROM from a file or owned ROM
buffer, then advance execution with `NesEmulator_clock`. Loading from an owned
ROM buffer transfers ownership to the emulator, which frees the buffer after
loading. `NesEmulator_unload` releases the cartridge while keeping the emulator
reusable; `NesEmulator_dump` releases the emulator itself.

`NesEmulator_soft_reset` runs the CPU's seven-cycle reset sequence and resets
the APU while preserving A/X/Y, PPU state, and machine memory.
`NesEmulator_hard_reset` resets the CPU, PPU, APU, mapper, and volatile RAM,
while preserving cartridge nonvolatile RAM.

Use `NesEmulator_get_save_data_size` to get the required buffer size.
`NesEmulator_get_save_data` and `NesEmulator_load_save_data` require that exact
size. Save bytes contain PRG nonvolatile RAM followed by CHR nonvolatile RAM.

## License

[MIT](LICENSE)

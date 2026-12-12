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

## License

[MIT](LICENSE)

# GBC Emulator (working title)

A Game Boy Color emulator I'm writing from scratch in C++. The big goal: link-cable emulation over the internet, so you can trade and battle with friends without owning a cable (or, honestly, without owning a Game Boy).

> **Status:** work in progress, started in October 2026. The core runs real games and passes 300+ Mooneye tests so far. The UI, cheats, shaders and link cable are still ahead of me.

## What I'm aiming for

- Accurate DMG and CGB emulation, checked against the standard test ROMs
- Link cable over TCP, with rooms (a room ID and an optional password) so friends can connect from anywhere
- Self-trade: two instances in one process, so you can trade with yourself
- Bluetooth as another way to link up
- The nice-to-haves: save states, fast forward, shaders and a cheats menu

## How it fits together

```
+-----------+     +-----------+     +-----------+
|    CPU    |<--->| Memory Bus|<--->|    PPU    |
+-----------+     +-----------+     +-----------+
                     |    |
              +------+    +------+
              |                  |
        +-----------+      +-----------+
        | Cartridge |      |  APU/Timer|
        |   (MBC)   |      |  /Serial  |
        +-----------+      +-----------+
                                |
                      +-------------------+
                      |    Link Layer     |
                      | send_byte()       |
                      | receive_byte()    |
                      +-------------------+
                       |        |        |
                  In-memory    TCP    Bluetooth
                  (self-trade) (rooms)
```

The link layer is one small interface with swappable backends. The emulator core never needs to know how the bytes get from A to B.

## Project layout

```
src/        the emulator itself, shared by every platform
  APU/        audio
  CPU/        the processor
  Cartridge/  ROM loading, mappers (MBC) and save files
  CMDLineParser/  command line options
  HEART/      the core: start up, main loop, shut down
  JOYPAD/     input
  Log/        logger
  MODEL/      hardware models (DMG, MGB, SGB, CGB, ...)
  Memory/     the memory bus
  PPU/        graphics
  TIMER/      timers
  ROM/        test ROMs (not in git, bring your own)
GUI/        Dear ImGui code: game picker, cheats menu, settings (coming soon)
PLATFORM/   per-OS bits: Linux, Window, MacOS, IOS, Android
```

The emulator code lives in `src/`. Anything that only matters for one operating system goes in `PLATFORM/`, so the core stays clean.

## Roadmap

- [x] 0. Setup and ROM loading
- [x] 1. CPU and memory bus
- [x] 2. Timers and interrupts
- [x] 3. PPU (DMG first)
- [x] 4. Joypad and frame pacing
- [x] 5. Cartridge MBCs and save files
- [ ] 6. CGB features (colour, banks, HDMA, double speed)
- [ ] 7. APU (audio)
- [ ] 8. Save states and fast forward
- [ ] 9. Shaders
- [ ] 10. Cheats menu
- [ ] 11. Accurate serial port
- [ ] 12. Link layer and self-trade
- [ ] 13. TCP backend
- [ ] 14. Relay server and rooms
- [ ] 15. Bluetooth backend
- [ ] 16. Final polish

Every phase ends with a test checkpoint before I move on (see `GBC_Emulator_Roadmap.pdf`).

## Tech stack

- C++17
- SDL3 for the window, input and audio
- Dear ImGui for the UI (game picker, cheats menu, settings)
- OpenGL for shaders (planned)

## Building

Right now it's a plain shell script. CMake is planned, but not yet.

You need a C++17 compiler and SDL3. On Fedora:

```bash
sudo dnf install SDL3-devel
```

Then, from the repo root:

```bash
./build.sh            # release build
./build.sh debug      # debug build with sanitizers
./build.sh clean      # remove the binary
```

The binary lands in the repo root as `gbc`:

```bash
./gbc -r path/to/rom.gbc
```

## Save files

Battery saves are written next to the ROM as `<romname>.sav` for now. I plan to move them to a per-user folder (`%AppData%` on Windows, `~/.local/share` on Linux) and name them after a hash of the ROM, so renaming a ROM never loses your progress.

## Testing

I'm testing against:

- Mooneye test suite (300+ passing so far)
- Blargg: `cpu_instrs`, `instr_timing`, `interrupt_time`, `dmg_sound`
- age-test-roms
- Still to do: `dmg-acid2` and `cgb-acid2`

The test ROMs are not part of the repo (they live in `src/ROM/` locally and git ignores them).

## Legal

This project does not include any copyrighted ROMs or BIOS files. You need to supply your own legally obtained game dumps.

## References

- [Pan Docs](https://gbdev.io/pandocs/) - the main Game Boy technical reference
- [gbdev.io](https://gbdev.io/) - community resources and test ROMs
- [Mooneye test suite](https://github.com/Gekkio/mooneye-test-suite) - accuracy tests
- [age-test-roms](https://github.com/c-sp/age-test-roms) - more accuracy tests

## License

Not decided yet.
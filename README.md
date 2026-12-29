# LearnBoy

A Game Boy Color emulator I'm writing from scratch in C++. The big goal: link-cable emulation over the internet, so you can trade and battle with friends without owning a cable (or, honestly, without owning a Game Boy).

> **Status:** work in progress, started in October 2026. The core runs real games, passes 110 of the 111 Mooneye ROMs I test, and passes `dmg-acid2`, `cgb-acid2` and `cgb-acid-hell`. Shaders and the link cable are still ahead of me.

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
  CORE/       GameBoyColor: one whole console in one object
  CPU/        the processor
  Cartridge/  ROM loading, mappers (MBC) and save files
  CheatEngine/    cheat codes
  CMDLineParser/  command line options
  HEART/      start up, main loop, shut down
  JOYPAD/     input
  LINK/       linked state: 2 to 4 games side by side
  Log/        logger
  MODEL/      hardware models (DMG, MGB, SGB, CGB, ...)
  Memory/     the memory bus
  PPU/        graphics
  SAVES/      save folders, ROM hash and backups
  STATE/      save states
  TIMER/      timers
  UI/         game picker, menus, cheats and the Sav tab
  Video/      window and screen
  ROM/        test ROMs (not in git, bring your own)
GUI/        Dear ImGui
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
- [x] 8. Save states and fast forward
- [ ] 9. Shaders
- [x] 10. Cheats menu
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

The binary lands in the repo root as `learnboy`:

```bash
./learnboy                      # opens the game picker
./learnboy -r path/to/rom.gbc   # starts one game
```

The build also copies four fonts into `assets/fonts/`. Keep that folder next to the program if you move it.

## Settings

Open the **Settings** tab, or **View > Settings** while a game is running. Changes are kept for next time.

- **Font:** the classic pixel font, one of the bundled fonts, or your own `.ttf` / `.otf` with **Add a font**.
- **Text size:** 12 to 28. Menus, buttons and windows grow with it, and it also follows your screen's scaling.
- **Text and glow colour.**
- **Brightness and volume** (also in the View menu).
- **Controls:** click a box and press the key you want. Each button can have two keys. A key already in use swaps places.

| Button | Default key |
|---|---|
| Up, Down, Left, Right | W, S, A, D |
| A, B | K, L |
| Select | Right Shift or Backspace |
| Start | Return |

Fixed keys: `Tab` switches player in linked state, `F11` is fullscreen, `Esc` goes back.

Only add fonts you trust. If one ever stops the app from opening, delete the `FONTS` folder in your data folder.

## Save files

Saves live in one per-user folder, not next to your ROMs:

- Linux: `~/.local/share/LearnBoy/`
- Windows: `%APPDATA%\LearnBoy\`
- macOS: `~/Library/Application Support/LearnBoy/`

If you used the app when it was called GBC, your old folder is copied here on first start. The old one is left alone as a backup.

```
LearnBoy/
  SAV/        battery saves (.sav)
    BCK/      backups
  STATES/     save states, each with its screenshot inside
  FONTS/      fonts you added
  games.idx   which save belongs to which game
  settings.txt  font, colours, sound and keys
```

**Renaming a ROM keeps your save.** A game is recognised by a hash of the ROM file, not by its name.

- An old save next to a ROM (`a.sav` beside `a.gb`) is copied in the first time you run that ROM, so run it once before renaming it.
- A patched or hacked ROM has a different hash, so it counts as a new game.
- Cheat files still go by the ROM's file name.

### The Sav tab

The **Sav** tab in the game picker lists your saves: export, rename, replace (import) and delete. Backups can be restored or removed. For a game that is running, use **File > Import save** or **Export save** instead.

### Import and export

- **Export** gives you a normal `.sav` that other emulators can read.
- **Import** copies your current save to `SAV/BCK/`, then the game uses the imported file.
- Files of the wrong size are refused. A save from another game with the same size can't be detected, which is what the backup is for.

## Testing

I'm testing against:

- Mooneye test suite (110 of 111 ROMs passing)
- Blargg: `cpu_instrs`, `instr_timing`, `interrupt_time`, `dmg_sound`
- age-test-roms
- `dmg-acid2`, `cgb-acid2` and `cgb-acid-hell` (all passing)

The test ROMs are not part of the repo (they live in `src/ROM/` locally and git ignores them).

## Legal

This project does not include any copyrighted ROMs or BIOS files. You need to supply your own legally obtained game dumps.

## References

- Bundled fonts, from Dear ImGui's `misc/fonts`: Roboto and Droid Sans (Apache 2.0), Cousine and Karla (SIL Open Font License 1.1)
- [Pan Docs](https://gbdev.io/pandocs/) - the main Game Boy technical reference
- [gbdev.io](https://gbdev.io/) - community resources and test ROMs
- [Mooneye test suite](https://github.com/Gekkio/mooneye-test-suite) - accuracy tests
- [age-test-roms](https://github.com/c-sp/age-test-roms) - more accuracy tests
- [SameBoy](https://github.com/LIJI32/SameBoy) by Lior Halphon - my PPU and CPU write timing follow it (Expat/MIT licence, see `src/PPU/PPU.h`)

## License

Not decided yet.
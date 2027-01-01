# LearnBoy

A Game Boy and Game Boy Color emulator I'm building in C++. The big goal: link-cable emulation over the internet, so you can trade and battle with friends without owning a cable (or, honestly, without owning a Game Boy).

> **Status:** work in progress, started in October 2026. It runs real games and passes **6,699 of 7,179 automated test runs (93.3%)**, including 110 of the 111 Mooneye ROMs, `dmg-acid2`, `cgb-acid2` and `cgb-acid-hell`. The link cable works in one window and over a local network. It runs on Linux, Windows and Android. Shaders are still ahead of me.

## Install

Get the file for your system from [Releases](https://github.com/Noel-Varghese/GameBoyColor_cpp/releases).

| System | Install | Remove |
|---|---|---|
| Fedora | `sudo dnf install ./learnboy-0.2.5-1.x86_64.rpm` | `sudo dnf remove learnboy` |
| Ubuntu, Debian | `sudo apt install ./learnboy_0.2.5_amd64.deb` | `sudo apt remove learnboy` |
| Windows | run `LearnBoy-0.2.5-win64.exe` | Settings > Apps, then uninstall LearnBoy |
| Android 7+ (64-bit ARM) | open the `.apk` on your phone | uninstall it like any app |

On first start the game list is empty: press **File location** (on Android, **Add folder** or **Add files**) and pick your games. Bring your own legally obtained game dumps.

Removing LearnBoy keeps your saves on Linux. On Windows the uninstaller asks. **On Android, uninstalling deletes them, so export them first.**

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
  ARCHIVE/    reads games out of .zip and .7z files
  CORE/       GameBoyColor: one whole console in one object
  CPU/        the processor
  Cartridge/  ROM loading, mappers (MBC) and save files
  CheatEngine/    cheat codes
  CMDLineParser/  command line options
  HEART/      start up, main loop, shut down
  JOYPAD/     input
  LINK/       linked state (2 to 4 games side by side), link cable and network link
  Log/        logger
  MODEL/      hardware models (DMG, MGB, SGB, CGB, ...)
  Memory/     the memory bus
  PPU/        graphics
  SAVES/      save folders, ROM hash and backups
  STATE/      save states
  TIMER/      timers
  UI/         game picker, menus, cheats and the Sav tab
  Video/      window and screen
  ROM/        ROMs (not in git, except links to two test ROM collections)
GUI/        Dear ImGui
PLATFORM/   per-OS bits
  Net.h, System.h   what the emulator asks of the operating system
  Linux/      sockets and Bluetooth, app launcher, .deb and .rpm
  Window/     Winsock, icon, .zip and installer
  Android/    the phone app (Gradle project, open it in Android Studio)
third_party/   LZMA SDK, used to open .7z
licenses/   font and LZMA SDK license texts
```

The emulator code lives in `src/`. Anything that only matters for one operating system goes in `PLATFORM/`, so the core stays clean. macOS and iOS are not started yet.

## Roadmap

- [x] 0. Setup and ROM loading
- [x] 1. CPU and memory bus
- [x] 2. Timers and interrupts
- [x] 3. PPU (DMG first)
- [x] 4. Joypad and frame pacing
- [x] 5. Cartridge MBCs and save files
- [x] 6. CGB features (colour, banks, HDMA, double speed)
- [x] 7. APU (audio)
- [x] 8. Save states and fast forward
- [ ] 9. Shaders
- [x] 10. Cheats menu
- [x] 11. Accurate serial port
- [x] 12. Link layer and self-trade
- [x] 13. TCP backend
- [ ] 14. Relay server and rooms
- [ ] 15. Bluetooth backend (written for Linux, not tested on real hardware)
- [x] 16. CMake, Linux packages and Windows installer
- [x] 17. Android
- [ ] 18. Final polish

Every phase ends with a test checkpoint before I move on.

## Tech stack

- C++17
- SDL3 for the window, input and audio
- Dear ImGui for the UI (game picker, cheats menu, settings)
- CMake and CPack for builds and packages
- OpenGL for shaders (planned)

## Building

There are two ways: `build.sh` for quick work on Linux, and CMake for Windows and for packages.

Both need the Dear ImGui submodule:

```bash
git submodule update --init GUI/imgui
```

### Quick build (Linux)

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

### CMake

```bash
cmake -S . -B build
cmake --build build --parallel
./build/learnboy
```

It uses your installed SDL3. If there is none, it downloads SDL 3.2.30 from GitHub and builds it into the program, which needs `git`, internet and SDL's [Linux development packages](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md). Force that with `-DLEARNBOY_BUNDLE_SDL=ON`.

### Packages

Run these on Linux. The results land in that platform's own `dist/` folder, with SDL built in.

| You want | Run | You get |
|---|---|---|
| Linux packages | `PLATFORM/Linux/package.sh` | `.deb`, and `.rpm` if `rpmbuild` is installed |
| Windows | `PLATFORM/Window/package.sh` | `.zip`, and an installer `.exe` (adds a desktop shortcut; its uninstaller asks whether to keep your saves) if `makensis` is installed |

On Fedora, this installs what the Linux script needs:

```bash
sudo dnf install gcc gcc-c++ libstdc++-static git-core make cmake rpm-build \
  alsa-lib-devel fribidi-devel pulseaudio-libs-devel pipewire-devel \
  libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXfixes-devel \
  libXi-devel libXScrnSaver-devel libXtst-devel dbus-devel ibus-devel \
  systemd-devel mesa-libGL-devel libxkbcommon-devel mesa-libGLES-devel \
  mesa-libEGL-devel vulkan-devel wayland-devel wayland-protocols-devel \
  libdrm-devel mesa-libgbm-devel libusb1-devel libdecor-devel \
  pipewire-jack-audio-connection-kit-devel libthai-devel \
  liburing-devel zlib-ng-compat-static
```

On Ubuntu, this installs everything both scripts need:

```bash
sudo apt install cmake g++ git rpm mingw-w64 nsis libasound2-dev libpulse-dev libpipewire-0.3-dev \
  libwayland-dev libxkbcommon-dev wayland-protocols libdecor-0-dev libdbus-1-dev libibus-1.0-dev \
  libudev-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev \
  libxtst-dev libgl1-mesa-dev libegl1-mesa-dev libgles2-mesa-dev libdrm-dev libgbm-dev libjack-dev libsndio-dev
```

If the audio packages are missing, the build still works but has no sound. The Linux script was tried on Ubuntu 24.04 and Fedora, the Windows one on Ubuntu 24.04. The Windows build was tested with Wine and on a real PC.

A package runs on Linux that is as new as the machine that built it, or newer. Built on Ubuntu 24.04, that means Ubuntu 24.04+, Debian 13+ or Fedora 39+.

Build a `.deb` for release on Ubuntu, because one built on Fedora may not start there.

### Android

1. Open `PLATFORM/Android` in Android Studio. In the SDK Manager, install the NDK and CMake.
2. Let it sync. The first time, it downloads SDL.
3. Press **Run** with your phone plugged in, or use **Build > Generate Signed App Bundle or APK** for an `.apk` to share.

Keep your signing key safe and out of git: updates must be signed with the same key.

## Games

LearnBoy opens `.gb` and `.gbc` files, and also `.zip` and `.7z` files with a game inside. No unpacking needed.

- If an archive holds several games, the first one by name opens.
- Password-protected archives are not supported.
- `.rar` is not supported.

## Settings

Open the **Settings** tab, or **View > Settings** while a game is running. Changes are kept for next time.

- **Font:** the classic pixel font, one of the bundled fonts, or your own `.ttf` / `.otf` with **Add a font**.
- **Text size** (desktop): 12 to 28. Menus, buttons and windows grow with it, and it also follows your screen's scaling.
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

On Android you also get two button themes, button opacity, movable buttons, and a choice for linked games: one at a time with a swap button, or split screen. The keys above are for desktop.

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

A game's save reaches the disk within about a second of the game saving, so a crash or force quit doesn't lose it.

**Renaming a ROM keeps your save.** A game is recognised by a hash of the game itself, not by its name. Zipping or unzipping it keeps the save too.

- An old save next to a ROM (`a.sav` beside `a.gb`) is copied in the first time you run that ROM, so run it once before renaming it.
- A patched or hacked ROM has a different hash, so it counts as a new game.
- Cheat files still go by the ROM's file name.

### The Sav tab

The **Sav** tab in the game picker lists your saves: export, rename, replace (import) and delete. Backups can be restored or removed. For a game that is running, use **File > Import save** or **Export save** instead.

### Import and export

- **Export** gives you a normal `.sav` that other emulators can read.
- **Import** copies your current save to `SAV/BCK/`, then the game uses the imported file.
- Files of the wrong size are refused. A save from another game with the same size can't be detected, which is what the backup is for.

## Trading and link play

Use the game's own link menu once the two games are connected. In Pokémon, talk to the Cable Club lady on the right side of a Pokémon Center.

| Where is the other player? | What to do |
|---|---|
| Same computer | **Tools > Linked state** and add the second game. Players 1 and 2 share a cable, so do 3 and 4. |
| Same Wi-Fi or hotspot | One picks **Tools > Link with a friend > Host**. The other types the host's IP address and presses **Join**. |
| Bluetooth | Pair the two computers. One picks **Host**, which shows their Bluetooth address. The other types it and presses **Join**. Linux only, and not tested on real hardware yet. |

From a terminal:

```bash
./learnboy -r game.gbc --host
./learnboy -r game.gbc --join 192.168.1.5
```

- **Back up your save first.** Games save before and after a trade. **File > Export save** makes a copy.
- A network link joins 2 players. Linked state holds up to 4 games in one window.
- **Tools > Linked state > Close this game** closes only the game you are on. **Close link** keeps that game and closes the others. On Android both are in the menu. Finish a trade before closing.
- Don't quit near the end of a trade, before **Trade completed!**. As on real hardware, a Pokémon can be copied or lost.
- If the other player quits, the game stays waiting for them. Use **Return to library** and open it again.
- The port is TCP 8765. It is open only while you host and takes one friend. If **Join** fails, check the host's firewall.
- The game waits for every byte, so a weak connection makes trading slower.
- On Windows the network link works, but Bluetooth does not.
- Both players need the same version of LearnBoy.
- The same game twice in linked state gives player 2 a separate, empty save. Use **File > Import save** to fill it.

## Testing

LearnBoy is checked against the test ROMs that emulator developers use. These small programs poke at one exact piece of hardware behaviour and report whether it matches a real console.

**Result: 6,699 of 7,179 runs pass (93.3%)**, last full run on 31 December 2026.

| Suite | Runs passed | What it checks | What still fails |
|---|---|---|---|
| Blargg | 16 / 16 | CPU instructions, timing, sound | |
| Acid2 (`dmg-acid2`, `cgb-acid2`, `cgb-acid-hell`) | 4 / 4 | picture | |
| rtc3test | 6 / 6 | cartridge clock | |
| Link | 4 / 4 | link cable and network link (my own test) | |
| Mooneye | 503 / 504 | CPU, timers, DMA, PPU timing, cartridges | one Game Boy Pocket "madness" test |
| Mooneye (wilbertpol) | 636 / 653 | more PPU and timer timing | CGB `ly_lyc` and boot register tests |
| SameSuite | 75 / 78 | sound, DMA, joypad | three sound edge cases |
| GBMicrotest | 479 / 513 | tiny timing checks | many of the rest never report a result |
| Gambatte | 4,837 / 5,225 | PPU, DMA, interrupts, sound | timing edges |
| AGE | 65 / 78 | PPU, HALT, speed switching | palette and LCDC changes in the middle of a line |
| Misc | 20 / 24 | Bully, Scribbltests, Strikethrough, TurtleTests, MBC3 Tester, little-things-gb | power-on RAM and timer values, two colour mismatches |
| Mealybug Tearoom | 54 / 74 | registers changed while a line is drawn | the hardest of those changes |
| **Total** | **6,699 / 7,179** | | |

A run is one ROM on one console model, so there are more runs than ROMs. The models are `dmg0 dmg mgb sgb sgb2 cgb0 cgb cgbd cgbe`. Nearly all of the failing runs also fail in [SameBoy](https://github.com/LIJI32/SameBoy) when it goes through the same checks, so treat them as hard ones.

**House rule:** the emulator never checks which ROM or test is running. If a test needs that to pass, it stays failing.

### How a test is judged

The emulator core runs without a window, plays one ROM, and the result is compared with what the test expects.

| Suite | Passes when |
|---|---|
| Mooneye | the ROM runs `LD B,B` with B C D E H L = 3 5 8 13 21 34 |
| Mooneye (wilbertpol) | same registers, but it ends on opcode `0xED` |
| Blargg, Acid2, Mealybug, Misc, rtc3test | the screen matches the reference picture |
| AGE, SameSuite | the registers match, or a picture for some AGE ROMs |
| GBMicrotest | address `FF82` holds `01` |
| Gambatte | after 15 frames, the digits, picture or sound named by the file match |
| Link | two consoles swap 200 bytes without an error, over the cable and over a local network link |

A few Mealybug ROMs without a picture are judged by registers.

### Try one yourself

The program has a test mode with no window, for Mooneye-style ROMs:

```bash
./learnboy --test -r path/to/test.gb
./learnboy --test -r path/to/test.gb --model dmg
```

The ROMs come from the [game-boy-test-roms](https://github.com/c-sp/game-boy-test-roms) v7.0 collection. The script that runs all the suites is not in this repository at the moment.

### Checked by hand

- A full Pokémon Yellow trade, over the cable and over a network link, between Linux and Windows builds in both directions. Both games ran on one computer.
- The Linux packages, installed and started on Ubuntu 24.04 (`.deb`) and Fedora (`.rpm`).
- The Windows installer, shortcut and uninstaller, with Wine.
- The Windows build on a real PC and the Android app on a real phone.

Not tested yet: two separate computers, and Bluetooth hardware.

## Credits and licences

LearnBoy's own licence is not decided yet. The full third-party texts are in [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md) and [`licenses/`](licenses/).

### Code and fonts inside LearnBoy

| Project | Used for | Licence |
|---|---|---|
| [SameBoy](https://github.com/LIJI32/SameBoy) by Lior Halphon | parts of the sound, PPU, memory, DMA, CPU, timer and joypad code follow it or are ported from it | Expat (MIT) |
| [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut | menus and windows | MIT |
| [stb](https://github.com/nothings/stb) by Sean Barrett (inside Dear ImGui) | font drawing, text boxes | MIT or public domain |
| [ProggyClean](https://github.com/bluescan/proggyfonts) by Tristan Grimmer (inside Dear ImGui) | the pixel font | MIT |
| [SDL 3](https://github.com/libsdl-org/SDL) by Sam Lantinga and contributors | window, sound, input, file dialogs | zlib |
| [HIDAPI](https://github.com/libusb/hidapi) (inside SDL) | game controllers | BSD-style option |
| yuv2rgb by Adrien Descamps (inside SDL) | image conversion | BSD 3-Clause |
| Roboto, Droid Sans | fonts | Apache 2.0 |
| Cousine, Karla | fonts | SIL Open Font License 1.1 |
| [LZMA SDK](https://www.7-zip.org/sdk.html) by Igor Pavlov | reads `.7z` files | public domain |

The packages also contain the GCC runtime libraries (GPL 3 with the GCC Runtime Library Exception), and the Windows ones contain the MinGW-w64 runtime.

### Test ROMs

These are used for testing only and are not part of LearnBoy or its packages. Each belongs to its author and has its own terms.

| Tests | Author | Licence |
|---|---|---|
| [game-boy-test-roms](https://github.com/c-sp/game-boy-test-roms) (the collection), [AGE](https://github.com/c-sp/age-test-roms) | Christoph Sprenger (c-sp) | collection: MIT |
| [Mooneye Test Suite](https://github.com/Gekkio/mooneye-test-suite) | Joonas Javanainen | MIT |
| [Mooneye, wilbertpol fork](https://github.com/wilbertpol/mooneye-gb) | Joonas Javanainen and wilbertpol | see project |
| [Gambatte](https://github.com/pokemon-speedrunning/gambatte-core) | sinamas | GPL 2 |
| [Blargg's tests](https://github.com/retrio/gb-test-roms) | Shay Green | see project |
| [dmg-acid2](https://github.com/mattcurrie/dmg-acid2), [cgb-acid2](https://github.com/mattcurrie/cgb-acid2), [cgb-acid-hell](https://github.com/mattcurrie/cgb-acid-hell), [Mealybug Tearoom](https://github.com/mattcurrie/mealybug-tearoom-tests) | Matt Currie | see project |
| [SameSuite](https://github.com/LIJI32/SameSuite) | Lior Halphon | see project |
| [GBMicrotest](https://github.com/aappleby/GBMicrotest) | aappleby | see project |
| [rtc3test](https://github.com/aaaaaa123456789/rtc3test) | ax6 | see project |
| [Bully](https://github.com/Hacktix/BullyGB), [Scribbltests](https://github.com/Hacktix/scribbltests), [Strikethrough](https://github.com/Hacktix/strikethrough.gb) | Hacktix | see project |
| [MBC3 Tester](https://github.com/EricKirschenmann/MBC3-Tester-gb) | Eric Kirschenmann | see project |
| [little-things-gb](https://github.com/pinobatch/little-things-gb) | Damian Yerrick | see project |
| [TurtleTests](https://github.com/Powerlated/TurtleTests) | Brian Jia | see project |

### References

- [Pan Docs](https://gbdev.io/pandocs/), the main Game Boy technical reference
- [gbdev.io](https://gbdev.io/), community resources

## Legal

LearnBoy is a hobby project and is not connected to Nintendo. Game Boy, Game Boy Color and Pokémon are trademarks of their owners. Use only games you legally own.
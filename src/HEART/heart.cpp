#include "heart.h"
#include "../CORE/GameBoyColor.h"
#include "../UI/AppState.h"
#include "../LINK/LinkedState.h"
#include "../LINK/NetLink.h"
#include "../SAVES/SaveStore.h"
#include "../UI/SavesTab.h"
#include "../UI/DataDir.h"
#include "../UI/UI.h"
#include "../Video/Video.h"
#include "../UI/GameUI.h"
#include "../Log/logger.h"
#include "../CMDLineParser/CmdLineParser.h"
#include "../STATE/SaveState.h"
#include "../ARCHIVE/Archive.h"
#include "speed.h"
#ifdef LEARNBOY_MOBILE
#include "../UI/AppState.h"
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_oldnames.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>
#include <cstdio>
#include <filesystem>
#include <chrono>//provides tools for handling time, including durations (time intervals), time points (specific moments), and clocks (sources of time), which are used for measuring execution time, creating delays, and scheduling events
#include <thread>//provide multithreading
#include <string>
#include <memory>

static constexpr int SCREEN_WIDTH = 160, SCREEN_HEIGHT = 144, SCALE = 4;
static constexpr uint32_t CYCLES_PER_FRAME = GameBoyColor::kDotsPerFrame;
/*
--->the screen has 154 scanlines per frame. 144 are visible rest are the verticle blank
--->each scanline takes 456 T-cycles.The Graphics chip takes time drawing lines
-->hence, 154*456 = 70224
*/
static constexpr int64_t FRAME_TIME_NS = 16742706;//kept for reference , pacing uses total_dots
/*
The CPU does 4,194,304 cycles in one second, so one frame's worth of cycles takes:
70,224/4,194,304 = 0.01674....seconds
multiply by 1,000,000,000 converts seconds to nano seconds
hece giving us 16742706
 */
//---->hence gameBoy runs at 59.73 fps

static std::unique_ptr<SaveStore> saves;
static NetLink net;
static GameBoyColor gb;
static LinkedState linked(gb);
static SDL_Window* window = nullptr;
static bool quit_req = false;
static bool test_mode = false;
static bool test_done = false;
static int exit_code = 0;
static uint64_t test_timeout_dots = 0;
static std::string shot_path;
static int shot_wait = -1;
static uint64_t paced_dot = 0;//dots the pacing code
static std::chrono::steady_clock::time_point frame_deadline;
static void coreSleepUntil(std::chrono::steady_clock::time_point target);
static bool corePickGame();
static bool launcher_mode = false;
static bool    opt_force_dmg = false;
static bool    opt_model_set = false;
static HwModel opt_model = HwModel::DMG;
static int speed_percent = speed::kNormal;

static bool coreLoadRom(const std::string& path){
  if (path != gb.rom_path()) gb.save_slot = 1;
  return gb.load(path);
}

static std::string coreLauncher(bool canResume = false, const char *banner = nullptr, bool settings = false) {
  std::vector<std::string> running;
  for (int i = 0; i < linked.count(); i++) {
    Cartridge &cart = linked.seat(i).cart;
    if (!cart.has_battery()) continue;
    cart.sav_ram();
    running.push_back(cart.SavePath());
  }
  SavesTab_set(saves.get(), running);
  const std::string picked = UIRunLauncher(canResume, banner, settings);
  linked.set_volume(g_ui.volume / 100.0f);
  return picked;
}

static void coreTestFinished(int code);
static void coreScreenShotTrigger();

static void onBreakpoint(GameBoyColor &console) {
  if (!shot_path.empty()) {
    coreScreenShotTrigger();
    return;
  }
  const CPU_registers &r = console.cpu.regs();
  const bool pass = r.B == 3 && r.C == 5 && r.D == 8 && r.E == 13 && r.H == 21 && r.L == 34;
  printf("RESULT %s B=%02X C=%02X D=%02X E=%02X H=%02X L=%02X\n",
         pass ? "PASS" : "FAIL", r.B, r.C, r.D, r.E, r.H, r.L);
  fflush(stdout);
  coreTestFinished(pass ? 0:1);
}

static void coreAutoSave() {
  static uint64_t next = 0;
  static int waited = 0;
  if (SDL_GetTicks() < next)
    return;
  next = SDL_GetTicks() + 500;
  bool busy = false;
  for (int i = 0; i < linked.count(); i++)
    busy |= linked.seat(i).cart.TakeBusy();
  if (busy && ++waited < 20)
    return;
  waited = 0;
  for (int i = 0; i < linked.count(); i++)
    linked.seat(i).cart.FlushSaves();
}

#ifdef LEARNBOY_MOBILE
static bool SDLCALL coreLifecycle(void *, SDL_Event *e) {
  if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND || e->type == SDL_EVENT_TERMINATING) {
    for (int i = 0; i < linked.count(); i++)
      linked.seat(i).cart.sav_ram();
    Setting_save();
  }
  return true;
}
#endif

int coreInit(int argc, char** argv){
  TCmdLineParser parser;
  if(!parser.ParseCmdLine(argc, argv)) return CORE_FAIL;
  if(parser.isHelpRequested()) return CORE_EXIT;
  if(parser.isLogLevelSet()){
    TLogger::getInstance()->setLogLevel(static_cast<ELogLevel>(parser.getLogLevel()));
  }
  test_mode = parser.isTestMode();
  if (test_mode) {
    gb.on_breakpoint = onBreakpoint;
    gb.cart.DisableSaves(true);
    gb.load_cheats = false;
    shot_path = parser.getSS();
    gb.apu.set_headless(true);
    test_timeout_dots = (uint64_t)parser.getMaxSeconds() * 4194304ULL;
    if (!parser.isLogLevelSet())
      TLogger::getInstance()->setLogLevel(ELogLevel::ERROR);
  }

  
  opt_force_dmg = parser.isForceDMG();
  opt_model_set = parser.isModelSet();
  if (opt_model_set) opt_model = parser.getModel();
  gb.force_dmg = opt_force_dmg;
  gb.model_forced = opt_model_set;
  gb.forced_model = opt_model;

  if(!parser.isRomFileSet()){
    if (test_mode) {
      Log_ERROR("NO ROM GIVEN, RUN: ./learnboy -r <game>.gbc");
      return CORE_FAIL;
    }
    launcher_mode = true;
  }

  if (!test_mode) {
#ifdef LEARNBOY_MOBILE
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_AddEventWatch(coreLifecycle, nullptr);
#endif
    if(!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)){
      Log_ERROR(std::string("SDL_Init failed!! : ")+SDL_GetError());
      return CORE_FAIL;
    }
    int win_w = SCREEN_WIDTH * SCALE, win_h = SCREEN_HEIGHT * SCALE;
    if (launcher_mode)
      UI_LauncherSize(&win_w, &win_h);
    Video_setAttributes();
    SDL_WindowFlags window_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
#ifdef LEARNBOY_MOBILE
    window_flags |= SDL_WINDOW_FULLSCREEN;
#endif
    window = SDL_CreateWindow("LearnBoy", win_w, win_h, window_flags);
    if(!window){
      Log_ERROR(std::string("SDL_CreateWindow failed: ") + SDL_GetError());
      coreShutdown();
      return CORE_FAIL;
    }
    if (!Video_init(window)) {
      Log_ERROR(std::string("OpenGL init failed: ") + SDL_GetError());
      coreShutdown();
      return CORE_FAIL;
    }

    UI_init(window);
    if (launcher_mode) {
      UI_LauncherSize(&win_w, &win_h);
      SDL_SetWindowSize(window, win_w, win_h);
      SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    saves = std::make_unique<SaveStore>(DataDir());
    gb.saves = saves.get();
    linked.set_volume(g_ui.volume / 100.0f);
  }

  //ROM + emulator parts
  if(!launcher_mode && !coreLoadRom(parser.getRomFileName())){
    coreShutdown();
    return CORE_FAIL;
  }
  if (!test_mode) {
    gb.bus.plug(&net);
    if (parser.isHost())
      net.host();
    else if (!parser.getJoin().empty())
      net.join(parser.getJoin());
    if (!net.problem().empty())
      Log_ERROR(net.problem());
  }
  return CORE_OK;
}

static bool coreWindowIsNormal() {
#ifdef LEARNBOY_MOBILE
  return false;
#else
  return !(SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED));
#endif
}

static void coreGameWindow() {
  SDL_SetWindowResizable(window, true);
  if(!coreWindowIsNormal())return;
  if (linked.linked()) {
    const int rows = linked.count() > 2 ? 2 : 1;
    int scale = SCALE, w = 0, h = 0;
    SDL_Rect screen{0, 0, 1920, 1080};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &screen);
    for (;; scale--) {
      w = (SCREEN_WIDTH * scale + 2 * UI_LINK_PAD) * 2;
      h = (SCREEN_HEIGHT * scale + UI_LinkLabelHeight() + UI_LINK_PAD) * rows + UI_MenuHeight();
      if (scale == 1 || (w <= screen.w && h <= screen.h)) break;
    }
    SDL_SetWindowSize(window, w, h);
  } else {
    SDL_SetWindowSize(window, SCREEN_WIDTH * SCALE, SCREEN_HEIGHT * SCALE + UI_MenuHeight());
  }
  SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

static void coreRestart() {
  paced_dot = linked.clock();
  frame_deadline = std::chrono::steady_clock::now();
  GameUI_reset();
}

void coreRun() {
  if (launcher_mode && !corePickGame()) return;
  if (!test_mode)
    coreGameWindow();
  coreRestart();
  while(!quit_req){
    if (linked.linked()) {
      linked.run_frame();
      coreOnFrame();
      continue;
    }
    GameBoyColor &only = linked.active();
    if (!only.step() || (test_mode && only.cpu.is_locked())) {
      if (test_mode && !test_done) {
	printf("RESULT CRASH unknown opcode\n");
        exit_code = 3;
      }
      break;
    }
    if (test_mode && only.dots() >= test_timeout_dots) {
      printf("RESULT TIMEOUT\n");
      exit_code = 2;
      break;
    }
    if (only.frame_done() || only.bus.link_waiting())
      coreOnFrame();
  }
}

void coreShutdown() {
#ifdef LEARNBOY_MOBILE
  for (int i = 0; i < linked.count(); i++)
    linked.seat(i).cart.sav_ram();
#endif
  linked.reset();
  net.close();
  GameUI_shutdown();
  UI_ShutDown();
  Video_shutdown();
  if(window) SDL_DestroyWindow(window);
  window = nullptr;
  gb.apu.shutdown();
  SDL_Quit();
}

static void coreScreenShotTrigger() {
  if (shot_wait < 0)
    shot_wait = 3;
}

static bool writeSS() {
  FILE *f = fopen(shot_path.c_str(), "wb");
  if (!f)
    return false;
  const uint32_t *px = gb.ppu.FrameBuffer();
  fprintf(f, "P6\n%d %d\n255\n", SCREEN_WIDTH, SCREEN_HEIGHT);
  for (int i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; i++) {
    const uint8_t rgb[3] = {(uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8),
                            (uint8_t)px[i]};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
  return true;
}

static void coreTestFinished(int code) {
  exit_code = code;
  test_done = true;
  quit_req = true;
}

int coreExitCode() { return exit_code; }

static void coreSetSpeed(int percent) {
  if (percent == speed_percent) return;
  speed_percent = percent;
  linked.set_speed(percent);
  frame_deadline = std::chrono::steady_clock::now();
  paced_dot = linked.clock();
}

static void corePace(uint64_t dots, int percent) {
  // 1953125/8192 = 1e9/4194304 = nanoseconds per Game Boy dot. 100/percent stretches or shrinks it
  frame_deadline += std::chrono::nanoseconds(
      (int64_t)(dots * 1953125ULL * 100ULL / (8192ULL * (uint64_t)percent)));
  const auto now = std::chrono::steady_clock::now();
  if (now < frame_deadline)
    coreSleepUntil(frame_deadline);
  else if(now - frame_deadline > std::chrono::milliseconds(100))frame_deadline = now;
}



static void coreStateRequest(const StateRequest &request) {
  const std::string who = linked.linked() ? "player " + std::to_string(linked.active_index() + 1) + " " : "";
  const std::string slot = who + "slot " + std::to_string(request.slot);
  std::string error;
  GameBoyColor &cur = linked.active();
  switch (request.kind) {
  case StateRequest::Save:
    if (savestate::save(cur, cur.state_path(), request.slot,
                        linked.linked() ? linked.picture(linked.active_index()) : cur.ppu.FrameBuffer(), error))
      GameUI_stateResult(request, true, "Saved to " + slot);
    else
      GameUI_stateResult(request, false, "Could not save to " + slot + ": " + error);
    break;
  case StateRequest::Load:
    if (savestate::load(cur, cur.state_path(), request.slot, error)) {
      linked.refresh_picture(linked.active_index());
      GameUI_stateResult(request, true, "Loaded " + slot);
    } else
      GameUI_stateResult(request, false, "Could not load " + slot + ". " + error);
    break;
  case StateRequest::Erase:
    if (savestate::erase(cur.state_path(), request.slot, error))
      GameUI_stateResult(request, true, "Deleted " + slot);
    else
      GameUI_stateResult(request, false, "Could not delete " + slot + ": " + error);
    break;
  case StateRequest::None:
    break;
  }
}

static bool coreCloseGames() {
  for (int i = 0; i < linked.count(); i++)
    if (!linked.seat(i).cart.sav_ram()) {
      GameUI_message("Could not write the save file, so the game stays open", true);
      return false;
    }
  net.close();
  linked.reset();
  gb.unload();
  coreSetSpeed(speed::kNormal);
  return true;
}

static void coreLibraryWindow() {
  if (!coreWindowIsNormal()) return;
  int lw = UI_LAUNCHER_W, lh = UI_LAUNCHER_H;
  UI_LauncherSize(&lw, &lh);
  SDL_SetWindowSize(window, lw, lh);
  SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

static std::string coreLoadProblem(const std::string &path) {
  const std::string why = archive::problem(path);
  return "Could not open " + std::filesystem::path(path).filename().string() + (why.empty() ? "" : ": " + why);
}

static bool corePickGame() {
  std::string banner;
  while (true) {
    const std::string path = coreLauncher(false, banner.empty() ? nullptr : banner.c_str());
    if (path.empty()) return false;
    if (coreLoadRom(path)) return true;
    banner = coreLoadProblem(path);
    Log_ERROR("could not load " + path);
  }
}

void coreOnFrame() {
  if (test_mode) {
    if (shot_wait > 0 && --shot_wait == 0) {
      const bool ok = writeSS();
      printf("RESULT %s screenshot\n", ok ? "PASS" : "FAIL");
      fflush(stdout);
      coreTestFinished(ok ? 0 : 1);
    }
    return;
  }
  bool held = false;
  bool typing = false;
  uint8_t touched = 0;
  while (true) {
    const auto frame_t0 = std::chrono::steady_clock::now();  
    coreAutoSave();
    // Draws the game and menus, and returns what the user asked for.
    if (!linked.linked())
      linked.active().bus.plug(&net);
    net.update();
    const std::string news = net.take_event();
    if (!news.empty())
      GameUI_message(news, net.state() == NetLink::State::Off);
    GameUIScreens screens;
    screens.max = LinkedState::kMaxSeats;
    screens.net = &net;
    if (linked.linked()) {
      for (int i = 0; i < linked.count(); i++) screens.list.push_back({linked.picture(i), linked.label(i)});
      screens.active = linked.active_index();
    }
    GameBoyColor &cur = linked.active();
    const GameUIResult ui = GameUI_frame(window, cur.ppu.FrameBuffer(), cur, cur.rom_path(), speed_percent, screens);
    if (ui.quit) quit_req = true;  
    typing = ui.typing;
    touched = ui.touch;

    if (ui.link_close) {
      const bool closed = linked.close();
      coreGameWindow();
      coreRestart();
      if (!closed)
        GameUI_message("Could not write the save file, so the link stays open", true);
      return;
    }
    if (ui.link_drop) {
      const std::string name = std::filesystem::path(linked.active().rom_path()).stem().string();
      const bool closed = linked.remove(linked.active_index());
      coreGameWindow();
      coreRestart();
      GameUI_message(closed ? "Closed " + name : "Could not write the save file, so the game stays open", !closed);
      return;
    }
    if (ui.link_next) linked.next();
    if (ui.link_select >= 0) linked.select(ui.link_select);
 

    std::string next = ui.load;
    bool adding = ui.link_add;
    if (adding && net.state() != NetLink::State::Off) {
      GameUI_message("Disconnect from your friend first", true);
      adding = false;
    }
    if (ui.library && coreCloseGames()) {
      coreLibraryWindow();
      if (!corePickGame()) { quit_req = true; return; }
      coreGameWindow();
      coreRestart();
      return;
    }
    if (ui.settings || adding) {
      coreLibraryWindow();
#ifdef LEARNBOY_MOBILE
      const char *const cancel = ". Back = cancel";
#else
      const char *const cancel = ". Esc = cancel";
#endif
      const std::string banner = "Pick the game for player " + std::to_string(linked.count() + 1) + cancel;
      next = coreLauncher(true, adding ? banner.c_str() : nullptr, ui.settings && !adding);
      if (next.empty()) { quit_req = true; return; }
      if (next == UI_RESUME) { next.clear(); adding = false; }
      else if (!linked.linked()) linked.seat(0).save_slot = 1;
      coreGameWindow();
      frame_deadline = std::chrono::steady_clock::now();
    }
    if (!next.empty() && adding) {
      if (linked.add(next)) {
        coreGameWindow();
        coreRestart();
#ifdef LEARNBOY_MOBILE
        GameUI_message("You are player " + std::to_string(linked.count()) +
                       (g_ui.link_view == 0 ? " now. Tap the swap button to switch." : " now. Tap a screen to switch."));
#else
        GameUI_message("You are player " + std::to_string(linked.count()) + " now. Tab switches.");
#endif
        return;
      }
      GameUI_message(coreLoadProblem(next), true);
    } else if (!next.empty()) {
      if (linked.load(linked.active_index(), next)) { coreRestart(); return; }
      Log_ERROR("could not load " + next);
      GameUI_message(coreLoadProblem(next), true);
    }

    if (std::chrono::steady_clock::now() - frame_t0 > std::chrono::milliseconds(40)) {
      linked.active().apu.rebuffer();
      frame_deadline = std::chrono::steady_clock::now(); 
    }

    if (ui.speed != 0) coreSetSpeed(ui.speed);
    coreStateRequest(ui.state);
    // Slot window closed? Leave the loop and run the CPU again.
    if (quit_req || !GameUI_paused()) break;
    if (!held) linked.active().apu.rebuffer();//silence the device while the game is not running
    held = true;
    corePace(CYCLES_PER_FRAME, speed::kNormal);
  }
  if (held) {//time spent here is not emulated time
    frame_deadline = std::chrono::steady_clock::now();
    paced_dot = linked.clock();
    linked.active().apu.rebuffer();
  }
  
  const uint8_t pressed = Keys_pressed(SDL_GetKeyboardState(nullptr), g_ui.keys);
  //   was: Joypad_set(ui.typing ? 0:pressed);
  linked.set_buttons(typing ? 0 : pressed | touched);
  const uint64_t dots_done = linked.clock() - paced_dot;
  paced_dot = linked.clock();
  corePace(dots_done, speed_percent);
}

static void coreSleepUntil(std::chrono::steady_clock::time_point target){
  while (net.state() == NetLink::State::Connected &&
         target - std::chrono::steady_clock::now() > std::chrono::milliseconds(2))
    net.idle(linked.active().bus, linked.active().dots(), 1);
  auto buffer = std::chrono::milliseconds(2);
  if(target - std::chrono::steady_clock::now() > buffer)std::this_thread::sleep_until(target-buffer);
  while(std::chrono::steady_clock::now() < target){
    std::this_thread::yield();
  }
}

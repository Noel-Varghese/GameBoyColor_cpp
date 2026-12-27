#include "heart.h"
#include "../UI/UI.h"
#include "../UI/GameUI.h"
#include "../Cartridge/Cartridge.h"
#include "../CPU/CPU.h"
#include "../Log/logger.h"
#include "../CMDLineParser/CmdLineParser.h"
#include "../Memory/MemoryBus.h"
#include "../JOYPAD/JOYPAD.h"
#include "../TIMER/timer.h"
#include "../PPU/PPU.h"
#include "../APU/APU.h"
#include "../MODEL/Model.h"
#include "../STATE/SaveState.h"
#include "../STATE/StateStream.h"
#include "speed.h"
#include "../CheatEngine/CheatManager.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_oldnames.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>
#include <cstdio>
#include <chrono>//provides tools for handling time, including durations (time intervals), time points (specific moments), and clocks (sources of time), which are used for measuring execution time, creating delays, and scheduling events
#include <thread>//provide multithreading
#include <string>

static constexpr int SCREEN_WIDTH = 160, SCREEN_HEIGHT = 144, SCALE = 4;
static constexpr uint32_t CYCLES_PER_FRAME = 70224;//The clock speed is 4,194,304Hz. which is about 4.19million ticks per second. These ticks are T-cycles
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

static Cartridge cart;
static CheatManager cheats;
static SDL_Window* window = nullptr;
static SDL_Renderer *renderer = nullptr;
static SDL_Texture *texture = nullptr;
static std::string rom_path;
static bool quit_req = false;
static bool test_mode = false;
static bool test_done = false;
static int exit_code = 0;
static uint64_t test_timeout_dots = 0;
static std::string shot_path;
static int shot_wait = -1;
static uint32_t frame_cycle = 0;
static uint64_t total_dots = 0;//ever dot emulated so far
static uint64_t paced_dot = 0;//dots the pacing code
static std::chrono::steady_clock::time_point frame_deadline;
static void coreSleepUntil(std::chrono::steady_clock::time_point target);
static bool launcher_mode = false;
static bool    opt_force_dmg = false;
static bool    opt_model_set = false;
static HwModel opt_model = HwModel::DMG;
static int speed_percent = speed::kNormal;

static bool coreLoadRom(const std::string& path){
  if(!cart.load(path.c_str())) return false;
  cart.print_info();

  HwModel hw = opt_model_set ? opt_model
             : (!opt_force_dmg && cart.is_cgb()) ? HwModel::CGB : HwModel::DMG;
  if (opt_force_dmg && !opt_model_set)
    Log_INFO("Forcing DMG (original Game Boy) mode");
  ModelSet(hw);
  const bool hwCGB = ModelGet().CGB_Hardware;
  const bool cgb = hwCGB && cart.is_cgb();
  Log_INFO(std::string("console model: ") + ModelGet().name + (hwCGB && !cgb ? " (DMG compat mode)" : ""));
  MemoryBus_init(&cart, cgb);
  MemoryBus_set_cheats(&cheats);
  if (test_mode)
    cheats.clear();
  else
    cheats.load(CheatManager::path_for_rom(path));
  Timer_init();
  PPU_init(cgb, hwCGB);
  APU_ShutDown();
  APU_init(hwCGB);
  Joypad_init();
  CPU_set_model(cgb ? GBModel::CGB : GBModel::DMG);
  CPU_init(&cart);
  rom_path = path;
  return true;
}

int coreInit(int argc, char** argv){
  TCmdLineParser parser;
  if(!parser.ParseCmdLine(argc, argv)) return CORE_FAIL;
  if(parser.isHelpRequested()) return CORE_EXIT;
  if(parser.isLogLevelSet()){
    TLogger::getInstance()->setLogLevel(static_cast<ELogLevel>(parser.getLogLevel()));
  }
  test_mode = parser.isTestMode();
  if (test_mode) {
    CPU_set_test_mode(true);
    cart.DisableSaves(true);
    shot_path = parser.getSS();
    APU_SetHeadless(true);
    test_timeout_dots = (uint64_t)parser.getMaxSeconds() * 4194304ULL;
    if (!parser.isLogLevelSet())
      TLogger::getInstance()->setLogLevel(ELogLevel::ERROR);
  }

  
  opt_force_dmg = parser.isForceDMG();
  opt_model_set = parser.isModelSet();
  if (opt_model_set) opt_model = parser.getModel();

  if(!parser.isRomFileSet()){
    if (test_mode) {
      Log_ERROR("NO ROM GIVEN, RUN: ./gbc -r <game>.gbc");
      return CORE_FAIL;
    }
    launcher_mode = true;
  }

  if (!test_mode) {
    if(!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)){
      Log_ERROR(std::string("SDL_Init failed!! : ")+SDL_GetError());
      return CORE_FAIL;
    }
    int win_w = SCREEN_WIDTH * SCALE, win_h = SCREEN_HEIGHT * SCALE;
    if (launcher_mode)
      UI_LauncherSize(&win_w, &win_h);
    window = SDL_CreateWindow("GBC", win_w, win_h, SDL_WINDOW_RESIZABLE);
    if(!window){
      Log_ERROR(std::string("SDL_CreateWindow failed: ") + SDL_GetError());
      coreShutdown();
      return CORE_FAIL;
    }
    renderer = SDL_CreateRenderer(window, nullptr);
    if(!renderer){
      Log_ERROR(std::string("SDL_CreateRenderer failed: ") + SDL_GetError());
      coreShutdown();
      return CORE_FAIL;
    }
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                SDL_TEXTUREACCESS_STREAMING, SCREEN_WIDTH,
                                SCREEN_HEIGHT);
    if (!texture) {
      Log_ERROR(std::string("SDL_CreateTexture failed: ") + SDL_GetError());
      coreShutdown();
      return CORE_FAIL;
    }
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);

    UI_init(window, renderer);
  }

  //ROM + emulator parts
  if(!launcher_mode && !coreLoadRom(parser.getRomFileName())){
    coreShutdown();
    return CORE_FAIL;
  }
  return CORE_OK;
}

static bool coreWindowIsNormal() {
  return !(SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED));
}

static void coreGameWindow() {
  SDL_SetWindowResizable(window, true);
  if(!coreWindowIsNormal())return;
  SDL_SetWindowSize(window, SCREEN_WIDTH * SCALE, SCREEN_HEIGHT * SCALE + UI_MENU_H);
  SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

static void coreRestart() {
  CPU_reset();
  frame_cycle = 0;
  total_dots = 0;
  paced_dot = 0;
  frame_deadline = std::chrono::steady_clock::now();
  GameUI_reset();
}

void coreRun() {
  if (launcher_mode) {
    while (true) {
      std::string path = UIRunLauncher();
      if (path.empty()) return;                 
      if (coreLoadRom(path)) break;             
      Log_ERROR("could not load " + path);      
    }
  }
  if (!test_mode)
    coreGameWindow();
  coreRestart();
  while(!quit_req){
    if (!CPU_step()) {
      if (test_mode && !test_done) {
	printf("RESULT CRASH unknown opcode\n");
        exit_code = 3;
      }
      break;
    }
    if (test_mode && total_dots >= test_timeout_dots) {
      printf("RESULT TIMEOUT\n");
      exit_code = 2;
      break;
    }
    bool vblank = PPU_frame_ready();
    if(vblank || frame_cycle >= CYCLES_PER_FRAME){
      frame_cycle = 0; // keep the leftover cycles
      MemoryBus_apply_ram_cheats();
      coreOnFrame();
    }
  }
}

void coreShutdown() {
  GameUI_shutdown();
  UI_ShutDown();
  if (texture)
    SDL_DestroyTexture(texture);
  texture = nullptr;
  if(renderer) SDL_DestroyRenderer(renderer);
  if(window) SDL_DestroyWindow(window);
  renderer = nullptr;
  window = nullptr;
  APU_ShutDown();
  SDL_Quit();
}

bool coreScreenShotArmed() { return test_mode && !shot_path.empty(); }
void coreScreenShotTrigger() {
  if (shot_wait < 0)
    shot_wait = 3;
}

static bool writeSS() {
  FILE *f = fopen(shot_path.c_str(), "wb");
  if (!f)
    return false;
  const uint32_t *px = PPU_FrameBuffer();
  fprintf(f, "P6\n%d %d\n255\n", SCREEN_WIDTH, SCREEN_HEIGHT);
  for (int i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; i++) {
    const uint8_t rgb[3] = {(uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8),
                            (uint8_t)px[i]};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
  return true;
}

void coreTestFinished(int code) {
  exit_code = code;
  test_done = true;
  quit_req = true;
}

int coreExitCode() { return exit_code; }

static void coreSetSpeed(int percent) {
  if (percent == speed_percent) return;
  speed_percent = percent;
  APU_SetSpeed(percent);
  frame_deadline = std::chrono::steady_clock::now();
  paced_dot = total_dots;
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



CheatManager &coreCheats() { return cheats; }

static void coreStateRequest(const StateRequest &request) {
  const std::string slot = "slot " + std::to_string(request.slot);
  std::string error;
  switch (request.kind) {
  case StateRequest::Save:
    if (savestate::save(cart, rom_path, request.slot, PPU_FrameBuffer(), error))
      GameUI_stateResult(request, true, "Saved to " + slot);
    else
      GameUI_stateResult(request, false, "Could not save to " + slot + ": " + error);
    break;
  case StateRequest::Load:
    if (savestate::load(cart, rom_path, request.slot, error))
      GameUI_stateResult(request, true, "Loaded " + slot);
    else
      GameUI_stateResult(request, false, "Could not load " + slot + ". " + error);
    break;
  case StateRequest::Erase:
    if (savestate::erase(rom_path, request.slot, error))
      GameUI_stateResult(request, true, "Deleted " + slot);
    else
      GameUI_stateResult(request, false, "Could not delete " + slot + ": " + error);
    break;
  case StateRequest::None:
    break;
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
  while (true) {
    const auto frame_t0 = std::chrono::steady_clock::now();  
    // Draws the game and menus, and returns what the user asked for.
    const GameUIResult ui = GameUI_frame(window, renderer, texture,  
                                         PPU_FrameBuffer(), cart, cheats, rom_path, speed_percent);
    if (ui.quit) quit_req = true;  
    typing = ui.typing;
 

    std::string next = ui.load;
    if (ui.library) {
      if (coreWindowIsNormal()) {   
        int lw = UI_LAUNCHER_W, lh = UI_LAUNCHER_H;   
        UI_LauncherSize(&lw, &lh);   
        SDL_SetWindowSize(window, lw, lh);   
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);   
      }
      next = UIRunLauncher(true);
      if (next.empty()) { quit_req = true; return; }
      if (next == UI_RESUME) next.clear();
      coreGameWindow();
      frame_deadline = std::chrono::steady_clock::now();
    }
    if (!next.empty()) {
      if (coreLoadRom(next)) { coreRestart(); return; }
      Log_ERROR("could not load " + next);
    }

    if (std::chrono::steady_clock::now() - frame_t0 > std::chrono::milliseconds(40)) {
      APU_Rebuffer();   
      frame_deadline = std::chrono::steady_clock::now(); 
    }

    if (ui.speed != 0) coreSetSpeed(ui.speed);
    coreStateRequest(ui.state);
    // Slot window closed? Leave the loop and run the CPU again.
    if (quit_req || !GameUI_paused()) break;
    if (!held) APU_Rebuffer();//silence the device while the game is not running
    held = true;
    corePace(CYCLES_PER_FRAME, speed::kNormal);
  }
  if (held) {//time spent here is not emulated time
    frame_deadline = std::chrono::steady_clock::now();
    paced_dot = total_dots;
    APU_Rebuffer();
  }
  
  const bool *keys = SDL_GetKeyboardState(nullptr);
  uint8_t pressed = 0;
  if (keys[SDL_SCANCODE_D]) pressed |= JOY_RIGHT;// D
  if (keys[SDL_SCANCODE_A]) pressed |= JOY_LEFT; // A
  if (keys[SDL_SCANCODE_W]) pressed |= JOY_UP; // W
  if (keys[SDL_SCANCODE_S]) pressed |= JOY_DOWN;// S
  if (keys[SDL_SCANCODE_K]) pressed |= JOY_A; // K
  if (keys[SDL_SCANCODE_L]) pressed |= JOY_B; // L
  if (keys[SDL_SCANCODE_RSHIFT] || keys[SDL_SCANCODE_BACKSPACE]) pressed |= JOY_SELECT; // RIGHT SHIFT
  if (keys[SDL_SCANCODE_RETURN]) pressed |= JOY_START; // BACKSPACE
  //   was: Joypad_set(ui.typing ? 0:pressed);
  Joypad_set(typing ? 0:pressed);   
  const uint64_t dots_done = total_dots - paced_dot;
  paced_dot = total_dots;
  corePace(dots_done, speed_percent);
}

void core_advance_cpu_clock(uint8_t clocks){
  TimerTick(clocks);
  MemoryBus_DMA_tick(clocks);
  uint8_t dots = MemoryBus_DoubleSpeed() ? (uint8_t)(clocks >> 1) : clocks;
  frame_cycle += dots;
  total_dots += dots;
  PPU_tick(dots);
  APU_TICK(dots);
}

static void coreSleepUntil(std::chrono::steady_clock::time_point target){
  auto buffer = std::chrono::milliseconds(2);
  if(target - std::chrono::steady_clock::now() > buffer)std::this_thread::sleep_until(target-buffer);
  while(std::chrono::steady_clock::now() < target){
    std::this_thread::yield();
  }
}


void core_state(StateStream &s) {
  s.io(frame_cycle);//no range check: any value is safe, it only times the next frame
}

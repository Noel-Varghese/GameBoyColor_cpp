#include "heart.h"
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
#include <SDL3/SDL.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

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
static SDL_Window* window = nullptr;
static SDL_Renderer *renderer = nullptr;
static SDL_Texture* texture = nullptr;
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

static void ApplyTheme(ImVec4 accent) {
  ImGuiStyle& s = ImGui::GetStyle();
  ImVec4* c = s.Colors;

  // shape: rounded like your mockup
  s.WindowRounding = 14.0f;
  s.FrameRounding  = 10.0f;
  s.WindowBorderSize = 1.0f;
  s.WindowPadding  = ImVec2(16, 16);

  // dark base
  c[ImGuiCol_WindowBg]      = ImVec4(0.07f, 0.07f, 0.08f, 0.96f);
  c[ImGuiCol_Border]        = ImVec4(accent.x, accent.y, accent.z, 0.55f);
  c[ImGuiCol_Text]          = ImVec4(0.95f, 0.95f, 0.95f, 1.0f);
  c[ImGuiCol_TitleBg]       = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);
  c[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);

  // buttons (dark, glow-colored on hover)
  c[ImGuiCol_Button]        = ImVec4(0.14f, 0.14f, 0.15f, 1.0f);
  c[ImGuiCol_ButtonHovered] = ImVec4(accent.x, accent.y, accent.z, 0.35f);
  c[ImGuiCol_ButtonActive]  = ImVec4(accent.x, accent.y, accent.z, 0.60f);
}

int coreInit(int argc, char** argv){
  TCmdLineParser parser;
  //takes the values and arguments from the command line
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
  if(!parser.isRomFileSet()){
    Log_ERROR("NO ROM GIVEN, RUN: ./gbc -r <game>.gbc");
    return CORE_FAIL;
  }
  //cartridge
  if(!cart.load(parser.getRomFileName().c_str()))return CORE_FAIL;
  cart.print_info();

  //SDL window
  if (!test_mode) {
    if(!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)){
    Log_ERROR(std::string("SDL_Init failed!! : ")+SDL_GetError());
    return CORE_FAIL;
  }
  //creates window for the GBC #SDL
  window = SDL_CreateWindow("GBC", SCREEN_WIDTH * SCALE, SCREEN_HEIGHT * SCALE, 0);
  if(!window){
    Log_ERROR(std::string("SDL_CreateRenderer failed: ") + SDL_GetError());
    coreShutdown();
    return CORE_FAIL;
  }
  renderer = SDL_CreateRenderer(window, nullptr);
  if(!renderer){
    Log_ERROR(std::string("SDL_CreateRenderer failed: ") + SDL_GetError());
    coreShutdown();
    return CORE_FAIL;
  }
  
  //texture
  texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                              SDL_TEXTUREACCESS_STREAMING, SCREEN_WIDTH,
                              SCREEN_HEIGHT);
  if (!texture) {
    Log_ERROR(std::string("SDL_CreateTexture failed: ") + SDL_GetError());
    coreShutdown();
    return CORE_FAIL;
  }
  SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ApplyTheme(ImVec4(1.0f, 0.82f, 0.15f, 1.0f));
  ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer3_Init(renderer);
  }
  //Memory Bus
  HwModel hw = parser.isModelSet() ? parser.getModel() 
             : (!parser.isForceDMG() && cart.is_cgb()) ? HwModel::CGB : HwModel::DMG; 
  if (parser.isForceDMG() && !parser.isModelSet()) 
    Log_INFO("Forcing DMG (original Game Boy) mode");
  ModelSet(hw);
  const bool hwCGB = ModelGet().CGB_Hardware; 
  const bool cgb = hwCGB && cart.is_cgb();
  Log_INFO(std::string("console model: ") + ModelGet().name + (hwCGB && !cgb ? " (DMG compat mode)" : ""));
  MemoryBus_init(&cart, cgb);
  Timer_init();
  PPU_init(cgb, hwCGB);
  APU_init(hwCGB);
  Joypad_init();
  CPU_set_model(cgb ? GBModel::CGB : GBModel::DMG);
  // CPU
  CPU_init(&cart);
  return CORE_OK;
}

void coreRun(){
  CPU_reset();
  frame_cycle = 0;
  total_dots = 0;
  paced_dot = 0;
  frame_deadline = std::chrono::steady_clock::now();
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
      frame_cycle = 0;//keep the leftover cycles
      coreOnFrame();
    }
  }
}

void coreShutdown() {
  if (ImGui::GetCurrentContext()) {
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
  }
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

int coreExitCode(){ return exit_code; }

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
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    ImGui_ImplSDL3_ProcessEvent(&e);
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
      quit_req = true;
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
  Joypad_set(pressed); 
  SDL_UpdateTexture(texture, nullptr, PPU_FrameBuffer(), SCREEN_WIDTH * (int)sizeof(uint32_t));//for the PPU
  SDL_RenderClear(renderer);
  SDL_RenderTexture(renderer, texture, nullptr, nullptr);
  ImGui_ImplSDLRenderer3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();

  ImGui::Begin("Hello");
  ImGui::Button("Games");
  ImGui::Text("It works, Noel!");
  ImGui::End();

  ImGui::Render();
  ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
  SDL_RenderPresent(renderer);
  /*
    OLD CODE waited "one frame" after the END of the previous wait (frame_begin = now), so every
    tiny oversleep piled up and the game ran a bit slow. The audio was still made at the exact speed,
    so the sound card slowly ran out of audio -> crackles and lag. Now we keep an ABSOLUTE deadline
    and move it forward by exactly the amount of game time that was emulated (1 dot = 1953125/8192 ns).
    Counting real emulated dots also fixes short frames (LCD turned off/on) being stretched to a full frame.
   */
  const uint64_t dots_done = total_dots - paced_dot;
  paced_dot = total_dots;
  frame_deadline +=
      std::chrono::nanoseconds((int64_t)(dots_done * 1953125ULL / 8192ULL));
  const auto now = std::chrono::steady_clock::now();
  if (now < frame_deadline)
    coreSleepUntil(frame_deadline);
  else if(now - frame_deadline > std::chrono::milliseconds(100))frame_deadline = now;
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

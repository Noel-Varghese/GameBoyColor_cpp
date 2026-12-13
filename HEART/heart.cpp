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
#include <SDL3/SDL.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>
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
static constexpr int64_t FRAME_TIME_NS = 16742706;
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
static uint32_t frame_cycle = 0;
static std::chrono::steady_clock::time_point frame_begin;
static void coreSleepUntil(std::chrono::steady_clock::time_point target);

int coreInit(int argc, char** argv){
  TCmdLineParser parser;
  //takes the values and arguments from the command line
  if(!parser.ParseCmdLine(argc, argv)) return CORE_FAIL;
  if(parser.isHelpRequested()) return CORE_EXIT;
  if(parser.isLogLevelSet()){
    TLogger::getInstance()->setLogLevel(static_cast<ELogLevel>(parser.getLogLevel()));
  }
  if(!parser.isRomFileSet()){
    Log_ERROR("NO ROM GIVEN, RUN: ./gbc -r <game>.gbc");
    return CORE_FAIL;
  }
  //cartridge
  if(!cart.load(parser.getRomFileName().c_str()))return CORE_FAIL;
  cart.print_info();

  //SDL window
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
  
  //Memory Bus
  bool cgb = cart.is_cgb();
  MemoryBus_init(&cart, cgb);
  Timer_init();
  PPU_init(cgb);
  APU_init(cgb);
  Joypad_init();
  CPU_set_model(cgb ? GBModel::CGB : GBModel::DMG);
  // CPU
  CPU_init(&cart);
  return CORE_OK;
}

void coreRun(){
  CPU_reset();
  frame_cycle = 0;
  frame_begin = std::chrono::steady_clock::now();
  while(!quit_req){
    if (!CPU_step())
      break; // unknown_opcode == stop
    bool vblank = PPU_frame_ready();
    if(vblank || frame_cycle >= CYCLES_PER_FRAME){
      frame_cycle = 0;//keep the leftover cycles
      coreOnFrame();
    }
  }
}

void coreShutdown() {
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

void coreOnFrame(){
  SDL_Event e;
  while(SDL_PollEvent(&e)){
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
      quit_req = true;
  }

  const bool *keys = SDL_GetKeyboardState(nullptr);
  uint8_t pressed = 0;
  if (keys[SDL_SCANCODE_RIGHT]) pressed |= JOY_RIGHT; 
  if (keys[SDL_SCANCODE_LEFT]) pressed |= JOY_LEFT; 
  if (keys[SDL_SCANCODE_UP]) pressed |= JOY_UP; 
  if (keys[SDL_SCANCODE_DOWN]) pressed |= JOY_DOWN;
  if (keys[SDL_SCANCODE_Z]) pressed |= JOY_A; 
  if (keys[SDL_SCANCODE_X]) pressed |= JOY_B; 
  if (keys[SDL_SCANCODE_RSHIFT] || keys[SDL_SCANCODE_BACKSPACE]) pressed |= JOY_SELECT; 
  if (keys[SDL_SCANCODE_RETURN]) pressed |= JOY_START; 
  Joypad_set(pressed); 
  SDL_UpdateTexture(texture, nullptr, PPU_FrameBuffer(), SCREEN_WIDTH * (int)sizeof(uint32_t));//for the PPU
  SDL_RenderClear(renderer);
  SDL_RenderTexture(renderer, texture, nullptr, nullptr);
  SDL_RenderPresent(renderer);

  auto target = frame_begin + std::chrono::nanoseconds(FRAME_TIME_NS);
  if(std::chrono::steady_clock::now() < target) coreSleepUntil(target);
  frame_begin = std::chrono::steady_clock::now();
}

void core_advance_cpu_clock(uint8_t clocks){
  TimerTick(clocks);
  uint8_t dots = MemoryBus_DoubleSpeed() ? (uint8_t)(clocks >> 1) : clocks;
  frame_cycle += dots;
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

#include "HEART/heart.h"
#include "../PLATFORM/System.h"
#include <SDL3/SDL_main.h>

int main(int argc, char** argv){
  platform::attach_console();
  int r = coreInit(argc, argv);
  if(r == CORE_FAIL)return 1;
  if(r == CORE_EXIT)return 0;

  coreRun();
  coreShutdown();
  return coreExitCode();
}

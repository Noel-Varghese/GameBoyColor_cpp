#pragma once
#include <string>
#include "imgui.h"

struct SDL_Window;

constexpr int UI_LAUNCHER_W = 1024;
constexpr int UI_LAUNCHER_H = 768;

void UI_init(SDL_Window* win);
void UI_ShutDown();
std::string UIRunLauncher(bool canResume = false, const char *banner = nullptr, bool settings = false);
void UI_refreshLook();
float UI_px(float v);
int UI_MenuHeight();
int UI_LinkLabelHeight();
struct UI_SliderResult {
  bool changed = false;
  bool released = false;
};
UI_SliderResult UI_slider(const char *name, int *value, int low, int high, const char *unit, float width);
void UI_LauncherSize(int *w, int *h);
ImU32 UI_Accent(float alpha);
void UI_DrawGlow(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding);

union SDL_Event;
bool UI_IsFullscreen(SDL_Window* win);                       
void UI_ToggleFullscreen(SDL_Window* win);                   
bool UI_HandleHotkeys(const SDL_Event &e, SDL_Window *win);

constexpr const char* UI_RESUME = "resume";

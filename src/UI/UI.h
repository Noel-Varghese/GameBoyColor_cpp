#pragma once
#include <string>

struct SDL_Window;
struct SDL_Renderer;

constexpr int UI_LAUNCHER_W = 1024;
constexpr int UI_LAUNCHER_H = 768;

void UI_init(SDL_Window* win, SDL_Renderer* render);
void UI_ShutDown();
std::string UIRunLauncher(bool canResume = false);
void UI_LauncherSize(int* w, int* h);
constexpr const char* UI_RESUME = "resume";

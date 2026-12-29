#pragma once
#include <string>

struct SDL_Window;
union SDL_Event;

bool SettingsTab_event(const SDL_Event &e);
void SettingsTab_cancel();
void SettingsTab_draw(SDL_Window *win, float width);
void SettingsTab_fontPicked(const std::string &path);

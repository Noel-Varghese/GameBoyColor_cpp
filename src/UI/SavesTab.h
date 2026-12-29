#pragma once
#include "AppState.h"
#include <string>
#include <vector>

class SaveStore;
struct SDL_Window;

void SavesTab_set(SaveStore *store, const std::vector<std::string> &running);
void SavesTab_draw(SDL_Window *win, float width);
void SavesTab_picked(Pick what, const std::string &path);

#pragma once
#include <cstdint>
struct SDL_Window;

bool Video_setAttributes();
bool Video_init(SDL_Window* win);
void Video_shutdown();
void Video_clear(float r, float g, float b);
void Video_drawGame(const uint32_t* pixels, float x, float y, float w, float h,
                    int shader, float bright);
